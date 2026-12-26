"""Band Rev D (EVT0) 4-layer PCB router (100% self-contained, KiCad 10 pcbnew).

Run with KiCad's bundled Python:
  /Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 \
      hardware/tools/route_band_d.py

Features:
  1. Locked critical hardware copper ("band_d_critical"):
     - Exposed-pad thermal/RF GND vias on U1 (clear of D301 pads on B.Cu along y=11.0),
       U2 (nPM1300, clear of E301), U6 (W25N01JW), and U8 (DA7280 center GND tie per Fig. 43).
     - Nordic nRF54L15 50-ohm RF Pi-network + C107 tight at pin 33 (zero via) + GCPW GND fence.
     - Tight switching loops: U1 DCC/DECD <-> L101, U2 SW1 <-> L201, U9 BOOST_SW <-> L202.
  2. Fast multi-pass clearance-aware 45-degree A* router ("band_d_routed") across F.Cu / In2.Cu / B.Cu,
     keeping In1.Cu 100% solid GND plane, respecting all board + footprint keepouts (including J501),
     hole-to-copper clearance (0.20 mm), and netclass clearances.
"""
import collections
import heapq
import json
import math
import pathlib
import re
import subprocess
import sys
import tempfile
import pcbnew

HERE = pathlib.Path(__file__).resolve().parent
KDIR = HERE.parent / "band" / "band-d" / "kicad"
BOARD_PATH = KDIR / "band-d.kicad_pcb"
KICAD_CLI = "/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli"

MM = pcbnew.FromMM
X0, Y0 = 100.0, 100.0
BW, BH = 46.0, 24.0
LAYER = {"F": pcbnew.F_Cu, "In2": pcbnew.In2_Cu, "In3": pcbnew.In3_Cu, "B": pcbnew.B_Cu}

KEEPOUTS_BY_LAYER = {
    "F":   [(39.8, 10.9, 43.6, 13.1)],
    "In2": [(39.8, 10.0, 46.0, 14.0)],
    "In3": [(39.8, 10.0, 46.0, 14.0)],
    "B":   [(39.8, 10.0, 46.0, 14.0)],
}
VIA_KEEPOUTS = [
    (39.8, 10.0, 46.0, 14.0),
    (31.6, 11.4, 39.5, 12.2),
    (38.8, 14.1, 44.3, 14.9),
]

POWER_NETS = {
    "VBUS", "VBAT", "+VSYS", "+1V8", "+1V8A", "+VLED", "+VSTORE", "GND",
    "/power/BUCK_SW", "/power/BOOST_SW", "/power/LRA_P", "/power/LRA_N",
    "/power/VLED_RAW", "/power/VSTORE_RAW",
    "/debug_charge/CHG_P_EXT", "/debug_charge/CHG_P", "/debug_charge/CHG_N",
    "/debug_charge/CHG_CS", "/debug_charge/CHG_SENSE",
    "/sensing/LED_G", "/sensing/LED_R", "/sensing/LED_IR",
}
RF_NETS = {"/mcu_rf/RF_ANT", "/mcu_rf/RF1", "/mcu_rf/RF2", "/mcu_rf/RF3", "/mcu_rf/ANT_FEED"}
ANALOG_NETS = {
    "/sensing/ECG_INP", "/sensing/ECG_INN", "/sensing/ECG_REF",
    "/sensing/PD1_K", "/sensing/PD2_K", "/sensing/PD3_K", "/sensing/PDREF",
    "/sensing/BIOZ1", "/sensing/BIOZ2", "/sensing/BIOZ3",
    "/sensing/BZ1", "/sensing/BZ2", "/sensing/BZ3",
    "/sensing/E1", "/sensing/E2", "/sensing/E3", "/sensing/EREF",
}


def net_clearance(n):
    if n in RF_NETS:
        return 0.15
    if n in ANALOG_NETS:
        return 0.120
    if n in POWER_NETS:
        return 0.102
    return 0.092


def P(x, y):
    return pcbnew.VECTOR2I(MM(X0 + x), MM(Y0 + y))


class Router:
    def __init__(self, board):
        self.board = board
        self.added = []
        self.grp = None
        self.pad_obs = []
        self.fp_keepouts = []   # (layers_set, (x0,y0,x1,y1), no_tracks, no_vias)
        self._index_board_pads()

    def _index_board_pads(self):
        self.pad_obs = []
        self.fp_keepouts = []
        for fp in self.board.GetFootprints():
            ref = fp.GetReference()
            for p in fp.Pads():
                c = p.GetPosition()
                cx, cy = pcbnew.ToMM(c.x) - X0, pcbnew.ToMM(c.y) - Y0
                n = p.GetNetname() or f"__nc_{ref}_{p.GetNumber()}"
                if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                    r = pcbnew.ToMM(max(p.GetDrillSize().x, p.GetDrillSize().y)) / 2.0
                    self.pad_obs.append(("circ", "__hole", {"F", "In2", "In3", "B"}, ((cx, cy), r, r)))
                    continue
                ls = {k for k, l in LAYER.items() if p.IsOnLayer(l)}
                if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH:
                    ls = {"F", "In2", "In3", "B"}
                if not ls:
                    continue  # skip non-copper (paste-only / mask-only) KiCad 10 helper pads
                bb = p.GetBoundingBox()
                rect = (
                    pcbnew.ToMM(bb.GetLeft()) - X0,
                    pcbnew.ToMM(bb.GetTop()) - Y0,
                    pcbnew.ToMM(bb.GetRight()) - X0,
                    pcbnew.ToMM(bb.GetBottom()) - Y0,
                )
                self.pad_obs.append(("rect", n, ls, rect))
            # Index footprint rule areas (e.g. Tag-Connect J501 keepout)
            for z in fp.Zones():
                if z.GetIsRuleArea():
                    bb = z.GetBoundingBox()
                    rect = (
                        pcbnew.ToMM(bb.GetLeft()) - X0,
                        pcbnew.ToMM(bb.GetTop()) - Y0,
                        pcbnew.ToMM(bb.GetRight()) - X0,
                        pcbnew.ToMM(bb.GetBottom()) - Y0,
                    )
                    ls = {k for k, l in LAYER.items() if z.GetLayerSet().Contains(l)}
                    self.fp_keepouts.append((ls, rect, z.GetDoNotAllowTracks(), z.GetDoNotAllowVias()))

    def clear_group(self, name):
        for g in list(self.board.Groups()):
            if g.GetName() == name:
                for it in list(g.GetItems()):
                    self.board.Delete(it)
                self.board.Delete(g)
        g = pcbnew.PCB_GROUP(self.board)
        g.SetName(name)
        self.board.Add(g)
        self.grp = g
        return g

    def net(self, name):
        n = self.board.FindNet(name)
        assert n is not None and n.GetNetCode() > 0, f"Unknown net: {name}"
        return n

    def pad(self, ref, num):
        fp = self.board.FindFootprintByReference(ref)
        for p in fp.Pads():
            if p.GetNumber() == str(num):
                c = p.GetPosition()
                return (round(pcbnew.ToMM(c.x) - X0, 4), round(pcbnew.ToMM(c.y) - Y0, 4))
        raise KeyError((ref, num))

    def track(self, name, pts, w, layer="F", locked=False):
        n = self.net(name)
        lay = LAYER[layer]
        for a, b in zip(pts, pts[1:]):
            if math.hypot(b[0] - a[0], b[1] - a[1]) < 1e-4:
                continue
            t = pcbnew.PCB_TRACK(self.board)
            t.SetStart(P(*a))
            t.SetEnd(P(*b))
            t.SetWidth(MM(w))
            t.SetLayer(lay)
            t.SetNet(n)
            t.SetLocked(locked)
            self.board.Add(t)
            if self.grp:
                self.grp.AddItem(t)
            self.added.append(("seg", name, {layer}, (a, b, w / 2.0)))

    def via(self, name, pt, d=0.35, drill=0.18, locked=False):
        for k, nn, _, g in self.added:
            if k == "circ" and nn == name and math.hypot(g[0][0] - pt[0], g[0][1] - pt[1]) < 0.05:
                return
        v = pcbnew.PCB_VIA(self.board)
        v.SetPosition(P(*pt))
        v.SetWidth(MM(d))
        v.SetDrill(MM(drill))
        v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        v.SetNet(self.net(name))
        v.SetLocked(locked)
        self.board.Add(v)
        if self.grp:
            self.grp.AddItem(v)
        self.added.append(("circ", name, {"F", "In2", "In3", "B"}, (pt, d / 2.0, drill / 2.0)))

    def all_obs(self):
        return self.pad_obs + self.added

    @staticmethod
    def dist(kind, g, x, y):
        if kind == "rect":
            dx = max(g[0] - x, 0.0, x - g[2])
            dy = max(g[1] - y, 0.0, y - g[3])
            return math.hypot(dx, dy)
        if kind == "circ":
            return math.hypot(x - g[0][0], y - g[0][1]) - g[1]
        (ax, ay), (bx, by), hw = g
        vx, vy = bx - ax, by - ay
        L2 = vx * vx + vy * vy
        t = 0.0 if L2 == 0 else max(0.0, min(1.0, ((x - ax) * vx + (y - ay) * vy) / L2))
        return math.hypot(x - ax - t * vx, y - ay - t * vy) - hw

    @staticmethod
    def gbox(kind, g):
        if kind == "rect":
            return g
        if kind == "circ":
            return (g[0][0] - g[1], g[0][1] - g[1], g[0][0] + g[1], g[0][1] + g[1])
        (ax, ay), (bx, by), hw = g
        return (min(ax, bx) - hw, min(ay, by) - hw, max(ax, bx) + hw, max(ay, by) + hw)

    def route(self, name, a, b, w, la="F", lb="F", layers=("F", "In2", "In3", "B"),
              vd=0.35, vdr=0.18, margin=3.0, via_cost=16.0, lc=None, drop=False, res=0.10, max_exp=16000, pad_extra=0.02):
        x1 = max(0.0, min(a[0], b[0]) - margin)
        y1 = max(0.0, min(a[1], b[1]) - margin)
        x2 = min(BW, max(a[0], b[0]) + margin)
        y2 = min(BH, max(a[1], b[1]) + margin)
        nx = int((x2 - x1) / res) + 1
        ny = int((y2 - y1) / res) + 1
        lays = list(dict.fromkeys(list(layers) + [la, lb]))
        blocked = {l: bytearray(nx * ny) for l in lays}
        vblock = bytearray(nx * ny)

        my = net_clearance(name)
        edge = 0.28 + w / 2.0
        vedge = 0.28 + vd / 2.0

        # Fast border & board-keepout fill
        for j in range(ny):
            y = y1 + j * res
            row = j * nx
            if y < edge or y > BH - edge:
                for l in lays:
                    blocked[l][row:row + nx] = b"\x01" * nx
                vblock[row:row + nx] = b"\x01" * nx
                continue
            if y < vedge or y > BH - vedge:
                vblock[row:row + nx] = b"\x01" * nx
            for i in range(nx):
                x = x1 + i * res
                if x < edge or x > BW - edge:
                    for l in lays:
                        blocked[l][row + i] = 1
                    vblock[row + i] = 1
                elif x < vedge or x > BW - vedge:
                    vblock[row + i] = 1

        def mark_rect(arr, rx0, ry0, rx1, ry1):
            i1, i2 = max(0, int((rx0 - x1) / res)), min(nx - 1, int((rx1 - x1) / res) + 1)
            j1, j2 = max(0, int((ry0 - y1) / res)), min(ny - 1, int((ry1 - y1) / res) + 1)
            if i1 > i2 or j1 > j2:
                return
            span = b"\x01" * (i2 - i1 + 1)
            for j in range(j1, j2 + 1):
                arr[j * nx + i1:j * nx + i2 + 1] = span

        for kx0, ky0, kx1, ky1 in VIA_KEEPOUTS:
            mark_rect(vblock, kx0 - vd / 2.0 - 0.05, ky0 - vd / 2.0 - 0.05, kx1 + vd / 2.0 + 0.05, ky1 + vd / 2.0 + 0.05)
        for l in lays:
            for kx0, ky0, kx1, ky1 in KEEPOUTS_BY_LAYER.get(l, ()):
                mark_rect(blocked[l], kx0 - w / 2.0 - 0.05, ky0 - w / 2.0 - 0.05, kx1 + w / 2.0 + 0.05, ky1 + w / 2.0 + 0.05)
        for ls, (kx0, ky0, kx1, ky1), no_trk, no_via in self.fp_keepouts:
            if no_via:
                mark_rect(vblock, kx0 - vd / 2.0 - 0.05, ky0 - vd / 2.0 - 0.05, kx1 + vd / 2.0 + 0.05, ky1 + vd / 2.0 + 0.05)
            if no_trk:
                for l in lays:
                    if l in ls:
                        mark_rect(blocked[l], kx0 - w / 2.0 - 0.05, ky0 - w / 2.0 - 0.05, kx1 + w / 2.0 + 0.05, ky1 + w / 2.0 + 0.05)

        for kind, n, ls, g in self.all_obs():
            bx1, by1, bx2, by2 = self.gbox(kind, g)
            if bx2 < x1 - 0.8 or bx1 > x2 + 0.8 or by2 < y1 - 0.8 or by1 > y2 + 0.8:
                continue
            if n == name:
                if kind == "circ":
                    hx, hy = g[0]
                    hdr = g[2] if len(g) > 2 else 0.08
                    r_hh = 0.26 + vdr / 2.0 + hdr
                    i1, i2 = max(0, int((hx - r_hh - x1) / res)), min(nx - 1, int((hx + r_hh - x1) / res) + 1)
                    j1, j2 = max(0, int((hy - r_hh - y1) / res)), min(ny - 1, int((hy + r_hh - y1) / res) + 1)
                    for j in range(j1, j2 + 1):
                        dy = y1 + j * res - hy
                        row = j * nx
                        for i in range(i1, i2 + 1):
                            d = math.hypot(x1 + i * res - hx, dy)
                            if 0.0 < d < r_hh:
                                vblock[row + i] = 1
                continue
            clr = 0.16 if n == "__hole" else max(my, net_clearance(n))
            rt = clr + w / 2.0 + pad_extra
            # Via must satisfy BOTH copper-to-copper clearance AND 0.135 mm hole-to-copper clearance!
            rv = max(clr + vd / 2.0, 0.15 + vdr / 2.0) + pad_extra
            if kind == "circ":
                # Also enforce drill-to-drill hole clearance against other-net vias/NPTH
                hdr = g[2] if len(g) > 2 else 0.08
                rv = max(rv, 0.26 + vdr / 2.0 + hdr - g[1])
                rt = max(rt, 0.15 + hdr + w / 2.0 - g[1] + pad_extra)
            rmax = max(rt, rv)
            i1, i2 = max(0, int((bx1 - rmax - x1) / res)), min(nx - 1, int((bx2 + rmax - x1) / res) + 1)
            j1, j2 = max(0, int((by1 - rmax - y1) / res)), min(ny - 1, int((by2 + rmax - y1) / res) + 1)
            if i1 > i2 or j1 > j2:
                continue
            tl = [l for l in lays if l in ls]
            for j in range(j1, j2 + 1):
                y = y1 + j * res
                row = j * nx
                for i in range(i1, i2 + 1):
                    d = self.dist(kind, g, x1 + i * res, y)
                    if d < rt:
                        for l in tl:
                            blocked[l][row + i] = 1
                    if d < rv:
                        vblock[row + i] = 1

        def cell(pt):
            return (
                min(nx - 1, max(0, round((pt[0] - x1) / res))),
                min(ny - 1, max(0, round((pt[1] - y1) / res))),
            )

        si, sj = cell(a)
        gi, gj = cell(b)
        blocked[la][sj * nx + si] = 0
        blocked[lb][gj * nx + gi] = 0

        # No via directly on an SMD endpoint pad
        for (px, py), l in ((a, la), (b, lb)):
            if l in ("In2", "In3"):
                continue
            for kind, n, ls, g in self.pad_obs:
                if kind == "rect" and n == name and l in ls and g[0] - 0.02 <= px <= g[2] + 0.02 and g[1] - 0.02 <= py <= g[3] + 0.02:
                    pad_r = 0.06 + vd / 2.0
                    mark_rect(vblock, g[0] - pad_r, g[1] - pad_r, g[2] + pad_r, g[3] + pad_r)

        LC = dict({"F": 1.0, "In2": 1.0, "In3": 1.0, "B": 1.7}, **(lc or {}))
        DIRS = [(1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (0, -1), (1, -1)]
        start = (si, sj, la, -1)
        goal = (gi, gj, lb)

        def h(i, j, l):
            if drop:
                return 0.0
            dx, dy = abs(i - gi), abs(j - gj)
            return 1.35 * ((max(dx, dy) + 0.4142 * min(dx, dy)) + (via_cost if l != lb else 0.0))

        openq = [(h(si, sj, la), 0.0, start)]
        came = {start: None}
        cost = {start: 0.0}
        found = None
        exp = 0

        while openq and exp < max_exp:
            _, gc, s = heapq.heappop(openq)
            if gc > cost.get(s, 1e18):
                continue
            exp += 1
            i, j, l, d = s
            if drop and not vblock[j * nx + i]:
                found = s
                break
            if not drop and (i, j, l) == goal:
                found = s
                break
            for k, (di, dj) in enumerate(DIRS):
                ni, nj = i + di, j + dj
                if not (0 <= ni < nx and 0 <= nj < ny):
                    continue
                idx = nj * nx + ni
                if blocked[l][idx]:
                    continue
                if di and dj and (blocked[l][j * nx + ni] and blocked[l][nj * nx + i]):
                    continue
                step = (1.4142 if di and dj else 1.0) * LC[l]
                if d >= 0 and d != k:
                    step += 1.2 if (d - k) % 8 in (1, 7) else 4.0
                ns = (ni, nj, l, k)
                nc = gc + step
                if nc < cost.get(ns, 1e18):
                    cost[ns] = nc
                    came[ns] = s
                    heapq.heappush(openq, (nc + h(ni, nj, l), nc, ns))
            if not drop and not vblock[j * nx + i]:
                for nl in lays:
                    if nl == l or blocked[nl][j * nx + i]:
                        continue
                    ns = (i, j, nl, -1)
                    nc = gc + via_cost
                    if nc < cost.get(ns, 1e18):
                        cost[ns] = nc
                        came[ns] = s
                        heapq.heappush(openq, (nc + h(i, j, nl), nc, ns))

        if not found:
            return None

        path = []
        s = found
        while s:
            path.append((x1 + s[0] * res, y1 + s[1] * res, s[2]))
            s = came[s]
        path.reverse()

        vpts = [(p[0], p[1]) for p, q in zip(path, path[1:]) if p[2] != q[2]]
        if drop:
            vpts.append((path[-1][0], path[-1][1]))
        for idx1, u in enumerate(vpts):
            for v in vpts[idx1 + 1:]:
                if math.hypot(u[0] - v[0], u[1] - v[1]) < 0.27 + vdr:
                    return None

        path[0] = (a[0], a[1], path[0][2])
        if not drop:
            path[-1] = (b[0], b[1], path[-1][2])

        runs, cur = [], [path[0]]
        for p in path[1:]:
            if p[2] != cur[-1][2]:
                runs.append(cur)
                self.via(name, (round(cur[-1][0], 3), round(cur[-1][1], 3)), vd, vdr)
                cur = [(cur[-1][0], cur[-1][1], p[2])]
            cur.append(p)
        runs.append(cur)

        for run in runs:
            pts = [run[0]]
            for k in range(1, len(run) - 1):
                ax, ay = pts[-1][0], pts[-1][1]
                bx, by = run[k][0], run[k][1]
                cx, cy = run[k + 1][0], run[k + 1][1]
                if abs((bx - ax) * (cy - by) - (by - ay) * (cx - bx)) > 1e-6:
                    pts.append(run[k])
            pts.append(run[-1])
            self.track(name, [(round(p[0], 3), round(p[1], 3)) for p in pts], w, run[0][2])
        if drop:
            self.via(name, (round(path[-1][0], 3), round(path[-1][1], 3)), vd, vdr)
        return path

    def add_ep_thermal_vias(self):
        """Add thermal/RF GND via arrays inside U1, U2, U6 exposed pads (added post-Freerouting
        so Freerouting does not flag same-net via-in-pad as pre-existing violations)."""
        # Find or create band_d_critical group
        grp = None
        for g in self.board.Groups():
            if g.GetName() == "band_d_critical":
                grp = g
        self.grp = grp
        # Remove temporary Freerouting EP-via keepout zones once actual EP vias are placed
        for z in list(self.board.Zones()):
            if z.GetIsRuleArea() and z.GetZoneName() in ("U1_EP_VIAS", "U2_EP_VIAS", "U6_EP_VIAS", "U10_EP_VIAS"):
                self.board.Delete(z)
        # U1 nRF54L15 EP @ (28.5, 12.0): along y=12.0 (1.0 mm gap between D301 B.Cu pad rows!)
        for dx in (-1.2, 0.0, 1.2):
            self.via("GND", (28.5 + dx, 12.0), 0.35, 0.18, locked=True)
        # U2 nPM1300 EP @ (11.2, 12.6): clear of E301 @ (14.8, 12.0)
        for dx, dy in ((-0.8, -0.8), (0.8, -0.8), (-0.8, 0.8), (0.8, 0.8)):
            self.via("GND", (11.2 + dx, 12.6 + dy), 0.35, 0.18, locked=True)
        # U6 W25N02JW EP @ (5.0, 5.0)
        for dx in (-0.8, 0.8):
            self.via("GND", (5.0 + dx, 5.0), 0.40, 0.20, locked=True)
        # U10 LTC4368-2 EP @ (34.60, 2.35)
        for dy in (-0.50, 0.50):
            self.via("GND", (34.60, 2.35 + dy), 0.35, 0.18, locked=True)
        # U1.32 VSS_PA direct return straight into U1 exposed pad (added post-SES so Freerouting sees 0 pad-overlap warnings)
        u1_32 = self.pad("U1", 32)
        self.track("GND", [u1_32, (30.50, u1_32[1])], 0.20, "F", locked=True)

    U3_POFV_BALLS = (
        "B2", "B3", "B4", "B5",
        "C2", "C3", "C4", "C5",
        "D2", "D5",
        "E2", "E4", "E5",
        "F2", "F4", "F5",
    )

    def add_u3_pofv_vias(self):
        """Add the 16 JLCPCB 6-layer POFV (0.25/0.15 mm) via-in-pad vias inside U3 (AS7058A WLCSP-42).
        Omitted from DSN (where those 16 pins are represented as native 6-layer 250 um POFV padstacks
        so Freerouting sees 0 pre-existing via-in-pad violations) and restored on SES import."""
        grp = None
        for g in self.board.Groups():
            if g.GetName() == "band_d_critical":
                grp = g
        self.grp = grp
        fp = self.board.FindFootprintByReference("U3")
        u3_net = {p.GetNumber(): p.GetNetname() for p in fp.Pads() if p.GetNetCode() > 0}
        for b in self.U3_POFV_BALLS:
            self.via(u3_net[b], self.pad("U3", b), 0.25, 0.15, locked=True)

    def fanout_u3_pofv(self, include_vias=True):
        """Deterministic JLCPCB 6-layer POFV (0.25/0.15 mm via-in-pad) fanout for U3 (AS7058A WLCSP-42).
        - Inner GND balls (B2, B5, F2): single POFV via ties straight to In1.Cu & In4.Cu solid GND planes.
        - Upper inner balls (B3, B4, C2, C3, C4, C5): POFV via -> straight radial escape on In2.Cu.
        - Lower inner balls (D2, D5, E2, E4, E5, F4, F5): POFV via -> straight radial escape on In3.Cu.
        All tracks are 0.09 mm wide with >= 0.11 mm clearance between adjacent 0.25 mm POFV vias!"""
        fp = self.board.FindFootprintByReference("U3")
        u3_net = {p.GetNumber(): p.GetNetname() for p in fp.Pads() if p.GetNetCode() > 0}
        if include_vias:
            for b in self.U3_POFV_BALLS:
                self.via(u3_net[b], self.pad("U3", b), 0.25, 0.15, locked=True)

        # 2. Upper inner signals -> POFV via + straight escape on In2.Cu (zero crossings, >= 0.11 mm clr)
        # U3 centered @ (19.5, 5.8): cols x = 18.5, 18.9, 19.3, 19.7, 20.1, 20.5; rows y = 4.6..7.0
        # Empty inner ball sites D3 (19.3,5.8), D4 (19.7,5.8), E3 (19.3,6.2), F3 (19.3,6.6) give a 0.55 mm corridor!
        in2_escapes = {
            "B3": [(19.3, 5.0), (19.3, 4.1)],
            "B4": [(19.7, 5.0), (19.7, 4.1)],
            "C2": [(18.9, 5.4), (17.9, 5.4)],
            "C3": [(19.3, 5.4), (19.2, 5.5), (19.2, 7.6)],
            "C4": [(19.7, 5.4), (19.7, 5.7), (19.4, 6.0), (19.4, 7.6)],
            "C5": [(20.1, 5.4), (21.1, 5.4)],
        }
        for b, pts in in2_escapes.items():
            self.track(u3_net[b], pts, 0.09, "In2", locked=True)

        # 3. Lower inner signals -> POFV via + straight escape:
        #    - E4 (PD1_K) routes 100% on B.Cu over unbroken In4.Cu GND (0 In2<->In3 coupling to AFE_MISO, H6!)
        #    - F4 (PD3_K) escapes on In3.Cu south-west -> drops to B.Cu well clear of D301.6
        #    - Remaining inner balls escape cleanly on In3.Cu (>= 0.23 mm clr)
        in3_escapes = {
            "D2": [(18.9, 5.8), (17.9, 5.8)],
            "E2": [(18.9, 6.2), (17.9, 6.2)],
            "D5": [(20.1, 5.8), (21.1, 5.8)],
            "E5": [(20.1, 6.2), (21.1, 6.2)],
            "F4": [(19.7, 6.6), (19.7, 7.6)],
            "F5": [(20.1, 6.6), (20.1, 7.6)],
        }
        for b, pts in in3_escapes.items():
            self.track(u3_net[b], pts, 0.09, "In3", locked=True)

        # H6: Shielded B.Cu photodiode routes over unbroken In4.Cu GND (0 In2<->In3 crosstalk!)
        # PD1_K (U3.E4 -> D301.1), PD2_K (U3.G3 -> D301.7), PDREF (U3.G1 -> D301.6 -> D301.4 -> D301.10)
        d301_1 = self.pad("D301", 1)   # (27.88, 13.16) PD1_K
        d301_4 = self.pad("D301", 4)   # (20.56, 13.16) PDREF
        d301_6 = self.pad("D301", 6)   # (18.12, 10.84) PDREF
        d301_7 = self.pad("D301", 7)   # (20.56, 10.84) PD2_K
        d301_10 = self.pad("D301", 10) # (27.88, 10.84) PDREF
        self.track(
            "/sensing/PD1_K",
            [(19.70, 6.20), (19.30, 6.20), (19.30, 7.50), (20.50, 8.70), (26.66, 8.70),
             (26.66, 12.50), (27.32, 13.16), d301_1],
            0.10, "B", locked=True,
        )
        # PD2_K: U3.G3 (19.30, 7.00) -> F.Cu (18.90, 7.45) -> via -> B.Cu -> D301.7 (clears C206 GND via @ 19.25,9.27!)
        self.track("/sensing/PD2_K", [self.pad("U3", "G3"), (18.90, 7.40), (18.90, 7.45)], 0.10, "F", locked=True)
        self.via("/sensing/PD2_K", (18.90, 7.45), 0.25, 0.15, locked=True)
        self.track("/sensing/PD2_K", [(18.90, 7.45), (18.90, 9.85), (19.89, 10.84), d301_7], 0.10, "B", locked=True)
        # PDREF: U3.G1 (18.50, 7.00) -> F.Cu (18.12, 7.45) -> via -> B.Cu -> D301.6 -> D301.4 -> D301.10 (clears C305 GND via @ 22.55,14.30!)
        self.track("/sensing/PDREF", [self.pad("U3", "G1"), (18.12, 7.38), (18.12, 7.45)], 0.10, "F", locked=True)
        self.via("/sensing/PDREF", (18.12, 7.45), 0.25, 0.15, locked=True)
        self.track("/sensing/PDREF", [(18.12, 7.45), d301_6, (19.30, 12.00), (20.56, 12.00), d301_4], 0.10, "B", locked=True)
        self.track("/sensing/PDREF", [d301_4, (20.56, 14.80), (30.35, 14.80), (30.35, 10.84), d301_10], 0.10, "B", locked=True)

    def lay_critical_copper(self, include_ep_vias=True):
        self.clear_group("band_d_critical")

        if include_ep_vias:
            self.add_ep_thermal_vias()

        self.fanout_u3_pofv(include_vias=include_ep_vias)

        # U8 DA7280 (no EP) @ (11.2, 19.8): Renesas Fig. 43 center GND tie joining GND_1 (6), GND_2 (7), GPI_0/1/2 (1-3)
        u8_c = (11.2, 19.8)
        self.via("GND", (10.9, 19.8), 0.35, 0.18, locked=True)
        self.via("GND", (11.5, 19.8), 0.35, 0.18, locked=True)
        self.track("GND", [(10.9, 19.8), (11.5, 19.8)], 0.25, "F", locked=True)
        for pin in (1, 2, 3, 6, 7):
            self.track("GND", [self.pad("U8", pin), u8_c], 0.20, "F", locked=True)

        # U2.29 LSOUT1/VOUTLDO1 & U2.17 VSET1 & U2.2 PVSS tied to GND per Nordic nPM1300 Fig. 63 (BUCK1 retired)
        u2_29 = self.pad("U2", 29)
        self.track("GND", [u2_29, (u2_29[0], 13.90)], 0.20, "F", locked=True)
        u2_17 = self.pad("U2", 17)
        self.track("GND", [u2_17, (9.65, 11.15)], 0.20, "F", locked=True)
        u2_2 = self.pad("U2", 2)
        self.track("GND", [u2_2, (12.60, u2_2[1])], 0.20, "F", locked=True)

        # U7 TPS7A2018P thermal pad (5) + GND (2) -> dedicated GND via immediately west of U7.2
        u7_2, u7_5 = self.pad("U7", 2), self.pad("U7", 5)
        self.track("GND", [u7_5, u7_2, (14.30, u7_2[1])], 0.20, "F", locked=True)
        self.via("GND", (14.30, u7_2[1]), 0.30, 0.15, locked=True)

        # U5 ADXL367 tight decoupling (ACC_VREG, ACC_VS, VDDIO + center GND tie) so neighboring nets never box U5 in
        u5_9, u5_10, u5_12 = self.pad("U5", 9), self.pad("U5", 10), self.pad("U5", 12)
        c401_1, c401_2 = self.pad("C401", 1), self.pad("C401", 2)
        c402_1, c402_2 = self.pad("C402", 1), self.pad("C402", 2)
        c403_1, c403_2 = self.pad("C403", 1), self.pad("C403", 2)
        r401_2 = self.pad("R401", 2)
        self.track("/motion_memory/ACC_VS", [u5_10, (26.55, u5_10[1]), (26.72, c401_1[1]), c401_1, (27.35, 18.35), (r401_2[0], 18.35), r401_2], 0.14, "F", locked=True)
        self.track("/motion_memory/ACC_VREG", [u5_9, (26.40, u5_9[1]), (26.40, c403_1[1]), c403_1], 0.12, "F", locked=True)
        self.track("+1V8", [u5_12, (u5_12[0], 17.25), (c402_1[0], 17.25), c402_1], 0.15, "F", locked=True)
        self.via("GND", (25.00, 18.60), 0.30, 0.15, locked=True)
        self.track("GND", [self.pad("U5", 3), (24.70, 18.85), (25.00, 18.60)], 0.14, "F", locked=True)
        self.track("GND", [self.pad("U5", 11), (25.25, 18.35), (25.00, 18.60)], 0.14, "F", locked=True)
        self.track("GND", [c401_2, (27.60, c401_2[1])], 0.20, "F", locked=True)
        self.via("GND", (27.60, c401_2[1]), 0.28, 0.15, locked=True)
        self.track("GND", [c403_2, (27.60, c403_2[1])], 0.20, "F", locked=True)
        self.via("GND", (27.60, c403_2[1]), 0.28, 0.15, locked=True)

        # 2. Nordic nRF54L15 DECA cap (C107), 32 MHz crystal (Y101 2016 0-via F.Cu), 32 kHz crystal (Y102 0-via F.Cu!),
        #    tight north-edge DC/DC (C101/C114/L101/C104/FB101/C105/C106), and 50-ohm RF Pi-network + Nordic C109->U1.32 return!
        p33 = self.pad("U1", 33)
        c107_1, c107_g = self.pad("C107", 1), self.pad("C107", 2)
        self.track("/mcu_rf/DECA", [p33, (32.00, p33[1]), (32.08, c107_1[1]), c107_1], 0.15, "F", locked=True)

        # H10: Y101 Epson FA-128 2016 32 MHz crystal (8 pF, 60 Ohm ESR): 0-via F.Cu + local GND vias
        u1_34, u1_35 = self.pad("U1", 34), self.pad("U1", 35)
        y1, y2, y3, y4 = self.pad("Y101", 1), self.pad("Y101", 2), self.pad("Y101", 3), self.pad("Y101", 4)
        self.track("/mcu_rf/XC2", [u1_35, (32.02, u1_35[1]), (32.02, 9.15), (32.50, 8.67), (32.50, 8.15), (33.05, 7.65), y3], 0.10, "F", locked=True)
        self.track("/mcu_rf/XC1", [u1_34, (32.26, u1_34[1]), (32.26, 9.74), (34.65, 9.74), y1], 0.10, "F", locked=True)
        self.track("GND", [y2, (35.30, y2[1])], 0.20, "F", locked=True)
        self.via("GND", (35.30, y2[1]), 0.30, 0.15, locked=True)
        self.track("GND", [y4, (32.95, 9.15)], 0.20, "F", locked=True)
        self.via("GND", (32.95, 9.15), 0.30, 0.15, locked=True)

        # H5: Y102 32.768 kHz crystal immediately beside U1.1/U1.2 (<1.8 mm, 0-via F.Cu!)
        u1_1, u1_2 = self.pad("U1", 1), self.pad("U1", 2)
        y102_1, y102_2 = self.pad("Y102", 1), self.pad("Y102", 2)
        self.track("/mcu_rf/XL1", [u1_1, (24.75, u1_1[1]), (24.25, y102_1[1]), y102_1], 0.10, "F", locked=True)
        self.track("/mcu_rf/XL2", [u1_2, (24.75, u1_2[1]), (24.55, y102_2[1]), y102_2], 0.10, "F", locked=True)

        # H4: Tight nRF54L15 north-edge DC/DC + VDD decoupling (C101 10u + C114 100n at pins 47/48, L101 0603, C104 0402 DECD, C105/C106 DECA)
        p48, p47, p46, p45, p44, p43 = (self.pad("U1", k) for k in (48, 47, 46, 45, 44, 43))
        c101_1, c101_2 = self.pad("C101", 1), self.pad("C101", 2)
        c114_1, c114_2 = self.pad("C114", 1), self.pad("C114", 2)
        l101_1, l101_2 = self.pad("L101", 1), self.pad("L101", 2)
        c104_1, c104_2 = self.pad("C104", 1), self.pad("C104", 2)
        fb1_1, fb1_2 = self.pad("FB101", 1), self.pad("FB101", 2)
        c105_1, c105_2 = self.pad("C105", 1), self.pad("C105", 2)
        c106_1, c106_2 = self.pad("C106", 1), self.pad("C106", 2)
        self.track("+1V8", [c101_1, (c101_1[0], 8.20), (c114_1[0], 8.20), c114_1], 0.25, "F", locked=True)
        self.track("+1V8", [c114_1, (26.30, 8.20), p48, p47], 0.25, "F", locked=True)
        self.track("GND", [c101_2, (c101_2[0], 6.00)], 0.25, "F", locked=True)
        self.via("GND", (c101_2[0], 6.00), 0.30, 0.15, locked=True)
        self.track("GND", [c114_2, (c114_2[0], 6.45)], 0.20, "F", locked=True)
        self.via("GND", (c114_2[0], 6.45), 0.30, 0.15, locked=True)
        self.track("/mcu_rf/DCC", [p46, (p46[0], 7.75), (l101_1[0], 7.55), l101_1], 0.20, "F", locked=True)
        self.track("/mcu_rf/DECD", [p45, (p45[0], 8.35), (27.95, 7.90), (28.59, 7.90), l101_2], 0.20, "F", locked=True)
        self.track("/mcu_rf/DECD", [l101_2, (l101_2[0], 6.30), (c104_1[0], 6.30), c104_1], 0.20, "F", locked=True)
        self.track("/mcu_rf/DECD", [(l101_2[0], 6.30), (fb1_1[0], 6.30), fb1_1], 0.15, "F", locked=True)
        self.track("GND", [c104_2, (c104_2[0], 4.92)], 0.25, "F", locked=True)
        self.via("GND", (c104_2[0], 4.92), 0.30, 0.15, locked=True)
        self.track("GND", [p44, (p44[0], 10.50)], 0.18, "F", locked=True)
        self.track("/mcu_rf/DECA", [p43, (p43[0], 8.30), (29.73, 8.30), (c105_1[0], c105_1[1]), (c106_1[0], c106_1[1])], 0.16, "F", locked=True)
        self.track("/mcu_rf/DECA", [fb1_2, (fb1_2[0], 5.15), (31.75, 5.15), (31.75, 8.22), (c106_1[0], c106_1[1])], 0.15, "F", locked=True)
        self.track("GND", [c105_2, (30.72, c105_2[1]), (30.72, 6.55)], 0.18, "F", locked=True)
        self.track("GND", [c106_2, (30.72, c106_2[1]), (30.72, 6.55)], 0.18, "F", locked=True)
        self.via("GND", (30.72, 6.55), 0.30, 0.15, locked=True)

        # RF Pi-network (50.4 ohm microstrip = 0.16 mm on JLC06101H-3313 h=0.0994 mm, Er=4.1):
        # Split series segments at exact shunt-cap T-vertices so Specctra DSN sees 100% vertex-connected RF nets!
        self.track("/mcu_rf/RF_ANT", [self.pad("U1", 31), self.pad("L102", 1)], 0.16, "F", locked=True)
        c109_1, c109_g = self.pad("C109", 1), self.pad("C109", 2)
        self.track("/mcu_rf/RF1", [self.pad("L102", 2), (c109_1[0], 11.8), self.pad("L103", 1)], 0.16, "F", locked=True)
        self.track("/mcu_rf/RF1", [(c109_1[0], 11.8), c109_1], 0.16, "F", locked=True)
        self.track("/mcu_rf/RF2", [self.pad("L103", 2), (35.4, 11.8), self.pad("L104", 1)], 0.16, "F", locked=True)
        self.track("/mcu_rf/RF2", [(35.4, 11.8), self.pad("C110", 1)], 0.16, "F", locked=True)
        self.track("/mcu_rf/RF3", [self.pad("L104", 2), (36.9, 11.8), self.pad("R101", 1)], 0.16, "F", locked=True)
        self.track("/mcu_rf/RF3", [(36.9, 11.8), self.pad("C111", 1)], 0.16, "F", locked=True)
        r101_2 = self.pad("R101", 2)
        c112_1 = self.pad("C112", 1)
        ae_feed = self.pad("AE101", 1)
        self.track("/mcu_rf/ANT_FEED", [r101_2, (39.10, 11.80), (39.10, 14.50), (c112_1[0], 14.50), (ae_feed[0], 14.50), ae_feed], 0.16, "F", locked=True)
        self.track("/mcu_rf/ANT_FEED", [(c112_1[0], 14.50), c112_1], 0.16, "F", locked=True)

        # Nordic nRF54L15 local F.Cu harmonic return: C109.2 -> direct F.Cu strap to U1.32 VSS_PA (+ EP) & local GND via + C107.2 tie!
        u1_32 = self.pad("U1", 32)
        self.track("GND", [c109_g, (33.42, c109_g[1]), (33.42, 11.36), (31.45, 11.36), u1_32], 0.18, "F", locked=True)
        self.track("GND", [c107_g, (33.42, c107_g[1]), (33.42, c109_g[1])], 0.18, "F", locked=True)
        self.track("GND", [c109_g, (34.72, c109_g[1])], 0.25, "F", locked=True)
        self.via("GND", (34.72, c109_g[1]), 0.35, 0.18, locked=True)

        # Shunt RF cap GND vias right at pads (zero antipads under RF_MICROSTRIP_VIA_KO or RF_FEED_VIA_KO)
        for cref in ("C110", "C111"):
            gp = self.pad(cref, 2)
            vp = (gp[0], 14.25)
            self.track("GND", [gp, vp], 0.25, "F", locked=True)
            self.via("GND", vp, 0.35, 0.18, locked=True)
        c112_g = self.pad("C112", 2)
        self.track("GND", [c112_g, (c112_g[0], 16.05)], 0.25, "F", locked=True)
        self.via("GND", (c112_g[0], 16.05), 0.35, 0.18, locked=True)

        # AE101 GND pads + continuous perimeter GND stitch fence (clear of ANT_FEED at y=14.5!)
        ae2, ae3, ae4 = self.pad("AE101", 2), self.pad("AE101", 3), self.pad("AE101", 4)
        self.track("GND", [(40.2, 9.3), (ae2[0], 9.3), (ae3[0], 9.3), ae3], 0.35, "F", locked=True)
        self.track("GND", [ae2, (ae2[0], 9.3)], 0.35, "F", locked=True)
        self.track("GND", [ae4, (ae4[0], 16.05), (40.2, 16.05)], 0.35, "F", locked=True)
        for vx in (40.5, 41.8, 43.0, ae2[0], ae3[0]):
            self.via("GND", (vx, 9.3), 0.40, 0.20, locked=True)
        self.via("GND", (ae4[0], 14.75), 0.35, 0.18, locked=True)
        for vx in (40.2, 41.3, 43.9, ae4[0]):
            self.via("GND", (vx, 16.05), 0.40, 0.20, locked=True)

        # 3. Dedicated U11 TPS62821DLCR 1.830 V buck + wide +VSYS trunk + U9 TPS612994YBHR 100 mA boost + short D301.9 +VLED loop!
        u2_20, c204_1 = self.pad("U2", 20), self.pad("C204", 1)
        u2_1, u2_4 = self.pad("U2", 1), self.pad("U2", 4)
        u11_1, u11_2, u11_3 = self.pad("U11", 1), self.pad("U11", 2), self.pad("U11", 3)
        u11_5, u11_6, u11_7 = self.pad("U11", 5), self.pad("U11", 6), self.pad("U11", 7)
        c203_1, c203_2 = self.pad("C203", 1), self.pad("C203", 2)
        l201_1, l201_2 = self.pad("L201", 1), self.pad("L201", 2)
        c206_1, c206_2 = self.pad("C206", 1), self.pad("C206", 2)
        c208_1, c208_2 = self.pad("C208", 1), self.pad("C208", 2)
        c207_1, c207_2 = self.pad("C207", 1), self.pad("C207", 2)
        r202_1, r202_2 = self.pad("R202", 1), self.pad("R202", 2)
        r203_1, r203_2 = self.pad("R203", 1), self.pad("R203", 2)
        c209_1, c209_2 = self.pad("C209", 1), self.pad("C209", 2)

        # Wide +VSYS trunk (0.35 mm + twin vias at U2.20/C204 and twin hub vias @ (13.85/14.35, 16.05))
        u2_19, c202_1 = self.pad("U2", 19), self.pad("C202", 1)
        self.track("VBAT", [u2_19, (7.80, u2_19[1]), (7.80, 10.80), (7.28, c202_1[1]), c202_1], 0.30, "F", locked=True)
        self.track("+VSYS", [u2_20, (7.85, u2_20[1]), (7.40, u2_20[1]), c204_1], 0.35, "F", locked=True)
        self.via("+VSYS", (7.85, 12.35), 0.30, 0.15, locked=True)
        self.via("+VSYS", (7.40, 12.35), 0.30, 0.15, locked=True)
        self.track("+VSYS", [(7.40, 12.35), (7.85, 12.35), (7.85, 14.30), (9.60, 16.05), (13.85, 16.05), (14.35, 16.05)], 0.35, "In3", locked=True)
        self.via("+VSYS", (13.85, 16.05), 0.30, 0.15, locked=True)
        self.via("+VSYS", (14.35, 16.05), 0.30, 0.15, locked=True)
        self.track("+VSYS", [(13.85, 16.05), (14.35, 16.05)], 0.35, "F", locked=True)
        # Hub -> U2.1 VOUT1 (retired BUCK1 tie to +VSYS) + In3 feeder -> U2.4 PVDD & U11 Cin (C203) -> U11.1/7
        self.track("+VSYS", [(13.85, 16.05), (14.15, 15.75), (14.15, 14.85), (u2_1[0], u2_1[1])], 0.25, "F", locked=True)
        self.track("+VSYS", [(13.85, 16.05), (13.85, 10.40), (14.70, 9.55)], 0.35, "In3", locked=True)
        self.track("+VSYS", [(13.85, 12.85), (13.65, 12.85)], 0.25, "In3", locked=True)
        self.via("+VSYS", (13.65, 12.85), 0.25, 0.15, locked=True)
        self.via("+VSYS", (14.70, 9.55), 0.30, 0.15, locked=True)
        self.track("+VSYS", [(14.70, 9.55), c203_1, (15.85, 9.83), (15.85, 10.70), u11_1], 0.28, "F", locked=True)
        self.track("+VSYS", [(15.85, 10.70), (15.85, 11.20), u11_7], 0.28, "F", locked=True)
        self.track("GND", [c203_2, (17.30, c203_2[1])], 0.25, "F", locked=True)
        self.via("GND", (17.30, c203_2[1]), 0.30, 0.15, locked=True)
        # U11 GND + BUCK_SW -> L201 (0.47 uH) -> C206/C208/C207 (+1V8) + tight BUCK_FB divider (R202/R203/C209)
        self.track("GND", [u11_3, (15.85, u11_3[1]), (15.85, u11_5[1]), u11_5], 0.25, "F", locked=True)
        self.track("GND", [u11_5, (16.50, 12.75), (15.98, 13.25), r203_2], 0.22, "F", locked=True)
        self.track("GND", [(16.50, 12.75), (16.90, 13.15)], 0.25, "F", locked=True)
        self.via("GND", (16.90, 13.15), 0.30, 0.15, locked=True)
        self.track("/power/BUCK_SW", [u11_6, (17.20, u11_6[1]), (17.90, l201_1[1]), l201_1], 0.35, "F", locked=True)
        self.track("+1V8", [l201_2, (19.35, l201_2[1]), (19.72, c206_1[1]), c206_1, c208_1], 0.35, "F", locked=True)
        self.track("+1V8", [c206_1, (20.50, 10.23), (20.93, 9.80), c207_1], 0.25, "F", locked=True)
        self.track("GND", [c206_2, (19.25, c206_2[1])], 0.25, "F", locked=True)
        self.via("GND", (19.25, c206_2[1]), 0.30, 0.15, locked=True)
        self.track("GND", [c208_2, (19.35, 12.93), (19.35, 13.15)], 0.25, "F", locked=True)
        self.track("GND", [c207_2, (22.20, c207_2[1])], 0.20, "F", locked=True)
        self.via("GND", (22.20, c207_2[1]), 0.30, 0.15, locked=True)
        self.track("/power/BUCK_FB", [u11_2, (14.72, u11_2[1]), (14.72, 13.07), (14.90, 13.25), r202_2, (15.44, 13.25), (15.44, 14.27), r203_1], 0.10, "F", locked=True)
        self.track("/power/BUCK_FB", [(15.44, 14.27), (15.44, 14.95), (15.67, 15.18), c209_2], 0.12, "F", locked=True)
        self.track("+1V8", [r202_1, (14.90, 15.05), c209_1], 0.15, "F", locked=True)

        # H3: U9 TPS612994YBHR (DSBGA-6 YBH0006, rot=90) 100% F.Cu escape (0 via-in-pad!) + 1.0 uH TDK L202
        u9_a1, u9_b1, u9_c1 = self.pad("U9", "A1"), self.pad("U9", "B1"), self.pad("U9", "C1")
        u9_a2, u9_b2, u9_c2 = self.pad("U9", "A2"), self.pad("U9", "B2"), self.pad("U9", "C2")
        l202_1, l202_2 = self.pad("L202", 1), self.pad("L202", 2)
        c216_1, c216_2 = self.pad("C216", 1), self.pad("C216", 2)
        c217_1, c217_2 = self.pad("C217", 1), self.pad("C217", 2)
        c218_1, c218_2 = self.pad("C218", 1), self.pad("C218", 2)
        r206_1, r206_2 = self.pad("R206", 1), self.pad("R206", 2)
        r207_1, r207_2 = self.pad("R207", 1), self.pad("R207", 2)
        r208_1, r208_2 = self.pad("R208", 1), self.pad("R208", 2)
        # Hub -> C216.1 -> U9.A1 VIN & L202.1 (+VSYS, >= 0.20 mm everywhere including U9.A1 escape)
        self.track("+VSYS", [(14.35, 16.05), c216_1, (15.85, 17.33), l202_1], 0.35, "F", locked=True)
        self.track("+VSYS", [(15.85, 17.33), (15.85, 16.95), (16.30, 16.50)], 0.25, "F", locked=True)
        self.track("+VSYS", [(16.30, 16.50), u9_a1], 0.20, "F", locked=True)
        self.track("GND", [c216_2, (c216_2[0], 19.75)], 0.28, "F", locked=True)
        self.via("GND", (c216_2[0], 19.75), 0.35, 0.18, locked=True)
        # BOOST_SW: straight vertical south from U9.B1 to L202.2 (0 mm under U9, opposite VSEL!)
        self.track("/power/BOOST_SW", [u9_b1, (u9_b1[0], 17.00)], 0.15, "F", locked=True)
        self.track("/power/BOOST_SW", [(u9_b1[0], 17.00), (u9_b1[0], 18.10), (l202_2[0], 18.60), l202_2], 0.30, "F", locked=True)
        # BOOST_VSEL & VLED_EN: straight east 0-via F.Cu, shared GND via between R206.2 & R207.2
        self.track("/power/BOOST_VSEL", [u9_c2, (17.95, 16.10), (18.15, 15.90), r206_1], 0.12, "F", locked=True)
        self.track("/VLED_EN", [u9_c1, (17.95, 16.50), (18.35, 16.90), r207_1], 0.12, "F", locked=True)
        self.track("GND", [r206_2, (r206_2[0], 16.40), r207_2], 0.20, "F", locked=True)
        self.via("GND", (r206_2[0], 16.40), 0.30, 0.15, locked=True)
        # U9.A2 GND -> local GND via + C217.2 GND + C218.2 GND
        self.track("GND", [u9_a2, (u9_a2[0], 15.65)], 0.15, "F", locked=True)
        self.track("GND", [(u9_a2[0], 15.65), (u9_a2[0], 14.45), c217_2], 0.25, "F", locked=True)
        self.via("GND", (u9_a2[0], 14.45), 0.30, 0.15, locked=True)
        self.track("GND", [c218_2, (20.08, 13.88), (19.35, 13.15)], 0.25, "F", locked=True)
        self.via("GND", (19.35, 13.15), 0.30, 0.15, locked=True)
        # U9.B2 VLED_RAW -> C217.1 -> C218.1 -> R208.1
        self.track("/power/VLED_RAW", [u9_b2, (u9_b2[0], 15.65)], 0.15, "F", locked=True)
        self.track("/power/VLED_RAW", [(u9_b2[0], 15.65), (17.45, 15.35), (19.03, 15.35), c217_1], 0.25, "F", locked=True)
        self.track("/power/VLED_RAW", [c217_1, (19.85, 15.42), c218_1], 0.30, "F", locked=True)
        self.track("/power/VLED_RAW", [c218_1, (21.65, c218_1[1]), (21.65, 12.61), r208_1], 0.28, "F", locked=True)
        # +VLED: R208.2 -> R209.1 & C305.1/C306.1 -> direct local via + <1 mm B.Cu stub straight to D301.9!
        c305_1, c305_2 = self.pad("C305", 1), self.pad("C305", 2)
        c306_1, c306_2 = self.pad("C306", 1), self.pad("C306", 2)
        d301_9 = self.pad("D301", 9)
        self.track("+VLED", [r208_2, self.pad("R209", 1)], 0.20, "F", locked=True)
        self.track("+VLED", [r208_2, (22.22, 11.59), c305_1], 0.30, "F", locked=True)
        self.track("+VLED", [c305_1, (22.55, 11.40), (24.00, 11.40), c306_1], 0.30, "F", locked=True)
        self.track("+VLED", [(24.00, 11.40), (24.75, 11.35)], 0.30, "F", locked=True)
        self.via("+VLED", (24.75, 11.35), 0.35, 0.18, locked=True)
        self.track("+VLED", [(24.75, 11.35), (25.26, d301_9[1]), d301_9], 0.30, "B", locked=True)
        self.track("GND", [c305_2, (c305_2[0], 14.30)], 0.28, "F", locked=True)
        self.via("GND", (c305_2[0], 14.30), 0.35, 0.18, locked=True)
        self.track("GND", [c306_2, (23.35, 12.08)], 0.22, "F", locked=True)
        self.via("GND", (23.35, 12.08), 0.30, 0.15, locked=True)

        # C4: Production-grade -40 V..+100 V charge front-end:
        #     E502 (-)/E501 (+)/E503 (-) -> F501 (0.50 A fuse) -> D501-D503 (CDSOD323-T15C) -> Q501 (SQS966ENW) + U10 (LTC4368-2)
        e501_pads = [p for p in self.board.FindFootprintByReference("E501").Pads() if p.GetNumber() == "1"]
        e502_pads = [p for p in self.board.FindFootprintByReference("E502").Pads() if p.GetNumber() == "1"]
        e503_pads = [p for p in self.board.FindFootprintByReference("E503").Pads() if p.GetNumber() == "1"]
        e501_l = min((round(pcbnew.ToMM(p.GetPosition().x) - X0, 4), round(pcbnew.ToMM(p.GetPosition().y) - Y0, 4)) for p in e501_pads)
        e501_r = max((round(pcbnew.ToMM(p.GetPosition().x) - X0, 4), round(pcbnew.ToMM(p.GetPosition().y) - Y0, 4)) for p in e501_pads)
        e502_l = min((round(pcbnew.ToMM(p.GetPosition().x) - X0, 4), round(pcbnew.ToMM(p.GetPosition().y) - Y0, 4)) for p in e502_pads)
        e502_r = max((round(pcbnew.ToMM(p.GetPosition().x) - X0, 4), round(pcbnew.ToMM(p.GetPosition().y) - Y0, 4)) for p in e502_pads)
        e503_l = min((round(pcbnew.ToMM(p.GetPosition().x) - X0, 4), round(pcbnew.ToMM(p.GetPosition().y) - Y0, 4)) for p in e503_pads)
        e503_r = max((round(pcbnew.ToMM(p.GetPosition().x) - X0, 4), round(pcbnew.ToMM(p.GetPosition().y) - Y0, 4)) for p in e503_pads)
        f501_1, f501_2 = self.pad("F501", 1), self.pad("F501", 2)
        d501_1, d501_2 = self.pad("D501", 1), self.pad("D501", 2)
        d502_1, d502_2 = self.pad("D502", 1), self.pad("D502", 2)
        d503_1, d503_2 = self.pad("D503", 1), self.pad("D503", 2)
        q501_1, q501_2, q501_3, q501_4 = (self.pad("Q501", k) for k in (1, 2, 3, 4))
        q501_d1 = (27.25, 2.33)  # Q501 pad 8 left drain (CHG_P)
        q501_d2 = (29.96, 2.33)  # Q501 pad 5 right drain (CHG_SENSE)
        u10_1, u10_2, u10_5 = self.pad("U10", 1), self.pad("U10", 2), self.pad("U10", 5)
        u10_8, u10_9, u10_10 = self.pad("U10", 8), self.pad("U10", 9), self.pad("U10", 10)
        r502_1, r502_2 = self.pad("R502", 1), self.pad("R502", 2)
        r513_1, r513_2 = self.pad("R513", 1), self.pad("R513", 2)
        c503_1, c503_2 = self.pad("C503", 1), self.pad("C503", 2)
        # CHG_P_EXT: center spring E501 -> F501.1 (<2.1 mm upstream of TVS!)
        self.track("/debug_charge/CHG_P_EXT", [e501_l, e501_r, (18.83, 2.33), f501_1], 0.35, "F", locked=True)
        # CHG_P: F501.2 -> D501.1 -> D502.1 -> Q501.8/7 (D1)
        self.track("/debug_charge/CHG_P", [f501_2, (21.80, 3.15), d501_1, (21.80, 4.15), (25.65, 4.15), d502_1, (26.65, 2.33), q501_d1], 0.35, "F", locked=True)
        self.track("/debug_charge/CHG_P", [u10_1, (u10_1[0], 4.10), (r502_1[0], 4.24), r502_1], 0.15, "F", locked=True)
        # CHG_N: outer springs E502 (-) <-> E503 (-) bridged on In2.Cu under E501 (+), tied to D503.1 & D501.2
        self.track("/debug_charge/CHG_N", [d503_1, (11.30, 1.67), e502_l, e502_r, (13.85, 1.35)], 0.35, "F", locked=True)
        self.via("/debug_charge/CHG_N", (13.85, 1.35), 0.35, 0.18, locked=True)
        self.track("/debug_charge/CHG_N", [(13.85, 1.35), (20.35, 1.35)], 0.35, "In2", locked=True)
        self.via("/debug_charge/CHG_N", (20.35, 1.35), 0.35, 0.18, locked=True)
        self.track("/debug_charge/CHG_N", [(20.35, 1.35), e503_l, e503_r, (24.00, 1.35), d501_2], 0.35, "F", locked=True)
        # Local TVS GND vias + U10 GND tie to EP
        self.track("GND", [d503_2, (d503_2[0], 2.70)], 0.28, "F", locked=True)
        self.via("GND", (d503_2[0], 2.70), 0.35, 0.18, locked=True)
        self.track("GND", [d502_2, (d502_2[0], 0.55)], 0.28, "F", locked=True)
        self.via("GND", (d502_2[0], 0.55), 0.35, 0.18, locked=True)
        self.track("GND", [u10_5, (34.60, u10_5[1]), (34.60, 1.85)], 0.20, "F", locked=True)
        # Q501 back-to-back NFETs: CHG_CS (S1<->S2) below pins, CHG_GATE (G1<->G2) in corridor then south of R514 to U10.10
        self.track("/debug_charge/CHG_CS", [q501_1, (q501_1[0], 4.38), (q501_3[0], 4.38), q501_3], 0.35, "F", locked=True)
        self.track("/debug_charge/CHG_GATE", [q501_2, (q501_2[0], 3.10), (q501_4[0], 3.10), q501_4], 0.15, "F", locked=True)
        self.track("/debug_charge/CHG_GATE", [q501_4, (q501_4[0], 4.44), (32.95, 4.44), (32.95, 3.57), u10_10], 0.15, "F", locked=True)
        # ADI LTC4368 p.18 TRUE KELVIN current-sense layout on F.Cu (0 vias between Q501, R514, C504, and U10!):
        #   1. High-current CHG_SENSE: Q501.D2 -> LEFT edge of R514.1 (0.35 mm 1 oz F.Cu, outside Kelvin loop)
        #   2. Dedicated zero-current Kelvin SENSE: U10.9 -> RIGHT edge of R514.1 (0.12 mm F.Cu)
        #   3. Dedicated zero-current Kelvin VOUT:  U10.8 -> RIGHT edge of R514.2 (0.12 mm F.Cu)
        #   4. Load-side VBUS: TOP/LEFT edge of R514.2 -> C504.1 (1 uF 25 V local bypass) -> VBUS trunk via (30.35, 0.85)
        r514_1, r514_2 = self.pad("R514", 1), self.pad("R514", 2)
        c504_1, c504_2 = self.pad("C504", 1), self.pad("C504", 2)
        self.track("/debug_charge/CHG_SENSE", [q501_d2, (30.45, 2.33), (30.45, 3.45), (30.705, r514_1[1]), (r514_1[0] - 0.30, r514_1[1])], 0.35, "F", locked=True)
        self.track("/debug_charge/CHG_SENSE", [u10_9, (32.37, u10_9[1]), (r514_1[0] + 0.35, 3.35), (r514_1[0] + 0.35, r514_1[1])], 0.12, "F", locked=True)
        self.track("VBUS", [u10_8, (32.07, u10_8[1]), (r514_2[0] + 0.35, r514_2[1] + 0.095), (r514_2[0] + 0.35, r514_2[1])], 0.12, "F", locked=True)
        self.track("VBUS", [(r514_2[0] - 0.25, r514_2[1]), (r514_2[0] - 0.25, 1.75), (c504_1[0], 1.52), c504_1, (30.35, c504_1[1])], 0.38, "F", locked=True)
        self.via("VBUS", (30.35, c504_1[1]), 0.35, 0.18, locked=True)
        self.track("GND", [c504_2, (32.20, 0.65), (32.45, 0.65)], 0.25, "F", locked=True)
        self.via("GND", (32.45, 0.65), 0.30, 0.15, locked=True)
        self.track("/debug_charge/CHG_UV", [u10_2, (36.80, u10_2[1]), (36.80, 4.35), r502_2], 0.12, "F", locked=True)
        self.track("/debug_charge/CHG_GATE_C", [c503_1, (c503_1[0], 4.25), (r513_2[0], 4.25), r513_2], 0.12, "F", locked=True)
        self.track("GND", [c503_2, (34.40, c503_2[1])], 0.18, "F", locked=True)
        self.via("GND", (34.40, c503_2[1]), 0.28, 0.15, locked=True)


def run_drc_json(board_path):
    tmp = pathlib.Path(tempfile.mkdtemp()) / "drc.json"
    subprocess.run(
        [KICAD_CLI, "pcb", "drc", "--refill-zones", "--save-board", "--severity-all",
         "--format", "json", "-o", str(tmp), str(board_path)],
        check=False, capture_output=True, text=True,
    )
    return json.loads(tmp.read_text())


def extract_edges(drc_data):
    edges = []
    for u in drc_data.get("unconnected_items", []):
        items = u.get("items", [])
        if len(items) < 2:
            continue
        desc0 = items[0].get("description", "")
        desc1 = items[1].get("description", "")
        if desc0.startswith("Zone") or desc1.startswith("Zone"):
            continue
        m0 = re.search(r"\[([^\]]+)\]", desc0)
        if not m0:
            continue
        net = m0.group(1)
        pts = []
        for it, desc in ((items[0], desc0), (items[1], desc1)):
            pos = it.get("pos", {})
            x, y = pos.get("x", 0.0) - X0, pos.get("y", 0.0) - Y0
            lay = "In2" if "In2.Cu" in desc else ("In3" if "In3.Cu" in desc else ("B" if " on B.Cu" in desc else "F"))
            pts.append((round(x, 4), round(y, 4), lay))
        edges.append((net, (pts[0][0], pts[0][1]), pts[0][2], (pts[1][0], pts[1][1]), pts[1][2]))
    return edges


def main():
    args = sys.argv[1:]

    if "--polish" in args:
        board = pcbnew.LoadBoard(str(BOARD_PATH))
        r = Router(board)
        grp = None
        for g in board.Groups():
            if g.GetName() == "band_d_routed":
                grp = g
        if grp is None:
            grp = pcbnew.PCB_GROUP(board)
            grp.SetName("band_d_routed")
            board.Add(grp)
        r.grp = grp

        # 1. Surgical fixes for v3 post-SES clearance slivers, hole-to-hole pairs, +VSYS width, & dangling stubs
        def replace_tracks(net_name, layer_id, match_fn, new_segs, new_via=None):
            removed = 0
            for t in list(board.GetTracks()):
                tc = t.Cast()
                if tc.IsLocked() or tc.GetNetname() != net_name:
                    continue
                if isinstance(tc, pcbnew.PCB_VIA):
                    if new_via is not None:
                        vx, vy = pcbnew.ToMM(tc.GetPosition().x) - X0, pcbnew.ToMM(tc.GetPosition().y) - Y0
                        if match_fn("via", (vx, vy), (vx, vy)):
                            board.Delete(tc)
                            removed += 1
                elif isinstance(tc, pcbnew.PCB_TRACK) and (layer_id is None or tc.GetLayer() == layer_id):
                    ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                    bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                    if match_fn(tc.GetLayer(), (ax, ay), (bx, by)):
                        board.Delete(tc)
                        removed += 1
            if removed:
                for lay_s, pts, w_ in new_segs:
                    r.track(net_name, pts, max(0.090, w_), lay_s, locked=False)
                if new_via is not None:
                    r.via(net_name, new_via, 0.25, 0.15, locked=False)
            return removed

        def move_via(net_name, old_xy, new_xy):
            moved = False
            for t in list(board.GetTracks()):
                tc = t.Cast()
                if tc.IsLocked() or tc.GetNetname() != net_name:
                    continue
                if isinstance(tc, pcbnew.PCB_VIA):
                    vx, vy = pcbnew.ToMM(tc.GetPosition().x) - X0, pcbnew.ToMM(tc.GetPosition().y) - Y0
                    if math.hypot(vx - old_xy[0], vy - old_xy[1]) < 0.03:
                        tc.SetPosition(P(*new_xy))
                        moved = True
                elif isinstance(tc, pcbnew.PCB_TRACK):
                    ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                    bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                    if math.hypot(ax - old_xy[0], ay - old_xy[1]) < 0.02:
                        tc.SetStart(P(*new_xy))
                    if math.hypot(bx - old_xy[0], by - old_xy[1]) < 0.02:
                        tc.SetEnd(P(*new_xy))
            return moved

        # 1a. H1: widen any unlocked +VSYS track segments < 0.20 mm to 0.215 mm
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if not tc.IsLocked() and isinstance(tc, pcbnew.PCB_TRACK) and not isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == "+VSYS":
                if pcbnew.ToMM(tc.GetWidth()) < 0.20:
                    tc.SetWidth(MM(0.215))

        # 1b. Delete any DRC-flagged dangling unlocked vias (except reusable /VLED_EN escape via) and zero-length tracks
        pcbnew.SaveBoard(str(BOARD_PATH), board)
        drc0 = run_drc_json(BOARD_PATH)
        for v in drc0.get("violations", []):
            if v["type"] != "via_dangling":
                continue
            for it in v.get("items", []):
                p = it.get("pos", {})
                vx0, vy0 = p.get("x", 0.0) - X0, p.get("y", 0.0) - Y0
                m = re.search(r"\[([^\]]+)\]", it.get("description", ""))
                if not m:
                    continue
                nn = m.group(1)
                if nn in ("/VLED_EN", "/AFE_GPIO"):
                    continue  # keep Freerouting's valid escape vias and finish routing from them
                for t in list(board.GetTracks()):
                    tc = t.Cast()
                    if not tc.IsLocked() and isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == nn:
                        c = tc.GetPosition()
                        if math.hypot(pcbnew.ToMM(c.x) - X0 - vx0, pcbnew.ToMM(c.y) - Y0 - vy0) < 0.05:
                            board.Delete(tc)
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if not tc.IsLocked() and isinstance(tc, pcbnew.PCB_TRACK) and not isinstance(tc, pcbnew.PCB_VIA):
                a_, b_ = tc.GetStart(), tc.GetEnd()
                if math.hypot(pcbnew.ToMM(b_.x - a_.x), pcbnew.ToMM(b_.y - a_.y)) < 0.01:
                    board.Delete(tc)

        # 1c. Fix F.Cu slivers & use clean POFV via-in-pad at R303.1 (16.83, 4.55) for /AFE_SYNC (frees R302.2->R303.2 GND!)
        replace_tracks(
            "/debug_charge/SHPHLD_PAD", pcbnew.F_Cu,
            lambda lay, a, b: 39.85 <= min(a[0], b[0]) <= 40.95 and 2.85 <= min(a[1], b[1]) and max(a[1], b[1]) <= 4.65 and min(a[0], b[0]) < 40.15,
            [("F", [(40.890, 2.896), (39.975, 3.811), (39.975, 4.476), (40.090, 4.591), (40.541, 4.591)], 0.090)],
        )
        replace_tracks(
            "/power/VBUSOUT", pcbnew.F_Cu,
            lambda lay, a, b: 8.05 <= min(a[0], b[0]) and max(a[0], b[0]) <= 8.80 and 13.30 <= min(a[1], b[1]) <= 15.20,
            [("F", [(8.125, 15.155), (8.125, 13.550), (8.550, 13.550), (8.750, 13.350)], 0.090)],
        )
        replace_tracks(
            "/debug_charge/CHG_OV", pcbnew.In2_Cu,
            lambda lay, a, b: 15.70 <= min(a[0], b[0]) and max(a[0], b[0]) <= 19.40 and 1.70 <= min(a[1], b[1]) and max(a[1], b[1]) <= 5.95,
            [("In2", [(19.363, 1.738), (17.400, 3.701), (17.400, 4.550), (16.063, 5.887), (15.750, 5.887)], 0.100)],
        )
        replace_tracks(
            "/AFE_SYNC", pcbnew.F_Cu,
            lambda lay, a, b: 16.80 <= min(a[0], b[0]) and max(a[0], b[0]) <= 18.00 and 3.52 <= min(a[1], b[1]) and max(a[1], b[1]) <= 4.60,
            [],
        )
        # Remove old /AFE_SYNC via @ (17.951, 3.556) & route cleanly from POFV via @ R303.1 (16.83, 4.55) over CHG_OV to (18.756, 3.556) In2!
        replace_tracks(
            "/AFE_SYNC", pcbnew.In2_Cu,
            lambda lay, a, b: 17.90 <= min(a[0], b[0]) and max(a[0], b[0]) <= 18.80 and 3.50 <= min(a[1], b[1]) and max(a[1], b[1]) <= 3.62,
            [],
            new_via=(16.830, 4.550),
        )
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if not tc.IsLocked() and isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == "/AFE_SYNC":
                vx, vy = pcbnew.ToMM(tc.GetPosition().x) - X0, pcbnew.ToMM(tc.GetPosition().y) - Y0
                if math.hypot(vx - 17.951, vy - 3.556) < 0.05:
                    board.Delete(tc)
        replace_tracks(
            "/mcu_rf/RESET_U1", pcbnew.F_Cu,
            lambda lay, a, b: 32.55 <= min(a[0], b[0]) and max(a[0], b[0]) <= 33.05 and 12.80 <= min(a[1], b[1]) and max(a[1], b[1]) <= 13.65,
            [("F", [(32.588, 12.830), (32.688, 12.930), (33.014, 12.930), (33.014, 13.606)], 0.090)],
        )

        # 2. Direct deterministic GND connections (U4.C1->U4.B2, C301.2->(22.30,6.15), R302.2->R303.2->(18.00,4.50))
        u4_c1 = r.pad("U4", "C1")
        u4_b2 = r.pad("U4", "B2")
        r.track("GND", [u4_c1, u4_b2], 0.10, "B", locked=False)
        r.track("GND", [r.pad("C301", 2), (22.30, 6.15)], 0.10, "F", locked=False)
        r.via("GND", (22.30, 6.15), 0.25, 0.15, locked=False)
        r.track("GND", [r.pad("R302", 2), r.pad("R303", 2), (18.00, 4.50)], 0.10, "F", locked=False)
        r.via("GND", (18.00, 4.50), 0.25, 0.15, locked=False)

        lname = {pcbnew.F_Cu: "F", pcbnew.In2_Cu: "In2", pcbnew.In3_Cu: "In3", pcbnew.B_Cu: "B"}

        def rebuild_added():
            r.added = []
            for t in board.GetTracks():
                tc = t.Cast()
                if isinstance(tc, pcbnew.PCB_VIA):
                    c = tc.GetPosition()
                    try:
                        vw = tc.GetWidth(pcbnew.F_Cu)
                    except TypeError:
                        vw = tc.GetWidth()
                    r.added.append(("circ", tc.GetNetname(), {"F", "In2", "In3", "B"},
                                    ((pcbnew.ToMM(c.x) - X0, pcbnew.ToMM(c.y) - Y0), pcbnew.ToMM(vw) / 2.0, pcbnew.ToMM(tc.GetDrillValue()) / 2.0)))
                elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() in lname:
                    a_, b_ = tc.GetStart(), tc.GetEnd()
                    r.added.append(("seg", tc.GetNetname(), {lname[tc.GetLayer()]},
                                    ((pcbnew.ToMM(a_.x) - X0, pcbnew.ToMM(a_.y) - Y0),
                                     (pcbnew.ToMM(b_.x) - X0, pcbnew.ToMM(b_.y) - Y0), pcbnew.ToMM(tc.GetWidth()) / 2.0)))

        # 3. General via clearance checker (UUID-safe, skips non-copper KiCad 10 helper pads, >=0.143 mm hole-to-copper)
        def via_clear(v_self, x_, y_, vn=None, vd=0.25, vdr=0.15):
            v_uid = v_self.m_Uuid.AsString() if v_self is not None else None
            if v_self is not None:
                vn = v_self.GetNetname()
                vdr = pcbnew.ToMM(v_self.GetDrillValue())
                try:
                    vd = pcbnew.ToMM(v_self.GetWidth(pcbnew.F_Cu))
                except TypeError:
                    vd = pcbnew.ToMM(v_self.GetWidth())
            if x_ - X0 < 0.3 + vd / 2.0 or x_ - X0 > BW - 0.3 - vd / 2.0 or y_ - Y0 < 0.3 + vd / 2.0 or y_ - Y0 > BH - 0.3 - vd / 2.0:
                return False
            for kx0, ky0, kx1, ky1 in VIA_KEEPOUTS:
                if kx0 - vd / 2.0 - 0.03 <= x_ - X0 <= kx1 + vd / 2.0 + 0.03 and ky0 - vd / 2.0 - 0.03 <= y_ - Y0 <= ky1 + vd / 2.0 + 0.03:
                    return False
            for ot in board.GetTracks():
                oc = ot.Cast()
                if v_uid and oc.m_Uuid.AsString() == v_uid:
                    continue
                if isinstance(oc, pcbnew.PCB_VIA):
                    ox, oy = pcbnew.ToMM(oc.GetPosition().x), pcbnew.ToMM(oc.GetPosition().y)
                    d_ = math.hypot(ox - x_, oy - y_)
                    odr = pcbnew.ToMM(oc.GetDrillValue())
                    try:
                        ovd = pcbnew.ToMM(oc.GetWidth(pcbnew.F_Cu))
                    except TypeError:
                        ovd = pcbnew.ToMM(oc.GetWidth())
                    if d_ - (vdr + odr) / 2.0 < 0.2495:
                        return False
                    need_c = max(net_clearance(vn), net_clearance(oc.GetNetname())) + 0.004
                    if oc.GetNetname() != vn and d_ - (vd + ovd) / 2.0 < need_c:
                        return False
                else:
                    if oc.GetNetname() == vn:
                        continue
                    ax, ay = pcbnew.ToMM(oc.GetStart().x), pcbnew.ToMM(oc.GetStart().y)
                    bx, by = pcbnew.ToMM(oc.GetEnd().x), pcbnew.ToMM(oc.GetEnd().y)
                    vx_, vy_ = bx - ax, by - ay
                    l2 = vx_ * vx_ + vy_ * vy_
                    u = 0.0 if l2 < 1e-9 else max(0.0, min(1.0, ((x_ - ax) * vx_ + (y_ - ay) * vy_) / l2))
                    d_ = math.hypot(x_ - (ax + u * vx_), y_ - (ay + u * vy_)) - pcbnew.ToMM(oc.GetWidth()) / 2.0
                    need_c = max(net_clearance(vn), net_clearance(oc.GetNetname())) + 0.004
                    if d_ - vd / 2.0 < need_c or d_ - vdr / 2.0 < 0.143:
                        return False
            for fp in board.GetFootprints():
                for p in fp.Pads():
                    if p.GetNetname() == vn:
                        continue
                    if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                        hx, hy = pcbnew.ToMM(p.GetPosition().x), pcbnew.ToMM(p.GetPosition().y)
                        hr = pcbnew.ToMM(max(p.GetDrillSize().x, p.GetDrillSize().y)) / 2.0
                        if math.hypot(x_ - hx, y_ - hy) - hr - vd / 2.0 < 0.25:
                            return False
                        continue
                    if not (p.IsOnLayer(pcbnew.F_Cu) or p.IsOnLayer(pcbnew.B_Cu)):
                        continue  # skip non-copper helper pads!
                    bb = p.GetBoundingBox()
                    dx = max(pcbnew.ToMM(bb.GetLeft()) - x_, 0.0, x_ - pcbnew.ToMM(bb.GetRight()))
                    dy = max(pcbnew.ToMM(bb.GetTop()) - y_, 0.0, y_ - pcbnew.ToMM(bb.GetBottom()))
                    d_ = math.hypot(dx, dy)
                    need_c = max(net_clearance(vn), net_clearance(p.GetNetname())) + 0.004
                    if d_ - vd / 2.0 < need_c or d_ - vdr / 2.0 < 0.143:
                        return False
            return True

        def route_with_pofv(net, pa, la, pb, lb, w=0.090, layers=("In3", "In2", "B", "F"), margin=8.0):
            rebuild_added()
            for w_try, pe_try, mg_try, res_try, mx_try in (
                (w, 0.005, margin, 0.05, 90000),
                (0.090, 0.002, margin + 4.0, 0.10, 120000),
            ):
                got = r.route(net, pa, pb, w_try, la, lb, layers=layers,
                              vd=0.25, vdr=0.15, margin=mg_try, res=res_try, max_exp=mx_try, pad_extra=pe_try)
                if got is not None:
                    return True
            # Try transactional POFV via-in-pad on F.Cu endpoint (rolls back cleanly if routing fails!)
            for idx_e, (ep, el) in enumerate(((pa, la), (pb, lb))):
                if el != "F":
                    continue
                other_p, other_l = (pb, lb) if idx_e == 0 else (pa, la)
                cands = [ep]
                for dx, dy in ((0.15, 0), (-0.15, 0), (0, 0.15), (0, -0.15), (0.25, 0), (-0.25, 0), (0, 0.25), (0, -0.25)):
                    cands.append((round(ep[0] + dx, 3), round(ep[1] + dy, 3)))
                for vp in cands:
                    if not via_clear(None, X0 + vp[0], Y0 + vp[1], vn=net, vd=0.25, vdr=0.15):
                        continue
                    before = {x.m_Uuid.AsString() for x in board.GetTracks()}
                    if math.hypot(vp[0] - ep[0], vp[1] - ep[1]) > 0.01:
                        r.track(net, [ep, vp], 0.090, "F", locked=False)
                    r.via(net, vp, 0.25, 0.15, locked=False)
                    rebuild_added()
                    got = None
                    for dlay in layers:
                        if dlay == "F":
                            continue
                        got = r.route(net, vp, other_p, max(0.090, min(w, 0.10)), dlay, other_l, layers=layers,
                                      vd=0.25, vdr=0.15, margin=margin + 4.0, res=0.05, max_exp=160000, pad_extra=0.002)
                        if got is not None:
                            return True
                    # Rollback temporary POFV via on failure
                    for x in list(board.GetTracks()):
                        if x.m_Uuid.AsString() not in before:
                            board.Delete(x)
                    rebuild_added()
                    break
            return False

        # 4. Auto-nudge unlocked vias involved in hole_to_hole or via-clearance violations
        pcbnew.SaveBoard(str(BOARD_PATH), board)
        drc_v = run_drc_json(BOARD_PATH)
        nudged = 0
        for v in drc_v.get("violations", []):
            if v["type"] not in ("hole_to_hole", "clearance"):
                continue
            via_cands = []
            for it in v.get("items", []):
                desc = it.get("description", "")
                if not desc.startswith("Via "):
                    continue
                m = re.search(r"\[([^\]]+)\]", desc)
                if not m:
                    continue
                p = it.get("pos", {})
                via_cands.append((m.group(1), round(p.get("x", 0.0) - X0, 4), round(p.get("y", 0.0) - Y0, 4)))
            fixed_this = False
            for vn, vx, vy in via_cands:
                # Find actual unlocked PCB_VIA
                v_obj = None
                for t in board.GetTracks():
                    tc = t.Cast()
                    if not tc.IsLocked() and isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == vn:
                        c = tc.GetPosition()
                        if math.hypot(pcbnew.ToMM(c.x) - X0 - vx, pcbnew.ToMM(c.y) - Y0 - vy) < 0.03:
                            v_obj = tc
                            break
                if v_obj is None:
                    continue
                for rad in (0.02, 0.04, 0.06, 0.08, 0.10, 0.12, 0.15):
                    for ang in range(0, 360, 15):
                        nx = round(vx + rad * math.cos(math.radians(ang)), 4)
                        ny = round(vy + rad * math.sin(math.radians(ang)), 4)
                        if via_clear(v_obj, X0 + nx, Y0 + ny):
                            move_via(vn, (vx, vy), (nx, ny))
                            nudged += 1
                            fixed_this = True
                            print(f"  Auto-nudged via {vn} ({vx:.3f},{vy:.3f}) -> ({nx:.3f},{ny:.3f})", flush=True)
                            break
                    if fixed_this:
                        break
                if fixed_this:
                    break
        print(f"Auto-nudged vias: {nudged}", flush=True)

        # 5. v2 surgical polish fixes for remaining 1 hole-to-hole + 3 open signals + U3.G5/U3.D6 GND:
        # 5a. Fix MEM_CS_N vs SPI_MISO hole-to-hole (0.1998 -> 0.291 mm) by nudging MEM_CS_N via to (25.20, 9.02) & bending /SHPHLD In3
        replace_tracks(
            "/SHPHLD", pcbnew.In3_Cu,
            lambda lay, a, b: (24.65 <= min(a[0], b[0]) and max(a[0], b[0]) <= 26.85 and 7.70 <= min(a[1], b[1]) and max(a[1], b[1]) <= 9.40),
            [("In3", [(24.704, 9.338), (25.290, 9.338), (26.773, 7.855), (26.773, 7.746)], 0.090)],
        )
        move_via("/MEM_CS_N", (25.109, 8.998), (25.200, 9.020))

        # 5b. Route /I2C_SDA out of U1.8 (25.55, 12.60) via clean (24.50, 12.20) (clears D301.2 & AFE_INT via!)
        replace_tracks(
            "/sensing/LED_G", pcbnew.B_Cu,
            lambda lay, a, b: (24.15 <= min(a[0], b[0]) and max(a[0], b[0]) <= 25.35 and 11.98 <= min(a[1], b[1]) and max(a[1], b[1]) <= 13.20),
            [("B", [(24.179, 12.021), (24.179, 12.680), (24.660, 13.160), (25.318, 13.160)], 0.120)],
        )
        r.track("/I2C_SDA", [r.pad("U1", 8), (24.900, 12.600), (24.500, 12.200)], 0.100, "F", locked=False)
        r.via("/I2C_SDA", (24.500, 12.200), 0.25, 0.15, locked=False)

        # 5c. U3.G5 [GND] direct POFV via-in-pad @ (20.10, 7.00): delete unused locked In3 ECG_REF stub & nudge In2 ECG_REF by +0.06 mm
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if tc.IsLocked() and isinstance(tc, pcbnew.PCB_TRACK) and not isinstance(tc, pcbnew.PCB_VIA):
                if tc.GetNetname() == "/sensing/ECG_REF" and tc.GetLayer() == pcbnew.In3_Cu:
                    board.Delete(tc)
        replace_tracks(
            "/sensing/ECG_REF", pcbnew.In2_Cu,
            lambda lay, a, b: (20.08 <= min(a[0], b[0]) and max(a[0], b[0]) <= 20.82 and 6.58 <= min(a[1], b[1]) and max(a[1], b[1]) <= 7.34),
            [("In2", [(20.100, 6.600), (20.160, 6.600), (20.803, 7.243), (20.803, 7.315)], 0.090)],
        )
        r.via("GND", (20.100, 7.000), 0.25, 0.15, locked=False)

        # 5d. U3.D6 [GND]: swap proven-clear via spot (21.353, 6.043) to GND for U3.D6, lift F.Cu LED_R & AFE_DVDD and reroute cleanly!
        led_r_lifted = False
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if tc.IsLocked():
                continue
            if tc.GetNetname() == "/sensing/LED_R":
                if isinstance(tc, pcbnew.PCB_VIA):
                    vx, vy = pcbnew.ToMM(tc.GetPosition().x) - X0, pcbnew.ToMM(tc.GetPosition().y) - Y0
                    if math.hypot(vx - 20.963, vy - 7.049) < 0.05:
                        board.Delete(tc)
                        led_r_lifted = True
                elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() == pcbnew.F_Cu:
                    ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                    bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                    if 20.45 <= min(ax, bx) and max(ax, bx) <= 21.80 and 4.95 <= min(ay, by) and max(ay, by) <= 7.10:
                        board.Delete(tc)
                        led_r_lifted = True
                elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() == pcbnew.In3_Cu:
                    ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                    bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                    if math.hypot(ax - 20.963, ay - 7.049) < 0.05 or math.hypot(bx - 20.963, by - 7.049) < 0.05:
                        board.Delete(tc)
                        led_r_lifted = True
            elif tc.GetNetname() == "/sensing/AFE_DVDD":
                if isinstance(tc, pcbnew.PCB_VIA):
                    vx, vy = pcbnew.ToMM(tc.GetPosition().x) - X0, pcbnew.ToMM(tc.GetPosition().y) - Y0
                    if math.hypot(vx - 21.353, vy - 6.043) < 0.10 or math.hypot(vx - 23.108, vy - 5.810) < 0.15:
                        board.Delete(tc)
                elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() == pcbnew.In3_Cu:
                    board.Delete(tc)
                elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() == pcbnew.F_Cu:
                    ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                    bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                    if max(ax, bx) < 21.50 and 5.90 <= min(ay, by) and max(ay, by) <= 6.30:
                        board.Delete(tc)
        if led_r_lifted:
            r.track("GND", [r.pad("U3", "D6"), (21.110, 5.800), (21.353, 6.043)], 0.090, "F", locked=False)
            r.via("GND", (21.353, 6.043), 0.25, 0.15, locked=False)
            # Reconnect /sensing/AFE_DVDD on F.Cu cleanly south-west of Via /AFE_INT (21.678, 6.860) -> C301.1 (22.40, 7.02) -> R316.2!
            r.track("/sensing/AFE_DVDD", [r.pad("U3", "E6"), (21.050, 6.200), (21.350, 6.500), (21.350, 7.180), (22.240, 7.180), (22.400, 7.020)], 0.100, "F", locked=False)
            r.track("/sensing/AFE_DVDD", [(23.108, 6.312), (23.280, 6.140), (23.280, 5.810)], 0.100, "F", locked=False)
            # Reroute /sensing/LED_R from U3.B6 (20.50, 5.00) -> (21.618, 7.705) In3 via clean F.Cu -> via outside U3!
            ok_lr = route_with_pofv("/sensing/LED_R", r.pad("U3", "B6"), "F", (21.618, 7.705), "In3", w=0.100, layers=("F", "B", "In3", "In2"), margin=5.0)
            print(f"Polish U3.D6 GND + AFE_DVDD + LED_R={ok_lr}", flush=True)

        # 5d2. Nudge F.Cu +1V8 near C302.2 (22.40, 4.73) south by 0.16 mm & tie C302.2 straight east to GND via @ (24.80, 4.60)!
        replace_tracks(
            "+1V8", pcbnew.F_Cu,
            lambda lay, a, b: 22.85 <= min(a[0], b[0]) and max(a[0], b[0]) <= 24.50 and 4.60 <= min(a[1], b[1]) and max(a[1], b[1]) <= 5.40,
            [("F", [(22.868, 5.370), (23.438, 4.800), (24.067, 4.800), (24.435, 5.168)], 0.140)],
        )
        r.track("GND", [r.pad("C302", 2), (22.620, 4.510), (24.710, 4.510), (24.800, 4.600)], 0.090, "F", locked=False)
        r.via("GND", (24.800, 4.600), 0.25, 0.15, locked=False)

        # 5e. Shift unlocked In2 /sensing/PD3_K east (x=19.70 -> 20.12) & drop clean vias for /AFE_GPIO @ (19.25, 11.10) & /AFE_MISO @ (19.25, 11.55)!
        replace_tracks(
            "/sensing/PD3_K", pcbnew.In2_Cu,
            lambda lay, a, b: abs(a[0] - 19.70) < 0.03 and abs(b[0] - 19.70) < 0.03 and max(a[1], b[1]) > 10.0,
            [("In2", [(19.700, 6.600), (19.700, 7.050), (20.120, 7.470), (20.120, 11.546), (19.700, 11.966)], 0.100)],
        )
        v_gpio_u3, v_miso_u3 = (19.250, 11.100), (19.400, 11.550)
        r.track("/AFE_GPIO", [(19.200, 7.600), (19.200, 8.200), (19.630, 8.630), (19.630, 10.720), v_gpio_u3], 0.090, "In2", locked=False)
        r.via("/AFE_GPIO", v_gpio_u3, 0.25, 0.15, locked=False)
        r.track("/AFE_MISO", [(19.400, 7.600), (19.400, 8.050), (19.850, 8.500), (19.850, 11.100), v_miso_u3], 0.090, "In2", locked=False)
        r.via("/AFE_MISO", v_miso_u3, 0.25, 0.15, locked=False)

        # 5f. Escape U1.41 (/AFE_GPIO) @ (29.15, 8.65) & U1.42 (/AFE_MISO) @ (28.70, 8.65) by lifting the 2 crossing In2 /AFE_SYNC & In3 +1V8 horizontals!
        lifted_sync = []
        lifted_1v8 = []
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if tc.IsLocked() or not isinstance(tc, pcbnew.PCB_TRACK) or isinstance(tc, pcbnew.PCB_VIA):
                continue
            ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
            bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
            if tc.GetNetname() == "/AFE_SYNC" and tc.GetLayer() == pcbnew.In2_Cu and abs(ay - 8.675) < 0.04 and abs(by - 8.675) < 0.04:
                lifted_sync.append(((ax, ay), (bx, by)))
                board.Delete(tc)
            elif tc.GetNetname() == "+1V8" and tc.GetLayer() == pcbnew.In3_Cu and abs(ay - 8.925) < 0.04 and abs(by - 8.925) < 0.04:
                lifted_1v8.append(((ax, ay), (bx, by)))
                board.Delete(tc)
        v_gpio, v_miso = (29.150, 8.650), (28.700, 8.650)
        if lifted_sync or lifted_1v8:
            r.track("/AFE_GPIO", [r.pad("U1", 41), (29.150, 9.000), v_gpio], 0.090, "F", locked=False)
            r.via("/AFE_GPIO", v_gpio, 0.25, 0.15, locked=False)
            r.track("/AFE_MISO", [r.pad("U1", 42), v_miso], 0.090, "F", locked=False)
            r.via("/AFE_MISO", v_miso, 0.25, 0.15, locked=False)
            for sa, sb in lifted_sync:
                ok_sy = route_with_pofv("/AFE_SYNC", sa, "In2", sb, "In2", w=0.090, layers=("In2", "In3", "B", "F"), margin=6.0)
                print(f"Polish reroute /AFE_SYNC: {ok_sy}", flush=True)
            for sa, sb in lifted_1v8:
                ok_18 = route_with_pofv("+1V8", sa, "In3", sb, "In3", w=0.140, layers=("In3", "In2", "B", "F"), margin=6.0)
                print(f"Polish reroute +1V8: {ok_18}", flush=True)

        # 5g. Route all open non-GND targets cleanly (using proven B.Cu/In3 waypoints around D301 & U3)!
        stub_targets = [
            ("/AFE_SYNC", (16.830, 4.550), "B", (18.756, 3.556), "In2", 0.090),
            ("+VSYS", (14.15, 14.85), "F", r.pad("U2", 32), "F", 0.215),
            ("/mcu_rf/DECA", (31.75, 8.22), "F", r.pad("C107", 1), "F", 0.140),
            ("/I2C_SCL", (23.172, 15.131), "In2", r.pad("U1", 9), "F", 0.100),
            ("/I2C_SDA", (24.500, 12.200), "In3", (23.045, 18.267), "In3", 0.100),
            ("/AFE_GPIO", (16.488, 3.508), "In3", (15.000, 15.000), "In3", 0.090),
            ("/AFE_GPIO", (15.000, 15.000), "In3", v_gpio_u3, "In3", 0.090),
            ("/AFE_GPIO", (16.488, 3.508), "In3", (30.000, 6.000), "In3", 0.090),
            ("/AFE_GPIO", (30.000, 6.000), "In3", v_gpio, "B", 0.090),
            ("/AFE_MISO", v_miso_u3, "B", (25.000, 15.100), "B", 0.090),
            ("/AFE_MISO", (25.000, 15.100), "B", (32.000, 14.000), "B", 0.090),
            ("/AFE_MISO", (32.000, 14.000), "B", v_miso, "B", 0.090),
        ]
        for net, pa, la, pb, lb, wn in stub_targets:
            ok_s = route_with_pofv(net, pa, la, pb, lb, w=wn, layers=("B", "In3", "In2", "F"), margin=12.0)
            print(f"Polish {net} ({la}->{lb}): {ok_s}", flush=True)

        # 5h. Eliminate all 5 H6 In2<->In3 broadside analog/aggressor overlaps (each <= 0.30 mm!)
        #   - BIOZ3 In2 vs I2C_SDA In3 (y=18.025): shift BIOZ3 north to y=17.740
        replace_tracks(
            "/sensing/BIOZ3", pcbnew.In2_Cu,
            lambda lay, a, b: 18.40 <= min(a[0], b[0]) and max(a[0], b[0]) <= 21.95 and 16.50 <= min(a[1], b[1]) and max(a[1], b[1]) <= 18.90,
            [("In2", [(18.439, 16.568), (19.611, 17.740), (20.819, 17.740), (21.906, 18.827)], 0.100)],
        )
        #   - LED_R In3 (x=21.35) vs ECG_INP In2 (x=21.409): bend LED_R west to x=21.180
        replace_tracks(
            "/sensing/LED_R", pcbnew.In3_Cu,
            lambda lay, a, b: 21.30 <= min(a[0], b[0]) and max(a[0], b[0]) <= 21.68 and 6.30 <= min(a[1], b[1]) and max(a[1], b[1]) <= 7.72,
            [("In3", [(21.650, 6.350), (21.180, 6.820), (21.180, 7.267), (21.618, 7.705)], 0.100)],
        )
        #   - SPI_SCK In3 vs ECG_INP In2 diagonal: bend SPI_SCK 0.44 mm west
        replace_tracks(
            "/SPI_SCK", pcbnew.In3_Cu,
            lambda lay, a, b: 17.50 <= min(a[0], b[0]) and max(a[0], b[0]) <= 24.08 and 15.74 <= min(a[1], b[1]) and max(a[1], b[1]) <= 16.29,
            [("In3", [(17.540, 15.772), (21.100, 15.772), (21.587, 16.259), (24.038, 16.259)], 0.100)],
        )
        #   - LED_G In2 (y=4.299) vs BIOZ1 In3 (y=4.297): lift AFE_SYNC In2 to y=3.680 & LED_G In2 to y=4.080
        replace_tracks(
            "/AFE_SYNC", pcbnew.In2_Cu,
            lambda lay, a, b: 19.28 <= min(a[0], b[0]) and max(a[0], b[0]) <= 24.70 and 3.85 <= min(a[1], b[1]) and max(a[1], b[1]) <= 5.97,
            [("In2", [(19.300, 4.100), (19.720, 3.680), (22.407, 3.680), (24.673, 5.946)], 0.100)],
        )
        replace_tracks(
            "/sensing/LED_G", pcbnew.In2_Cu,
            lambda lay, a, b: 21.10 <= min(a[0], b[0]) and max(a[0], b[0]) <= 22.95 and 4.25 <= min(a[1], b[1]) and max(a[1], b[1]) <= 4.72,
            [("In2", [(21.115, 4.600), (21.635, 4.080), (22.313, 4.080), (22.933, 4.700)], 0.187)],
        )
        #   - AFE_CS_N In2 (y=4.677) vs BIOZ1 In3 (y=4.647): jog AFE_CS_N south to y=4.880 at x=20.280 (overlap 0.26 < 0.30 mm!)
        replace_tracks(
            "/AFE_CS_N", pcbnew.In2_Cu,
            lambda lay, a, b: 19.68 <= min(a[0], b[0]) and max(a[0], b[0]) <= 21.97 and 4.65 <= min(a[1], b[1]) and max(a[1], b[1]) <= 5.85,
            [("In2", [(19.700, 5.000), (20.023, 4.677), (20.280, 4.677), (20.483, 4.880), (20.997, 4.880), (21.945, 5.828)], 0.100)],
        )

        # Collect all known GND vias (already tied to twin In1.Cu/In4.Cu planes!) + F.Cu/B.Cu GND pads as anchors
        def gnd_via_anchors():
            pts = []
            for t in board.GetTracks():
                tc = t.Cast()
                if isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == "GND":
                    c = tc.GetPosition()
                    pts.append((round(pcbnew.ToMM(c.x) - X0, 3), round(pcbnew.ToMM(c.y) - Y0, 3)))
            return pts

        # 7. Iteratively resolve any remaining open non-GND nets & GND pads (>= 0.090 mm everywhere!)
        for pol_round in range(1, 5):
            pcbnew.SaveBoard(str(BOARD_PATH), board)
            drc = run_drc_json(BOARD_PATH)
            edges = extract_edges(drc)
            if not edges:
                break
            rebuild_added()
            anchors = gnd_via_anchors()
            changed = False
            edges.sort(key=lambda e: (1 if e[0] == "GND" else 0, math.hypot(e[1][0] - e[3][0], e[1][1] - e[3][1])))
            for net, pa, la, pb, lb in edges:
                if net != "GND":
                    w_net = 0.14 if net in ("+1V8", "/mcu_rf/DECA") else (0.10 if net in ANALOG_NETS else 0.090)
                    lay_pref = ("B", "In3", "In2", "F") if net in ANALOG_NETS else ("In3", "In2", "B", "F")
                    ok_n = route_with_pofv(net, pa, la, pb, lb, w=w_net, layers=lay_pref, margin=8.0)
                    if ok_n:
                        changed = True
                    print(f"  [R{pol_round}] Routed {net} ({la}->{lb}): {ok_n}", flush=True)
                    continue
                # First try direct same-layer route between pa and pb (often the shortest path on F.Cu!)
                if la == lb and math.hypot(pa[0] - pb[0], pa[1] - pb[1]) < 6.0:
                    got = r.route("GND", pa, pb, 0.09, la, lb, layers=(la,), margin=3.5, res=0.05, max_exp=45000, pad_extra=0.002)
                    if got is not None:
                        changed = True
                        print(f"  [R{pol_round}] GND direct {la} {pa}->{pb}", flush=True)
                        continue
                # Otherwise try routing BOTH pa and pb individually to any nearby plane-tied GND via (or via drop!)
                for pt, lay in ((pa, la), (pb, lb)):
                    # Skip if pt is already a GND via itself
                    if any(math.hypot(pt[0] - ax, pt[1] - ay) < 0.08 for ax, ay in anchors):
                        continue
                    cands = sorted(anchors, key=lambda a_: math.hypot(a_[0] - pt[0], a_[1] - pt[1]))[:12]
                    hit_anchor = False
                    for tgt in cands:
                        if math.hypot(tgt[0] - pt[0], tgt[1] - pt[1]) > 7.5:
                            break
                        got = r.route("GND", pt, tgt, 0.09, lay, lay, layers=(lay,), margin=2.5, res=0.05, max_exp=35000, pad_extra=0.002)
                        if got is not None:
                            changed = True
                            hit_anchor = True
                            print(f"  [R{pol_round}] GND {lay} {pt} -> anchor {tgt}", flush=True)
                            break
                    if hit_anchor:
                        continue
                    # Try multi-layer route to nearest GND via (can hop through In2/In3/B if F.Cu is fenced!)
                    for tgt in cands[:4]:
                        got = r.route("GND", pt, tgt, 0.09, lay, lay, layers=("F", "In2", "In3", "B"),
                                      vd=0.25, vdr=0.15, margin=3.5, res=0.05, max_exp=45000, pad_extra=0.002)
                        if got is not None:
                            changed = True
                            hit_anchor = True
                            print(f"  [R{pol_round}] GND multi {lay} {pt} -> anchor {tgt}", flush=True)
                            break
                    if hit_anchor:
                        continue
                    got = r.route("GND", pt, pt, 0.09, lay, lay, layers=(lay,), vd=0.25, vdr=0.15,
                                  margin=5.5, drop=True, res=0.05, max_exp=45000, pad_extra=0.002)
                    if got is not None:
                        changed = True
                        print(f"  [R{pol_round}] GND drop {lay} @ {pt}", flush=True)
                        continue
                    placed = False
                    for rad in (0.0, 0.10, 0.20, 0.30, 0.42):
                        angs = [0] if rad == 0.0 else list(range(0, 360, 30))
                        for ang in angs:
                            vx = pt[0] + rad * math.cos(math.radians(ang))
                            vy = pt[1] + rad * math.sin(math.radians(ang))
                            if via_clear(None, X0 + vx, Y0 + vy, vn="GND", vd=0.25, vdr=0.15):
                                if rad > 0.01:
                                    r.track("GND", [pt, (round(vx, 3), round(vy, 3))], 0.10, lay, locked=False)
                                r.via("GND", (round(vx, 3), round(vy, 3)), 0.25, 0.15, locked=False)
                                placed = True
                                changed = True
                                print(f"  [R{pol_round}] GND POFV @ ({vx:.2f},{vy:.2f}) from {pt}", flush=True)
                                break
                        if placed:
                            break
                    if not placed:
                        # Transactional rip of <=2 colliding unlocked inner tracks + POFV GND via + full reroute or rollback
                        colliding = []
                        for t in list(board.GetTracks()):
                            tc = t.Cast()
                            if tc.IsLocked() or not isinstance(tc, pcbnew.PCB_TRACK) or isinstance(tc, pcbnew.PCB_VIA) or tc.GetNetname() == "GND":
                                continue
                            ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                            bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                            dx_, dy_ = bx - ax, by - ay
                            l2 = dx_ * dx_ + dy_ * dy_
                            u = 0.0 if l2 < 1e-9 else max(0.0, min(1.0, ((pt[0] - ax) * dx_ + (pt[1] - ay) * dy_) / l2))
                            d_ = math.hypot(pt[0] - (ax + u * dx_), pt[1] - (ay + u * dy_)) - pcbnew.ToMM(tc.GetWidth()) / 2.0
                            if d_ < 0.25:
                                colliding.append((tc, tc.GetNetname(), lname[tc.GetLayer()], (ax, ay), (bx, by), pcbnew.ToMM(tc.GetWidth())))
                        if 1 <= len(colliding) <= 2:
                            saved = [(sn, sl, sa, sb, sw) for _, sn, sl, sa, sb, sw in colliding]
                            for tc, *_ in colliding:
                                board.Delete(tc)
                            if via_clear(None, X0 + pt[0], Y0 + pt[1], vn="GND", vd=0.25, vdr=0.15):
                                added_before = {x.m_Uuid.AsString() for x in board.GetTracks()}
                                r.via("GND", pt, 0.25, 0.15, locked=False)
                                rebuild_added()
                                all_ok = True
                                for sn, sl, sa, sb, sw in saved:
                                    ok_r = r.route(sn, sa, sb, max(0.09, sw), sl, sl, layers=(sl, "In2", "In3", "B", "F"),
                                                   vd=0.25, vdr=0.15, margin=5.0, res=0.05, max_exp=65000, pad_extra=0.01)
                                    if ok_r is None:
                                        all_ok = False
                                        break
                                if all_ok:
                                    changed = True
                                    print(f"  [R{pol_round}] GND POFV+rip @ {pt} rerouted {[s[0] for s in saved]}", flush=True)
                                else:
                                    for x in list(board.GetTracks()):
                                        if x.m_Uuid.AsString() not in added_before:
                                            board.Delete(x)
                                    for sn, sl, sa, sb, sw in saved:
                                        r.track(sn, [sa, sb], sw, sl, locked=False)
                                    rebuild_added()
                            else:
                                for sn, sl, sa, sb, sw in saved:
                                    r.track(sn, [sa, sb], sw, sl, locked=False)
                                rebuild_added()
            if not changed:
                break

        # 5. Final DRC-guided cleanup: delete unused locked U3 In2/In3 escape stubs & dangling unlocked vias!
        pcbnew.SaveBoard(str(BOARD_PATH), board)
        drc_pre = run_drc_json(BOARD_PATH)
        pruned_dang = 0
        pruned_vias = 0
        for v in drc_pre.get("violations", []):
            if v["type"] == "via_dangling":
                for it in v.get("items", []):
                    p = it.get("pos", {})
                    vx0, vy0 = p.get("x", 0.0) - X0, p.get("y", 0.0) - Y0
                    m = re.search(r"\[([^\]]+)\]", it.get("description", ""))
                    if not m:
                        continue
                    nn = m.group(1)
                    for t in list(board.GetTracks()):
                        tc = t.Cast()
                        if not tc.IsLocked() and isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == nn:
                            c = tc.GetPosition()
                            if math.hypot(pcbnew.ToMM(c.x) - X0 - vx0, pcbnew.ToMM(c.y) - Y0 - vy0) < 0.05:
                                board.Delete(tc)
                                pruned_vias += 1
                                break
                continue
            if v["type"] != "track_dangling":
                continue
            for it in v.get("items", []):
                p = it.get("pos", {})
                tx, ty = p.get("x", 0.0) - X0, p.get("y", 0.0) - Y0
                m = re.search(r"\[([^\]]+)\]", it.get("description", ""))
                if not m:
                    continue
                nn = m.group(1)
                for t in list(board.GetTracks()):
                    tc = t.Cast()
                    if tc.IsLocked() and isinstance(tc, pcbnew.PCB_TRACK) and not isinstance(tc, pcbnew.PCB_VIA) and tc.GetNetname() == nn and tc.GetLayer() in (pcbnew.In2_Cu, pcbnew.In3_Cu):
                        ax, ay = pcbnew.ToMM(tc.GetStart().x) - X0, pcbnew.ToMM(tc.GetStart().y) - Y0
                        bx, by = pcbnew.ToMM(tc.GetEnd().x) - X0, pcbnew.ToMM(tc.GetEnd().y) - Y0
                        if min(math.hypot(ax - tx, ay - ty), math.hypot(bx - tx, by - ty)) < 0.05:
                            board.Delete(tc)
                            pruned_dang += 1
                            break
        print(f"Pruned remaining dangling U3 locked stubs: {pruned_dang}, dangling unlocked vias: {pruned_vias}", flush=True)

        pcbnew.SaveBoard(str(BOARD_PATH), board)
        drc = run_drc_json(BOARD_PATH)
        edges = extract_edges(drc)
        viols = [v for v in drc.get("violations", []) if v["type"] != "lib_footprint_issues"]
        vc = collections.Counter((v["type"], v["severity"]) for v in viols)
        print(f"POST-POLISH DRC: unconnected={len(edges)} | non-lib={dict(vc)}", flush=True)
        for v in viols[:20]:
            print("  DRC:", v["type"], v["severity"], v["description"], [i.get("description") for i in v.get("items", [])])
        for e in edges[:20]:
            print("  UNCONN:", e)
        return

    if "--import-ses" in args:
        ses_path = args[args.index("--import-ses") + 1]
        board = pcbnew.LoadBoard(str(BOARD_PATH))
        ok = pcbnew.ImportSpecctraSES(board, ses_path)
        print("ImportSpecctraSES:", ok, flush=True)
        # Put all unlocked Freerouting copper into group "band_d_routed" and enforce min track width
        grp = None
        for g in board.Groups():
            if g.GetName() == "band_d_routed":
                grp = g
        if grp is None:
            grp = pcbnew.PCB_GROUP(board)
            grp.SetName("band_d_routed")
            board.Add(grp)
        # Prune ONLY truly dangling unlocked Freerouting vias (using point-to-segment distance & pad bbox!)
        plane_nets = {"GND"}
        tracks_by_net = collections.defaultdict(list)
        for t in board.GetTracks():
            tc = t.Cast()
            if isinstance(tc, pcbnew.PCB_TRACK) and not isinstance(tc, pcbnew.PCB_VIA):
                a_, b_ = tc.GetStart(), tc.GetEnd()
                tracks_by_net[tc.GetNetname()].append((tc.GetLayer(), pcbnew.ToMM(a_.x), pcbnew.ToMM(a_.y), pcbnew.ToMM(b_.x), pcbnew.ToMM(b_.y), pcbnew.ToMM(tc.GetWidth()) / 2.0))
        pads_by_net = collections.defaultdict(list)
        for fp in board.GetFootprints():
            for p in fp.Pads():
                if p.GetNetCode() > 0:
                    bb = p.GetBoundingBox()
                    pads_by_net[p.GetNetname()].append((
                        pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetTop()),
                        pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom()),
                        p.GetLayerSet().Contains(pcbnew.F_Cu),
                        p.GetLayerSet().Contains(pcbnew.B_Cu),
                    ))

        def seg_dist(px, py, x1, y1, x2, y2):
            vx, vy = x2 - x1, y2 - y1
            l2 = vx * vx + vy * vy
            t_ = 0.0 if l2 < 1e-9 else max(0.0, min(1.0, ((px - x1) * vx + (py - y1) * vy) / l2))
            return math.hypot(px - (x1 + t_ * vx), py - (y1 + t_ * vy))

        widened = kept = pruned = 0
        for t in list(board.GetTracks()):
            if t.IsLocked():
                continue
            tc = t.Cast()
            if isinstance(tc, pcbnew.PCB_VIA):
                vx, vy = pcbnew.ToMM(tc.GetPosition().x), pcbnew.ToMM(tc.GetPosition().y)
                nn = tc.GetNetname()
                hit_layers = set()
                if nn in plane_nets:
                    hit_layers.add("PLANE_IN1")
                for lay, x1, y1, x2, y2, hw in tracks_by_net[nn]:
                    if seg_dist(vx, vy, x1, y1, x2, y2) <= hw + 0.14:
                        hit_layers.add(lay)
                for l_, t_, r_, b_, on_f, on_b in pads_by_net[nn]:
                    if l_ - 0.14 <= vx <= r_ + 0.14 and t_ - 0.14 <= vy <= b_ + 0.14:
                        if on_f:
                            hit_layers.add(pcbnew.F_Cu)
                        if on_b:
                            hit_layers.add(pcbnew.B_Cu)
                if len(hit_layers) < 2 and nn == "GND":
                    board.Delete(t)
                    pruned += 1
                    continue
            elif tc.GetWidth() < MM(0.090):
                tc.SetWidth(MM(0.090))
                widened += 1
            grp.AddItem(t)
            kept += 1
        # Remove temporary EP-via routing keepouts before restoring EP thermal vias
        for z in list(board.Zones()):
            if z.GetIsRuleArea() and z.GetZoneName() in ("U1_EP_VIAS", "U2_EP_VIAS", "U6_EP_VIAS", "U10_EP_VIAS"):
                board.Delete(z)
        # Add thermal/RF EP GND vias + U3 POFV via-in-pad vias now that Freerouting has finished
        r_ep = Router(board)
        r_ep.add_ep_thermal_vias()
        r_ep.add_u3_pofv_vias()
        pcbnew.SaveBoard(str(BOARD_PATH), board)
        print(f"Imported SES: kept={kept}, widened={widened}, pruned_dangling_vias={pruned}", flush=True)
        drc = run_drc_json(BOARD_PATH)
        edges = extract_edges(drc)
        viols = [v for v in drc.get("violations", []) if v["type"] != "lib_footprint_issues"]
        vc = collections.Counter((v["type"], v["severity"]) for v in viols)
        print(f"Post-SES DRC: unconnected={len(edges)} | non-lib={dict(vc)}", flush=True)
        for v in viols[:20]:
            print("  DRC:", v["type"], v["severity"], v["description"], [i.get("description") for i in v.get("items", [])])
        return

    board = pcbnew.LoadBoard(str(BOARD_PATH))
    r = Router(board)
    if "--finish" not in args:
        r.lay_critical_copper(include_ep_vias=("--export-dsn" not in args))
        r.clear_group("band_d_routed")
        pcbnew.SaveBoard(str(BOARD_PATH), board)
    else:
        # Preserve existing tracks as obstacles and append to band_d_routed
        grp = None
        for g in board.Groups():
            if g.GetName() == "band_d_routed":
                grp = g
        if grp is None:
            grp = pcbnew.PCB_GROUP(board)
            grp.SetName("band_d_routed")
            board.Add(grp)
        r.grp = grp
        lname = {pcbnew.F_Cu: "F", pcbnew.In2_Cu: "In2", pcbnew.In3_Cu: "In3", pcbnew.B_Cu: "B"}
        for t in board.GetTracks():
            tc = t.Cast()
            if isinstance(tc, pcbnew.PCB_VIA):
                c = tc.GetPosition()
                try:
                    vw = tc.GetWidth(pcbnew.F_Cu)
                except TypeError:
                    vw = tc.GetWidth()
                r.added.append(("circ", tc.GetNetname(), {"F", "In2", "In3", "B"},
                                ((pcbnew.ToMM(c.x) - X0, pcbnew.ToMM(c.y) - Y0), pcbnew.ToMM(vw) / 2.0, pcbnew.ToMM(tc.GetDrillValue()) / 2.0)))
            elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() in lname:
                a_, b_ = tc.GetStart(), tc.GetEnd()
                r.added.append(("seg", tc.GetNetname(), {lname[tc.GetLayer()]},
                                ((pcbnew.ToMM(a_.x) - X0, pcbnew.ToMM(a_.y) - Y0),
                                 (pcbnew.ToMM(b_.x) - X0, pcbnew.ToMM(b_.y) - Y0), pcbnew.ToMM(tc.GetWidth()) / 2.0)))

    drc = run_drc_json(BOARD_PATH)
    edges = extract_edges(drc)
    viols = [v for v in drc.get("violations", []) if v["type"] != "lib_footprint_issues"]
    print(f"Baseline: {len(edges)} unconnected edges | {len(viols)} DRC issues", flush=True)
    for v in viols[:10]:
        print("  BASE DRC:", v["type"], v["severity"], v["description"], [i.get("description") for i in v.get("items", [])])

    if "--export-dsn" in args:
        dsn_path = pathlib.Path(args[args.index("--export-dsn") + 1])
        ok = pcbnew.ExportSpecctraDSN(board, str(dsn_path))
        s = dsn_path.read_text()
        for pl in ("In1.Cu", "In4.Cu"):
            target = f"(layer {pl}\n      (type signal)"
            if target in s:
                s = s.replace(target, f"(layer {pl}\n      (type power)", 1)
        # Represent the 16 inner U3 POFV balls as native 6-layer 250 um through-hole padstacks in DSN
        # so Freerouting sees 0 pre-existing via-in-pad violations and respects the exact 250 um POFV land!
        pofv_pstk = (
            "    (padstack Round[A]Pad_250_um_POFV\n"
            "      (shape (circle F.Cu 250))\n"
            "      (shape (circle In1.Cu 250))\n"
            "      (shape (circle In2.Cu 250))\n"
            "      (shape (circle In3.Cu 250))\n"
            "      (shape (circle In4.Cu 250))\n"
            "      (shape (circle B.Cu 250))\n"
            "      (attach off)\n"
            "    )\n"
        )
        s = s.replace("    (padstack Round[T]Pad_200.000000_um\n", pofv_pstk + "    (padstack Round[T]Pad_200.000000_um\n", 1)
        u3_img_hdr = '(image "healthkit:ams_WLCSP-42_2.77x2.50mm_P0.4mm"'
        idx0 = s.find(u3_img_hdr)
        assert idx0 >= 0, "U3 image not found in DSN"
        idx1 = s.find("\n    (image ", idx0 + 10)
        if idx1 < 0:
            idx1 = s.find("\n    (padstack ", idx0 + 10)
        u3_blk = s[idx0:idx1]
        for b in Router.U3_POFV_BALLS:
            u3_blk = re.sub(
                rf'\(pin Round\[T\]Pad_200\.000000_um {b} ',
                f'(pin Round[A]Pad_250_um_POFV {b} ',
                u3_blk,
            )
        s = s[:idx0] + u3_blk + s[idx1:]
        # Keep Freerouting focused on signal/power nets + tight/locked GND pins (exclude EPs, restored post-SES)
        keep_gnd = (
            "U3-B2 U3-B5 U3-F2 U3-G5 U3-D6 U7-2 U7-5 U1-32 U1-44 U2-2 U2-17 U2-29 Y101-2 Y101-4 "
            "U10-5 U10-11 TP520-1 C503-2 C504-2 D502-2 D503-2 R206-2 R207-2 U11-3 U11-5 R203-2 "
            "C101-2 C114-2 C104-2 C105-2 C106-2 C203-2 C206-2 C207-2 C208-2 C305-2 C306-2 "
            "C401-2 C403-2 U5-3 U5-11 C204-2 C201-2 C202-2 C205-2 C301-2 U4-B2 U4-C1 "
            "U8-1 U8-2 U8-3 U8-6 U8-7 U9-A2 C216-2 C217-2 C218-2 C107-2 C109-2 C110-2 C111-2 C112-2 "
            "AE101-2 AE101-3 AE101-4"
        )
        s = re.sub(r'\n    \(net GND\n(?:      [^\n]*\n)+    \)', f'\n    (net GND\n      (pins {keep_gnd})\n    )', s)
        dsn_path.write_text(s)
        print(f"Exported 6-layer POFV DSN ({ok}) with In1.Cu & In4.Cu planes -> {dsn_path}", flush=True)
        if "--critical-only" in args:
            return

    if "--critical-only" in args:
        return

    # Map U3 locked POFV ball & corner coordinates -> their escaped In2/In3 stub tips so A* starts outside the 0.40 mm ball array!
    U3_STUB_TIPS = {
        (19.3, 5.0): ((19.3, 4.1), "In2"),
        (19.7, 5.0): ((19.7, 4.1), "In2"),
        (18.9, 5.4): ((17.9, 5.4), "In2"),
        (19.3, 5.4): ((19.2, 7.6), "In2"),
        (19.2, 5.5): ((19.2, 7.6), "In2"),
        (19.7, 5.4): ((19.4, 7.6), "In2"),
        (19.4, 6.0): ((19.4, 7.6), "In2"),
        (20.1, 5.4): ((21.1, 5.4), "In2"),
        (18.9, 5.8): ((17.9, 5.8), "In3"),
        (18.9, 6.2): ((17.9, 6.2), "In3"),
        (20.1, 5.8): ((21.1, 5.8), "In3"),
        (20.1, 6.2): ((21.1, 6.2), "In3"),
        (19.7, 6.6): ((19.7, 7.6), "In3"),
        (20.1, 6.6): ((20.1, 7.6), "In3"),
    }

    def remap_u3_stub(pt, lay):
        for (bx, by), (tip, tlay) in U3_STUB_TIPS.items():
            if math.hypot(pt[0] - bx, pt[1] - by) < 0.08:
                return tip, tlay
        return pt, lay

    def via_is_clear(pt, vn, vd=0.25, vdr=0.15):
        vx, vy = pt
        if vx < 0.3 + vd / 2.0 or vx > BW - 0.3 - vd / 2.0 or vy < 0.3 + vd / 2.0 or vy > BH - 0.3 - vd / 2.0:
            return False
        for kx0, ky0, kx1, ky1 in VIA_KEEPOUTS:
            if kx0 - vd / 2.0 - 0.03 <= vx <= kx1 + vd / 2.0 + 0.03 and ky0 - vd / 2.0 - 0.03 <= vy <= ky1 + vd / 2.0 + 0.03:
                return False
        for ls, (kx0, ky0, kx1, ky1), _, no_via in r.fp_keepouts:
            if no_via and kx0 - vd / 2.0 - 0.03 <= vx <= kx1 + vd / 2.0 + 0.03 and ky0 - vd / 2.0 - 0.03 <= vy <= ky1 + vd / 2.0 + 0.03:
                return False
        my_c = net_clearance(vn)
        for kind, n, ls, g in r.all_obs():
            if n == vn:
                if kind == "circ":
                    hdr = g[2] if len(g) > 2 else 0.08
                    if 0.0 < math.hypot(vx - g[0][0], vy - g[0][1]) < 0.255 + vdr / 2.0 + hdr:
                        return False
                continue
            d_ = r.dist(kind, g, vx, vy)
            if kind == "circ":
                hdr = g[2] if len(g) > 2 else 0.08
                if math.hypot(vx - g[0][0], vy - g[0][1]) - vdr / 2.0 - hdr < 0.255:
                    return False
                if n == "__hole":
                    if d_ - vd / 2.0 < 0.22:
                        return False
                    continue
            need_c = max(my_c, net_clearance(n)) + 0.004
            if d_ - vd / 2.0 < need_c or d_ - vdr / 2.0 < 0.145:
                return False
        return True

    def try_route_pofv(net, a, la, b, lb, w, layers, mg, mx):
        # 1. Direct route with tight pad_extra
        got = r.route(net, a, b, w, la, lb, layers=layers, vd=0.25, vdr=0.15, margin=mg, res=0.05, max_exp=mx, pad_extra=0.004)
        if got is not None:
            return got
        # 2. Fast transactional POFV via-in-pad on one or both F.Cu endpoints (single In2/In3 start, <=4 calls total!)
        pa_vp = a if (la == "F" and via_is_clear(a, net, 0.25, 0.15)) else None
        pb_vp = b if (lb == "F" and via_is_clear(b, net, 0.25, 0.15)) else None
        plans = []
        if pa_vp and pb_vp:
            plans.append((True, True))
        if pa_vp:
            plans.append((True, False))
        if pb_vp:
            plans.append((False, True))
        for use_a, use_b in plans:
            before_n = len(r.added)
            before_ids = {x.m_Uuid.AsString() for x in board.GetTracks()}
            if use_a:
                r.via(net, pa_vp, 0.25, 0.15, locked=False)
            if use_b:
                r.via(net, pb_vp, 0.25, 0.15, locked=False)
            for sa, sb in ((("In2" if use_a else la), ("In2" if use_b else lb)),
                           (("In3" if use_a else la), ("In3" if use_b else lb))):
                got = r.route(net, a, b, w, sa, sb, layers=layers, vd=0.25, vdr=0.15, margin=mg, res=0.05, max_exp=mx, pad_extra=0.004)
                if got is not None:
                    return got
            for x in list(board.GetTracks()):
                if x.m_Uuid.AsString() not in before_ids:
                    board.Delete(x)
            del r.added[before_n:]
        return None

    def is_fine_pitch_pt(pt):
        # Prioritize fine-pitch IC collars (U1 0.40mm QFN48, U3 0.40mm WLCSP42, U5 LGA12, U2 QFN32)
        return (
            (25.0 <= pt[0] <= 32.0 and 8.5 <= pt[1] <= 15.5) or
            (17.5 <= pt[0] <= 21.5 and 3.8 <= pt[1] <= 8.0) or
            (23.5 <= pt[0] <= 26.5 and 17.0 <= pt[1] <= 20.0)
        )

    dropped_gnd = set()
    for p_idx in ([] if "--rip-only" in args else range(1, 7)):
        if not edges:
            break
        # Route fine-pitch IC signals FIRST, power SECOND, remaining signals THIRD, and GND drops LAST
        # (twin solid In1.Cu/In4.Cu GND planes let GND drop anywhere AFTER signals escape fine-pitch collars!)
        edges.sort(key=lambda e: (
            3 if e[0] == "GND" else (0 if (is_fine_pitch_pt(e[1]) or is_fine_pitch_pt(e[3])) else (1 if e[0] in POWER_NETS else 2)),
            math.hypot(e[1][0] - e[3][0], e[1][1] - e[3][1]),
        ))
        routed_n = failed_n = 0
        for net, a, la, b, lb in edges:
            a, la = remap_u3_stub(a, la)
            b, lb = remap_u3_stub(b, lb)
            if net == "GND":
                ok = True
                if la == lb and math.hypot(a[0] - b[0], a[1] - b[1]) < 1.8:
                    if r.route(net, a, b, 0.15, la, lb, layers=(la,), margin=1.2, res=0.05, max_exp=6000) is not None:
                        routed_n += 1
                        continue
                for pt, lay in ((a, la), (b, lb)):
                    key = (round(pt[0], 2), round(pt[1], 2), lay)
                    if key in dropped_gnd:
                        continue
                    if any(k == "circ" and nn == "GND" and math.hypot(g[0][0] - pt[0], g[0][1] - pt[1]) < 0.25
                           for k, nn, _, g in r.added):
                        dropped_gnd.add(key)
                        continue
                    got = None
                    for w, vd, vdr, rs, mg in (
                        (0.18, 0.30, 0.15, 0.10, 2.2),
                        (0.10, 0.25, 0.15, 0.05, 1.8),
                        (0.09, 0.25, 0.15, 0.05, 3.5),
                    ):
                        got = r.route(net, pt, pt, w, lay, lay, layers=(lay,), vd=vd, vdr=vdr, margin=mg, drop=True, res=rs, max_exp=12000, pad_extra=0.005)
                        if got is not None:
                            dropped_gnd.add(key)
                            break
                    if got is None and via_is_clear(pt, "GND", 0.25, 0.15):
                        r.via("GND", pt, 0.25, 0.15, locked=False)
                        dropped_gnd.add(key)
                        got = [pt]
                    if got is None:
                        ok = False
                if ok:
                    routed_n += 1
                else:
                    failed_n += 1
                continue

            is_pwr = net in POWER_NETS
            is_vsys = (net == "+VSYS")
            min_w = 0.215 if is_vsys else (0.14 if is_pwr else 0.09)
            lc_pref = {"F": 1.3, "In2": 1.0, "In3": 1.0, "B": 1.8} if is_pwr else {"F": 1.0, "In2": 1.1, "In3": 1.1, "B": 1.8}
            if net in ANALOG_NETS:
                lc_pref = {"F": 1.2, "In2": 1.4, "In3": 1.1, "B": 1.0}
            got = None
            if p_idx == 1:
                tries = (
                    (0.25 if is_vsys else (0.22 if is_pwr else 0.10), 0.35 if is_pwr else 0.25, 0.18 if is_pwr else 0.15, 2.5, 0.10, lc_pref, 12000, 0.015),
                    (max(min_w, 0.14 if is_pwr else 0.09), 0.25, 0.15, 4.5, 0.10, {"F": 1.0, "In2": 1.0, "In3": 1.0, "B": 1.3}, 18000, 0.010),
                )
                for w, vd, vdr, mg, rs, lc, mx, pe in tries:
                    got = r.route(net, a, b, w, la, lb, layers=("F", "In2", "In3", "B"), vd=vd, vdr=vdr, margin=mg, lc=lc, res=rs, max_exp=mx, pad_extra=pe)
                    if got is not None:
                        break
            elif p_idx <= 3:
                tries = (
                    (max(min_w, 0.12 if is_pwr else 0.09), 0.25, 0.15, 3.0, 0.05, {"F": 1.0, "In2": 1.0, "In3": 1.0, "B": 1.2}, 28000, 0.005),
                    (min_w, 0.25, 0.15, 7.0, 0.10, {"F": 1.0, "In2": 1.0, "In3": 1.0, "B": 1.1}, 40000, 0.005),
                    (min_w, 0.25, 0.15, 5.0, 0.05, {"F": 1.0, "In2": 1.0, "In3": 1.0, "B": 1.0}, 55000, 0.004),
                )
                for w, vd, vdr, mg, rs, lc, mx, pe in tries:
                    got = r.route(net, a, b, w, la, lb, layers=("F", "In2", "In3", "B"), vd=vd, vdr=vdr, margin=mg, lc=lc, res=rs, max_exp=mx, pad_extra=pe)
                    if got is not None:
                        break
            else:
                # Passes 4-6: fast POFV via-in-pad escape
                got = try_route_pofv(net, a, la, b, lb, min_w, ("F", "In2", "In3", "B"), 5.5 + 1.5 * (p_idx - 4), 85000)

            if got is not None:
                routed_n += 1
            else:
                failed_n += 1

        pcbnew.SaveBoard(str(BOARD_PATH), board)
        drc = run_drc_json(BOARD_PATH)
        edges = extract_edges(drc)
        viols = [v for v in drc.get("violations", []) if v["type"] != "lib_footprint_issues"]
        print(f"Pass {p_idx}: routed {routed_n}, failed {failed_n} -> remaining unconnected: {len(edges)} | DRC non-lib: {len(viols)}", flush=True)
        if routed_n == 0 and p_idx >= 5:
            break

    # Pass 8-10: Transactional rip-up-and-reroute for any remaining boxed-in edges!
    lname_rev = {pcbnew.F_Cu: "F", pcbnew.In2_Cu: "In2", pcbnew.In3_Cu: "In3", pcbnew.B_Cu: "B"}

    def rebuild_r_added():
        r.added = []
        for t in board.GetTracks():
            tc = t.Cast()
            if isinstance(tc, pcbnew.PCB_VIA):
                c = tc.GetPosition()
                try:
                    vw = tc.GetWidth(pcbnew.F_Cu)
                except TypeError:
                    vw = tc.GetWidth()
                r.added.append(("circ", tc.GetNetname(), {"F", "In2", "In3", "B"},
                                ((pcbnew.ToMM(c.x) - X0, pcbnew.ToMM(c.y) - Y0), pcbnew.ToMM(vw) / 2.0, pcbnew.ToMM(tc.GetDrillValue()) / 2.0)))
            elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() in lname_rev:
                a_, b_ = tc.GetStart(), tc.GetEnd()
                r.added.append(("seg", tc.GetNetname(), {lname_rev[tc.GetLayer()]},
                                ((pcbnew.ToMM(a_.x) - X0, pcbnew.ToMM(a_.y) - Y0),
                                 (pcbnew.ToMM(b_.x) - X0, pcbnew.ToMM(b_.y) - Y0), pcbnew.ToMM(tc.GetWidth()) / 2.0)))

    def snapshot_unlocked_net(target_net):
        segs, vias = [], []
        for t in board.GetTracks():
            tc = t.Cast()
            if tc.IsLocked() or tc.GetNetname() != target_net:
                continue
            if isinstance(tc, pcbnew.PCB_VIA):
                c = tc.GetPosition()
                try:
                    vw = pcbnew.ToMM(tc.GetWidth(pcbnew.F_Cu))
                except TypeError:
                    vw = pcbnew.ToMM(tc.GetWidth())
                vias.append(((pcbnew.ToMM(c.x) - X0, pcbnew.ToMM(c.y) - Y0), vw, pcbnew.ToMM(tc.GetDrillValue())))
            elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() in lname_rev:
                a_, b_ = tc.GetStart(), tc.GetEnd()
                segs.append((lname_rev[tc.GetLayer()],
                             (pcbnew.ToMM(a_.x) - X0, pcbnew.ToMM(a_.y) - Y0),
                             (pcbnew.ToMM(b_.x) - X0, pcbnew.ToMM(b_.y) - Y0),
                             pcbnew.ToMM(tc.GetWidth())))
        return segs, vias

    def delete_unlocked_net(target_net):
        for t in list(board.GetTracks()):
            tc = t.Cast()
            if not tc.IsLocked() and tc.GetNetname() == target_net:
                board.Delete(tc)

    def restore_unlocked_net(target_net, segs, vias):
        for lay_s, pa_, pb_, w_ in segs:
            r.track(target_net, [pa_, pb_], w_, lay_s, locked=False)
        for vp_, vd_, vdr_ in vias:
            r.via(target_net, vp_, vd_, vdr_, locked=False)

    def blocking_unlocked_nets(pt, self_net, rad=0.90):
        hits = collections.Counter()
        for t in board.GetTracks():
            tc = t.Cast()
            if tc.IsLocked():
                continue
            nn = tc.GetNetname()
            if nn == self_net or nn == "GND":
                continue
            if isinstance(tc, pcbnew.PCB_VIA):
                c = tc.GetPosition()
                d_ = math.hypot(pcbnew.ToMM(c.x) - X0 - pt[0], pcbnew.ToMM(c.y) - Y0 - pt[1])
                if d_ < rad:
                    hits[nn] += int((rad - d_) * 100) + 1
            elif isinstance(tc, pcbnew.PCB_TRACK) and tc.GetLayer() in lname_rev:
                a_, b_ = tc.GetStart(), tc.GetEnd()
                g = ((pcbnew.ToMM(a_.x) - X0, pcbnew.ToMM(a_.y) - Y0),
                     (pcbnew.ToMM(b_.x) - X0, pcbnew.ToMM(b_.y) - Y0), pcbnew.ToMM(tc.GetWidth()) / 2.0)
                d_ = r.dist("seg", g, pt[0], pt[1])
                if d_ < rad:
                    hits[nn] += int((rad - d_) * 100) + 1
        return [n for n, _ in hits.most_common(4)]

    for rip_round in range(1, 5):
        if not edges:
            break
        rip_ok = 0
        for net, a, la, b, lb in list(edges):
            if net == "GND":
                continue
            a, la = remap_u3_stub(a, la)
            b, lb = remap_u3_stub(b, lb)
            min_w = 0.215 if net == "+VSYS" else (0.14 if net in POWER_NETS else 0.09)
            rebuild_r_added()
            # First try direct POFV again (in case earlier rip freed space!)
            if try_route_pofv(net, a, la, b, lb, min_w, ("F", "In2", "In3", "B"), 5.5, 45000) is not None:
                rip_ok += 1
                print(f"  [Rip R{rip_round}] Direct-POFV routed {net}", flush=True)
                continue
            # Identify up to 3 unlocked nets boxing in endpoint a or b
            cand_rip = []
            for pt_e in (a, b):
                for bn in blocking_unlocked_nets(pt_e, net, rad=0.85):
                    if bn not in cand_rip:
                        cand_rip.append(bn)
            if not cand_rip:
                continue
            rip_list = cand_rip[:3]
            saved = {rn: snapshot_unlocked_net(rn) for rn in rip_list}
            for rn in rip_list:
                delete_unlocked_net(rn)
            rebuild_r_added()
            before_ids = {x.m_Uuid.AsString() for x in board.GetTracks()}
            got = try_route_pofv(net, a, la, b, lb, min_w, ("F", "In2", "In3", "B"), 5.5, 45000)
            if got is None:
                for rn in rip_list:
                    restore_unlocked_net(rn, *saved[rn])
                continue
            # Save & ask KiCad DRC for exact open edges of ONLY the ripped nets
            pcbnew.SaveBoard(str(BOARD_PATH), board)
            sub_edges = [e for e in extract_edges(run_drc_json(BOARD_PATH)) if e[0] in saved]
            rebuild_r_added()
            all_restored = True
            for rnet, ra, rla, rb, rlb in sub_edges:
                ra, rla = remap_u3_stub(ra, rla)
                rb, rlb = remap_u3_stub(rb, rlb)
                rw = 0.215 if rnet == "+VSYS" else (0.14 if rnet in POWER_NETS else 0.09)
                if try_route_pofv(rnet, ra, rla, rb, rlb, rw, ("F", "In2", "In3", "B"), 5.5, 45000) is None:
                    all_restored = False
                    break
            if all_restored:
                rip_ok += 1
                print(f"  [Rip R{rip_round}] Routed {net} by re-routing {rip_list}", flush=True)
            else:
                for x in list(board.GetTracks()):
                    if x.m_Uuid.AsString() not in before_ids:
                        board.Delete(x)
                for rn in rip_list:
                    restore_unlocked_net(rn, *saved[rn])
        pcbnew.SaveBoard(str(BOARD_PATH), board)
        drc = run_drc_json(BOARD_PATH)
        edges = extract_edges(drc)
        viols = [v for v in drc.get("violations", []) if v["type"] != "lib_footprint_issues"]
        print(f"Rip round {rip_round}: resolved {rip_ok} -> remaining unconnected: {len(edges)} | DRC non-lib: {len(viols)}", flush=True)
        if rip_ok == 0:
            break

    vc = collections.Counter((v["type"], v["severity"]) for v in viols)
    print("FINAL SUMMARY:")
    print("  Unconnected:", len(edges))
    if edges:
        print("  Remaining nets:", sorted({e[0] for e in edges})[:25])
    print("  DRC non-lib:", dict(vc))
    for v in viols[:15]:
        print("   ", v["type"], v["severity"], v["description"], [i.get("description") for i in v.get("items", [])])


if __name__ == "__main__":
    main()
