"""Minimal KiCad schematic generator used to draft rev A sheets.

Generated sheets are a STARTING POINT. Once a sheet has been edited by hand in KiCad,
don't regenerate it; the generator would overwrite those edits.

Style: every component pin gets a short wire stub that ends in a net label, a
hierarchical label, a power symbol or a no-connect. Connectivity is carried by
names, so ERC can verify the whole sheet.
"""
from __future__ import annotations
import copy, math, uuid, pathlib, re

KICAD_SYMBOLS = pathlib.Path("/Applications/KiCad/KiCad.app/Contents/SharedSupport/symbols")
NS = uuid.UUID("6f1c6a5e-2b1f-4c55-9a51-8d0a3c2e7b10")   # same namespace as the skeleton generator
GRID = 1.27

def uid(*parts) -> str:
    return str(uuid.uuid5(NS, "/".join(str(p) for p in parts)))

# ------------------------------------------------------------------ s-expressions
class Q(str):
    """A quoted string atom."""

def parse(text: str):
    tokens = re.findall(r'\(|\)|"(?:\\.|[^"\\])*"|[^\s()"]+', text)
    stack, cur = [], []
    for t in tokens:
        if t == "(":
            stack.append(cur); cur = []
        elif t == ")":
            done = cur; cur = stack.pop(); cur.append(done)
        elif t.startswith('"'):
            cur.append(Q(bytes(t[1:-1], "utf-8").decode("unicode_escape").encode("latin-1").decode("utf-8")))
        else:
            cur.append(t)
    return cur

def q(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'

def dump(node, ind=1) -> str:
    if isinstance(node, Q):
        return q(node)
    if not isinstance(node, list):
        return str(node)
    if all(not isinstance(c, list) for c in node):
        return "(" + " ".join(dump(c) for c in node) + ")"
    pad = "\t" * ind
    head = [c for c in node if not isinstance(c, list)]
    out = "(" + " ".join(dump(c) for c in head)
    for c in node:
        if isinstance(c, list):
            out += "\n" + pad + dump(c, ind + 1)
    return out + "\n" + "\t" * (ind - 1) + ")"

def find(node, key):
    return [c for c in node if isinstance(c, list) and c and c[0] == key]

def first(node, key):
    r = find(node, key); return r[0] if r else None

# ------------------------------------------------------------------ symbol libraries
_libcache: dict[str, dict] = {}

def load_lib(path) -> dict:
    path = str(path)
    if path not in _libcache:
        tree = parse(pathlib.Path(path).read_text())[0]
        _libcache[path] = {c[1]: c for c in find(tree, "symbol")}
    return _libcache[path]

def flat_symbol(lib_path, name) -> list:
    """Return a symbol with any `extends` resolved."""
    syms = load_lib(lib_path)
    sym = copy.deepcopy(syms[name])
    ext = first(sym, "extends")
    if not ext:
        return sym
    parent = flat_symbol(lib_path, ext[1])
    pname = parent[1]
    out = ["symbol", Q(name)]
    for c in parent[2:]:
        if isinstance(c, list) and c[0] in ("pin_numbers", "pin_names", "exclude_from_sim", "in_bom", "on_board", "power"):
            out.append(c)
    out += [c for c in sym[2:] if isinstance(c, list) and c[0] == "property"]
    for c in parent[2:]:
        if isinstance(c, list) and c[0] == "symbol":
            c = copy.deepcopy(c); c[1] = Q(name + c[1][len(pname):]); out.append(c)
    out.append(["embedded_fonts", "no"])
    return out

class Pin:
    def __init__(self, number, name, etype, x, y, angle, length):
        self.number, self.name, self.etype = number, name, etype
        self.x, self.y, self.angle, self.length = x, y, angle, length

def symbol_pins(sym) -> dict[str, Pin]:
    pins = {}
    for sub in find(sym, "symbol"):
        unit = int(sub[1].rsplit("_", 2)[-2])
        if unit not in (0, 1):
            continue
        for p in find(sub, "pin"):
            at = first(p, "at"); ln = first(p, "length")
            num = first(p, "number")[1]; nm = first(p, "name")[1]
            pins[str(num)] = Pin(str(num), str(nm), p[1], float(at[1]), float(at[2]),
                                 float(at[3]) if len(at) > 3 else 0.0, float(ln[1]))
    return pins

# ------------------------------------------------------------------ sheet builder
def rot(x, y, deg):
    r = math.radians(deg)
    return (x * math.cos(r) - y * math.sin(r), x * math.sin(r) + y * math.cos(r))

def snap(v):
    return round(v / GRID) * GRID

FONT = ["effects", ["font", ["size", "1.27", "1.27"]]]

def eff(justify=None, hide=False):
    e = copy.deepcopy(FONT)
    if justify: e.append(["justify"] + justify.split())
    if hide: e.append(["hide", "yes"])
    return e

def f(v):  # number formatting
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s

class Sheet:
    def __init__(self, project, root_uuid, sheet_name, sheet_uuid, sheetsym_uuid, title, comments, paper="A3"):
        self.project, self.root_uuid, self.name = project, root_uuid, sheet_name
        self.uuid, self.sheetsym_uuid = sheet_uuid, sheetsym_uuid
        self.title, self.comments, self.paper = title, comments, paper
        self.lib_symbols: dict[str, list] = {}
        self.items: list = []
        self.refs: set[str] = set()
        self.date = "2026-11-08"   # title-block date; set per sheet when it is (re)drawn
        self.field_defaults = None  # optional callable(lib_id, value, footprint) -> dict of default fields (explicit fields win)

    # -- library
    def use(self, lib_id, lib_path=None):
        if lib_id not in self.lib_symbols:
            lib, name = lib_id.split(":")
            lib_path = lib_path or KICAD_SYMBOLS / f"{lib}.kicad_sym"
            sym = flat_symbol(lib_path, name)
            emb = copy.deepcopy(sym); emb[1] = Q(lib_id)
            self.lib_symbols[lib_id] = emb
        return self.lib_symbols[lib_id]

    def pins(self, lib_id):
        return symbol_pins(self.use(lib_id))

    # -- primitives
    def wire(self, x1, y1, x2, y2):
        self.items.append(["wire", ["pts", ["xy", f(x1), f(y1)], ["xy", f(x2), f(y2)]],
                           ["stroke", ["width", "0"], ["type", "default"]],
                           ["uuid", Q(uid(self.name, "w", f(x1), f(y1), f(x2), f(y2)))]])

    def label(self, net, x, y, angle=0, kind="label", shape="bidirectional"):
        just = {0: "left bottom", 90: "left bottom", 180: "right bottom", 270: "right bottom"}[angle % 360]
        if kind == "label":
            self.items.append(["label", Q(net), ["at", f(x), f(y), str(angle)], ["fields_autoplaced", "yes"],
                               eff(just), ["uuid", Q(uid(self.name, "lbl", net, f(x), f(y)))]])
        else:  # hierarchical
            just = {0: "left", 90: "left", 180: "right", 270: "right"}[angle % 360]
            self.items.append(["hierarchical_label", Q(net), ["shape", shape], ["at", f(x), f(y), str(angle)],
                               ["fields_autoplaced", "yes"], eff(just), ["uuid", Q(uid(self.name, "hl", net, f(x), f(y)))]])

    def junction(self, x, y):
        self.items.append(["junction", ["at", f(x), f(y)], ["diameter", "0"], ["color", "0", "0", "0", "0"],
                           ["uuid", Q(uid(self.name, "j", f(x), f(y)))]])

    def no_connect(self, x, y):
        self.items.append(["no_connect", ["at", f(x), f(y)], ["uuid", Q(uid(self.name, "nc", f(x), f(y)))]])

    def text(self, s, x, y, size=1.27):
        e = ["effects", ["font", ["size", f(size), f(size)]], ["justify", "left", "top"]]
        self.items.append(["text", Q(s), ["exclude_from_sim", "no"], ["at", f(x), f(y), "0"], e,
                           ["uuid", Q(uid(self.name, "txt", s[:40], f(x), f(y)))]])

    # -- symbols
    def place(self, lib_id, ref, value, x, y, angle=0, footprint="", fields=None, dnp=False, hide_value=False,
              lib_path=None, in_bom=True, prop_at=None):
        """prop_at: optional {field: (dx, dy, justify)} sheet-relative overrides. Overridden fields get a text
        angle equal to the symbol angle, because KiCad draws field text relative to the symbol rotation;
        that keeps them horizontal on rotated parts. Other fields keep the default placement."""
        sym = self.use(lib_id, lib_path)
        x, y = snap(x), snap(y)
        assert ref not in self.refs or ref.startswith("#"), f"duplicate ref {ref}"
        self.refs.add(ref)
        is_power = ref.startswith("#")
        lib_ds = next((str(lp[2]) for lp in find(sym, "property") if lp[1] == "Datasheet" and str(lp[2]).strip()), "~")
        props = [("Reference", ref, is_power), ("Value", value, hide_value),
                 ("Footprint", footprint, True), ("Datasheet", lib_ds, True)]
        merged = dict(self.field_defaults(lib_id, value, footprint) or {}) if (self.field_defaults and not is_power) else {}
        merged.update(fields or {})
        fields = merged
        for k, v in (fields or {}).items():
            props.append((k, v, True))
        node = ["symbol", ["lib_id", Q(lib_id)], ["at", f(x), f(y), str(angle)], ["unit", "1"],
                ["exclude_from_sim", "no"], ["in_bom", "yes" if in_bom and not is_power else "no"],
                ["on_board", "yes"], ["dnp", "yes" if dnp else "no"], ["fields_autoplaced", "yes"],
                ["uuid", Q(uid(self.name, "sym", ref))]]
        dy = {"Reference": -3.81, "Value": 3.81}
        lib_at = {}
        for lp in find(sym, "property"):
            at = first(lp, "at"); e = first(lp, "effects"); j = first(e, "justify") if e else None
            lib_at[lp[1]] = (float(at[1]), float(at[2]), " ".join(j[1:]) if j else None)
        use_lib = is_power or len(symbol_pins(sym)) > 3
        for k, v, hidden in props:
            just = "left"
            px, py = x + 3.81, y + dy.get(k, 0)
            if use_lib and k in lib_at:
                lx, ly, just = lib_at[k]
                rx, ry = rot(lx, ly, angle)
                px, py = x + rx, y - ry
            fang = "0"
            if prop_at and k in prop_at:
                ddx, ddy, just = prop_at[k]
                px, py, fang = x + ddx, y + ddy, str(angle % 180)
            node.append(["property", Q(k), Q(v), ["at", f(px), f(py), fang], eff(just, hide=hidden)])
        for p in symbol_pins(sym).values():
            node.append(["pin", Q(p.number), ["uuid", Q(uid(self.name, "pin", ref, p.number))]])
        node.append(["instances", ["project", Q(self.project),
                     ["path", Q(f"/{self.root_uuid}/{self.sheetsym_uuid}"), ["reference", Q(ref)], ["unit", "1"]]]])
        self.items.append(node)
        return self.pin_points(lib_id, x, y, angle)

    def pin_points(self, lib_id, x, y, angle=0):
        """Map pin number -> (sx, sy, outward_dx, outward_dy) in sheet coordinates."""
        x, y = snap(x), snap(y)
        out = {}
        for p in self.pins(lib_id).values():
            rx, ry = rot(p.x, p.y, angle)
            sx, sy = snap(x + rx), snap(y - ry)
            ox, oy = rot(1, 0, p.angle + 180 + angle)
            out[p.number] = (sx, sy, round(ox), -round(oy))
            out.setdefault("_names", {})[p.number] = p.name
        return out

    # -- helpers for the label-on-pin style
    def stub(self, pt, net=None, length=2.54, kind="label", shape="bidirectional", power=None, nc=False):
        sx, sy, dx, dy = pt
        if nc:
            self.no_connect(sx, sy); return
        ex, ey = sx + dx * length, sy + dy * length
        self.wire(sx, sy, ex, ey)
        if power:
            lib_id, ref = power
            is_gnd = lib_id.endswith(":GND")
            d = (dx, dy)
            ang = ({(0, 1): 0, (0, -1): 180, (-1, 0): 270, (1, 0): 90} if is_gnd
                   else {(0, -1): 0, (0, 1): 180, (-1, 0): 90, (1, 0): 270})[d]
            self.place(lib_id, ref, lib_id.split(":")[1], ex, ey, angle=ang, hide_value=is_gnd,
                       lib_path=None if lib_id.startswith(("power:",)) else POWER_LIB)
            return
        angle = {(1, 0): 0, (-1, 0): 180, (0, -1): 90, (0, 1): 270}[(dx, dy)]
        self.label(net, ex, ey, angle, kind=kind, shape=shape)

    # -- output
    def write(self, path):
        head = ["kicad_sch", ["version", "20250610"], ["generator", Q("eeschema")], ["generator_version", Q("9.99")],
                ["uuid", Q(self.uuid)], ["paper", Q(self.paper)],
                ["title_block", ["title", Q(self.title)], ["date", Q(self.date)], ["rev", Q("A")],
                 ["company", Q("")]] + [["comment", str(i + 1), Q(c)] for i, c in enumerate(self.comments)],
                ["lib_symbols"] + list(self.lib_symbols.values())]
        pathlib.Path(path).write_text(dump(head + self.items) + "\n")

POWER_LIB = None  # set by caller to the project library path for custom rail symbols
