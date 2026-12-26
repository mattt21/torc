"""Band Rev D (EVT0) self-contained custom footprints (zero legacy ring/band-a/b/c imports).

All custom footprints verified directly from official manufacturer PDF drawings:
    ams_WLCSP-42_2.77x2.50mm_P0.4mm        AS7058 DS001077 Fig. 66
    TI_DSBGA-6_YBG_1.49x0.95mm_P0.4mm      TMP119 SNIS236 YBG0006-C01
    TI_DSBGA-6_YBH_1.29x0.90mm_P0.4mm      TPS612994 SLVSGS9G YBH0006-C03 (pp. 35-37)
    Texas_DLC0008B_VSON-HR-8_2.0x1.5mm_P0.5mm  TPS62821 SLVSDV6C DLC0008B (pp. 29-31)
    ADI_DFN-10-1EP_3x3mm_P0.5mm_DD10       LTC4368 Rev. C DD-10 DWG 05-08-1699 (p. 20)
    Vishay_PowerPAK_1212-8W_Dual           SQS966ENW Doc 75966 & Doc 72598 BW (p. 1, 10)
    TDK_TFM201610ALM_2.0x1.6mm             TDK TFM201610ALM (p. 3)
    Bourns_SOD-323_CDSOD323                Bourns CDSOD323-TxxC (p. 2)
    Bourns_SF-0603F_0603                   Bourns SF-0603F (p. 2)
    ADI_LGA-12_2.2x2.3mm_CC-12-4           ADXL367 Rev. 0 Fig. 64
    TDK_PLEA67_1006Metric                  TDK PLEA67BCA4R7M-1PT00
    Kyocera_CX1612_4Pin_1.6x1.2mm          Kyocera CX1612DB 32 MHz
    Epson_FC1610BN_1.6x1.0mm               Abracon ABS05 / Epson FC1610BN 32.768 kHz
    TaiyoYuden_LSCND1608_1608Metric        Taiyo Yuden LSCND1608 / Cyntec HTTH16080H
    Harwin_S7241-45R_Spring_3.0x1.5mm      Harwin S7241-45R Issue 3 (1 A, 50 mOhm max)
    Cell_Tab_Pads_2x1.5x2.5mm_P3.0mm       LiPo wire/tab solder pads
    Band_Electrode_Contact_2x2mm           ENIG contact pad (touch electrode E3)
    LRA_Pads_2x1.5x2.0mm_P2.5mm            LRA flex/wire solder pads
    ams_SFH7074_12.0x4.1mm                 ams OSRAM SFH 7074 v1.2 (2026-02-26) E062.3010.219-05
    Renesas_FCQFN-12_3x3mm_P0.65mm         Renesas DA7280 Rev 3.2 (CFR0011-120-00) Fig. 40 (no EP)
    Johanson_2450AT18D0100_3.2x1.6mm       Johanson 2450AT18D0100001E Rev 5.0 p.2-3
"""
import pathlib
import kicadgen as kg
import sym_band_d
from fp_misc import _rect, _prop

Q = kg.Q


def _fp(name, tag, descr, body, court, pads, pin1=None, ds="", body_off=(0, 0), paste=True, mask_margin=None, extra_pads=()):
    fp = ["footprint", Q(name), ["version", "20260206"], ["generator", Q("pcbnew")], ["generator_version", Q("10.0")],
          ["layer", Q("F.Cu")], ["descr", Q(descr)], ["tags", Q(tag)],
          _prop(tag, "Reference", "REF**", 0, -court[1] - 0.6, "F.SilkS"),
          _prop(tag, "Value", name, 0, court[1] + 0.6, "F.Fab"),
          _prop(tag, "Datasheet", ds, 0, 0, "F.Fab", True),
          _prop(tag, "Description", descr, 0, 0, "F.Fab", True),
          ["attr", "smd"]]
    bx, by = body_off
    for ln in _rect(tag + "body", body[0], body[1], "F.Fab", 0.1):
        s, e = ln[1], ln[2]
        s[1], s[2] = kg.f(float(s[1]) + bx), kg.f(float(s[2]) + by)
        e[1], e[2] = kg.f(float(e[1]) + bx), kg.f(float(e[2]) + by)
        fp.append(ln)
    fp += _rect(tag, court[0], court[1], "F.CrtYd", 0.05)
    if pin1:
        fp.append(["fp_circle", ["center", kg.f(pin1[0]), kg.f(pin1[1])], ["end", kg.f(pin1[0] + 0.08), kg.f(pin1[1])],
                   ["stroke", ["width", "0.16"], ["type", "solid"]], ["fill", "yes"], ["layer", Q("F.SilkS")],
                   ["uuid", Q(kg.uid("fp", tag, "pin1"))]])
    for i, p in enumerate(pads):
        if len(p) == 7:
            num, x, y, w, h, shape, layers = p
        else:
            num, x, y, w, h, shape = p
            layers = ["F.Cu", "F.Mask"] + (["F.Paste"] if paste else [])
        node = ["pad", Q(num), "smd", shape, ["at", kg.f(x), kg.f(y)], ["size", kg.f(w), kg.f(h)],
                ["layers"] + [Q(l) for l in layers]]
        if shape == "roundrect": node.append(["roundrect_rratio", "0.15"])
        if mask_margin is not None and "F.Mask" in layers:
            node.append(["solder_mask_margin", kg.f(mask_margin)])
        node.append(["uuid", Q(kg.uid("fp", tag, "pad", i))])
        fp.append(node)
    for j, ep in enumerate(extra_pads):
        num, x, y, w, h, shape, layers = ep
        node = ["pad", Q(num), "smd", shape, ["at", kg.f(x), kg.f(y)], ["size", kg.f(w), kg.f(h)],
                ["layers"] + [Q(l) for l in layers]]
        if shape == "roundrect": node.append(["roundrect_rratio", "0.15"])
        node.append(["uuid", Q(kg.uid("fp", tag, "xpad", j))])
        fp.append(node)
    fp.append(["embedded_fonts", "no"])
    return fp


def _grid(balls, pitch_x, pitch_y, ncol, nrow, d):
    rows = "ABCDEFGHJ"
    cx, cy = (ncol + 1) / 2, (nrow - 1) / 2
    out = []
    for b in balls:
        r, c = rows.index(b[0]), int(b[1:])
        out.append((b, (c - cx) * pitch_x, (r - cy) * pitch_y, d, d, "circle"))
    return out


def as7058_wlcsp42():
    pads = _grid(sym_band_d.AS_BALLS, 0.4, 0.4, 6, 7, 0.20)
    # 0.20 mm NSMD Cu pad + 0.035 mm mask margin -> 0.27 mm mask opening (0.13 mm dam on 0.40 mm pitch,
    # also clears 0.25 mm POFV via pads by 0.01 mm all around). Body/courtyard sized for post-dicing 2.545 x 2.815 mm die.
    return _fp("ams_WLCSP-42_2.77x2.50mm_P0.4mm", "as7058 wlcsp42",
               "ams OSRAM AS7058A WLCSP-42, 2.545 x 2.815 mm diced, 0.4 mm pitch, 0.57 mm tall (DS001077 Fig. 66)",
               (1.275, 1.41), (1.55, 1.70), pads, pin1=(-1.45, -1.60), mask_margin=0.035,
               ds="https://look.ams-osram.com/m/6b2e246fe55145c1/original/AS7058-IC-for-PPG-ECG-and-body-impedance-measurement.pdf")


def tmp119_ybg():
    pads = _grid(["A1", "A2", "B1", "B2", "C1", "C2"], 0.4, 0.4, 2, 3, 0.23)
    return _fp("TI_DSBGA-6_YBG_1.49x0.95mm_P0.4mm", "tmp119 dsbga ybg",
               "TI DSBGA-6 YBG0006, 0.95 x 1.488 mm, 0.4 mm pitch, 0.525 mm max (TMP119)",
               (0.475, 0.744), (0.7, 0.95), pads, pin1=(-0.6, -0.85),
               ds="https://www.ti.com/lit/ds/symlink/tmp119.pdf")


def adxl367_lga12():
    sx, ty, pw, ph = 0.86, 0.91, 0.39, 0.33
    pads = [(str(n), -sx, y, pw, ph, "roundrect") for n, y in zip("1234", (-0.75, -0.25, 0.25, 0.75))]
    pads += [(n, sx, y, pw, ph, "roundrect") for n, y in (("10", -0.75), ("9", -0.25), ("8", 0.25), ("7", 0.75))]
    pads += [("12", -0.25, -ty, ph, pw, "roundrect"), ("11", 0.25, -ty, ph, pw, "roundrect"),
             ("5", -0.25, ty, ph, pw, "roundrect"), ("6", 0.25, ty, ph, pw, "roundrect")]
    return _fp("ADI_LGA-12_2.2x2.3mm_CC-12-4", "adxl367 lga cc-12-4",
               "ADI CC-12-4 LGA-12, 2.2 x 2.3 x 0.97 mm max (ADXL367); land pattern per ADI Fig. 64",
               (1.1, 1.15), (1.35, 1.4), pads, pin1=(-1.3, -1.3),
               ds="https://www.analog.com/media/en/technical-documentation/data-sheets/adxl367.pdf")


def plea67():
    pads = [("1", -0.445, 0, 0.31, 0.32, "roundrect"), ("2", 0.445, 0, 0.31, 0.32, "roundrect")]
    return _fp("TDK_PLEA67_1006Metric", "inductor tdk plea67 1006",
               "TDK PLEA67 1.0 x 0.6 x 0.8 mm power inductor (nRF54L15 DC/DC)",
               (0.5, 0.3), (0.85, 0.5), pads, ds="https://product.tdk.com/")


def cx1612():
    x, y = 0.575, 0.425
    pads = [(n, a, b, 0.65, 0.55, "roundrect") for n, a, b in (("1", -x, y), ("2", x, y), ("3", x, -y), ("4", -x, -y))]
    return _fp("Kyocera_CX1612_4Pin_1.6x1.2mm", "crystal 32mhz kyocera cx1612",
               "Kyocera CX1612DB 1.6 x 1.2 x 0.35 mm 4-pad crystal; 1/3 = crystal, 2/4 = GND",
               (0.8, 0.6), (1.15, 0.95), pads, pin1=(-1.05, 0.85), ds="https://ele.kyocera.com/")


def fc1610bn():
    pads = [("1", -0.55, 0, 0.5, 1.0, "roundrect"), ("2", 0.55, 0, 0.5, 1.0, "roundrect")]
    return _fp("Epson_FC1610BN_1.6x1.0mm", "crystal 32.768khz abs05 fc1610bn",
               "Abracon ABS05 / Epson FC1610BN 32.768 kHz tuning-fork crystal, 1.6 x 1.0 x 0.5 mm",
               (0.8, 0.5), (1.05, 0.75), pads, ds="https://abracon.com/Resonators/ABS05.pdf")


def lscnd1608():
    pads = [("1", -0.6, 0, 0.6, 1.0, "roundrect"), ("2", 0.6, 0, 0.6, 1.0, "roundrect")]
    return _fp("TaiyoYuden_LSCND1608_1608Metric", "inductor taiyo yuden lscnd1608",
               "Taiyo Yuden LSCND1608 1.6 x 0.8 x 0.8 mm power inductor (manufacturer land pattern)",
               (0.8, 0.4), (1.15, 0.75), pads, ds="https://ds.yuden.co.jp/")


def cell_tabs():
    pads = [("1", -1.5, 0, 1.5, 2.5, "roundrect"), ("2", 1.5, 0, 1.5, 2.5, "roundrect")]
    return _fp("Cell_Tab_Pads_2x1.5x2.5mm_P3.0mm", "battery cell tab pads",
               "Two 1.5 x 2.5 mm solder pads at 3.0 mm for LiPo cell leads; pad 1 = +",
               (2.25, 1.25), (2.5, 1.5), pads, pin1=(-2.6, -1.6), paste=False)


def electrode_contact():
    return _fp("Band_Electrode_Contact_2x2mm", "electrode contact ecg eda",
               "ENIG contact pad (2.0 x 2.0 mm) for top-bezel touch electrode E3; no paste",
               (1.0, 1.0), (1.25, 1.25), [("1", 0, 0, 2.0, 2.0, "roundrect")], paste=False)


def harwin_s7241():
    pads = [
        ("1", -0.975, 0.0, 0.55, 1.50, "roundrect"),
        ("1", 0.450, 0.0, 1.70, 1.50, "roundrect"),
    ]
    # Hand-soldered during enclosure assembly -> paste=False keeps ENIG pads flat after SMT reflow
    return _fp("Harwin_S7241-45R_Spring_3.0x1.5mm", "harwin spring s7241",
               "Harwin S7241-45R SMT spring contact, working height 1.00 mm (0.70-1.30 mm), 3.0x1.5 mm; no paste",
               (1.50, 0.75), (1.75, 1.00), pads, paste=False, ds="https://cdn.harwin.com/pdfs/S7241-45R.pdf")


def sfh7074():
    # Verified vs ams OSRAM SFH 7074 Datasheet v1.2 (2026-02-26) p.22 (C67062-A0385-A1-04)
    # & p.24 Recommended Solder Pad (E062.3010.219-05):
    #   Body: 12.00 x 4.10 x 0.80 mm; 10 pads 1.50 x 1.32 mm, X-pitch 2.44 mm (4x2.44=9.76),
    #   Y-pitch 2.32 mm (gap 1.00 mm, total 11.26 x 3.64 mm).
    #   Top view on PCB (PD1 left, PD3 right): pins 1-5 on bottom row (Y=+1.16) left-to-right,
    #   pins 6-10 on top row (Y=-1.16) right-to-left (CCW from Pin 1 at bottom-left).
    xs = (-4.88, -2.44, 0.0, 2.44, 4.88)
    pads = [(str(i + 1), xs[i], 1.16, 1.50, 1.32, "roundrect") for i in range(5)]
    pads += [(str(10 - i), xs[i], -1.16, 1.50, 1.32, "roundrect") for i in range(5)]
    return _fp("ams_SFH7074_12.0x4.1mm", "sfh7074 biofy optical",
               "ams OSRAM SFH 7074 BIOFY optical module 12.0x4.1x0.8 mm, 10 pads 1.50x1.32 mm (v1.2 E062.3010.219-05, MSL 4)",
               (6.00, 2.05), (6.30, 2.35), pads, pin1=(-5.60, 1.95),
               ds="https://look.ams-osram.com/m/19bbfcad1aed2045/original/SFH-7074.pdf")


def da7280_fcqfn12():
    # Verified vs Renesas DA7280 Rev 3.2 (CFR0011-120-00) Fig. 40: 3.00x3.00x0.84 mm max,
    # 12 perimeter pads (no center exposed pad), e=0.65 mm, b=0.30 nom, b1=0.50 nom at pkg edge.
    # IPC-7351B lands: 0.80x0.35 mm centered at +/-1.35 mm (0.25 mm toe, 0.05 mm heel).
    p, d = 0.65, 1.35
    pads = []
    for i, y in enumerate((-p, 0.0, p)): pads.append((str(1 + i), -d, y, 0.80, 0.35, "roundrect"))
    for i, x in enumerate((-p, 0.0, p)): pads.append((str(4 + i), x, d, 0.35, 0.80, "roundrect"))
    for i, y in enumerate((p, 0.0, -p)): pads.append((str(7 + i), d, y, 0.80, 0.35, "roundrect"))
    for i, x in enumerate((p, 0.0, -p)): pads.append((str(10 + i), x, -d, 0.35, 0.80, "roundrect"))
    return _fp("Renesas_FCQFN-12_3x3mm_P0.65mm", "da7280 fcqfn12",
               "Renesas DA7280-00FV2 12-pin FCQFN 3.0x3.0x0.84 mm max, 0.65 mm pitch, no EP (CFR0011-120-00 Rev 3.2 Fig. 40)",
               (1.50, 1.50), (2.00, 2.00), pads, pin1=(-1.85, -1.25),
               ds="https://www.renesas.com/en/document/dst/da7280-datasheet")


def ant_2450at18d():
    # Verified vs Johanson Technology 2450AT18D0100001E Rev 5.0 Pages 2-3:
    # Body 3.20x1.60x1.20 mm; exact land pattern: 4 pads 1.00x0.60 mm, 2.0 mm X-gap, 0.7 mm Y-gap
    # -> centers at (+/-1.50, +/-0.65 mm). Pin 1 FEED top-left, Pin 4 GND bottom-left, Pin 2/3 GND right.
    pads = [
        ("1", -1.50, -0.65, 1.00, 0.60, "roundrect"),
        ("2",  1.50, -0.65, 1.00, 0.60, "roundrect"),
        ("3",  1.50,  0.65, 1.00, 0.60, "roundrect"),
        ("4", -1.50,  0.65, 1.00, 0.60, "roundrect"),
    ]
    return _fp("Johanson_2450AT18D0100_3.2x1.6mm", "2450at18d0100 antenna",
               "Johanson 2450AT18D0100001E 2.4 GHz chip antenna, 3.2x1.6x1.2 mm, 4.0x6.0 mm keepout (Rev 5.0 p.3)",
               (1.60, 0.80), (2.25, 1.20), pads, pin1=(-1.85, -1.15),
               ds="https://www.johansontechnology.com/datasheets/2450AT18D0100/2450AT18D0100.pdf")


def lra_solder_pads():
    pads = [("1", -1.25, 0.0, 1.50, 2.00, "roundrect"), ("2", 1.25, 0.0, 1.50, 2.00, "roundrect")]
    return _fp("LRA_Pads_2x1.5x2.0mm_P2.5mm", "lra haptic pads",
               "Two solder pads (1.5x2.0 mm, 2.5 mm pitch) for LRA flex tail or wire leads (OUTP / OUTN)",
               (2.2, 1.2), (2.5, 1.5), pads, pin1=(-2.1, -1.1), paste=False)


def ti_ybh0006_dsbga6():
    # Verified vs TI SLVSGS9G (Rev Oct 2025) pp. 35-37 YBH0006-C03 Drawing 4229189/A:
    # Body 0.900 max (X) x 1.288 max (Y) x 0.40 max (Z); 2 cols x 3 rows @ 0.40 mm pitch.
    # 0.20 mm NSMD circular Cu pads + 0.035 mm mask margin (0.13 mm solder-mask dam on 0.40 mm pitch).
    pads = _grid(["A1", "A2", "B1", "B2", "C1", "C2"], 0.4, 0.4, 2, 3, 0.20)
    return _fp("TI_DSBGA-6_YBH_1.29x0.90mm_P0.4mm", "tps612994 dsbga ybh0006",
               "TI DSBGA-6 YBH0006-C03, 0.90x1.29x0.40 mm max, 0.4 mm pitch (TPS612994YBHR SLVSGS9G pp. 35-37)",
               (0.45, 0.644), (0.70, 0.90), pads, pin1=(-0.60, -0.80), mask_margin=0.035,
               ds="https://www.ti.com/lit/ds/symlink/tps61299.pdf")


def ti_dlc0008b_vson8():
    # Verified vs TI SLVSDV6C (Rev Nov 2019) pp. 29-31 DLC0008B Drawing 4224310/A:
    # Body 1.50 (X) x 2.00 (Y) x 1.00 max (Z), no EP; 8 pads 0.60 x 0.25 mm @ x=+/-0.65, y=0.50 pitch.
    # Left (1..4): EN, FB, AGND, NC; Right (8..5): PG, VIN, SW, PGND.
    ys = (-0.75, -0.25, 0.25, 0.75)
    pads = [(str(i + 1), -0.65, ys[i], 0.60, 0.25, "roundrect") for i in range(4)]
    pads += [(str(8 - i), 0.65, ys[i], 0.60, 0.25, "roundrect") for i in range(4)]
    return _fp("Texas_DLC0008B_VSON-HR-8_2.0x1.5mm_P0.5mm", "tps62821 dlc0008b vson8",
               "TI DLC0008B VSON-HR-8, 1.5x2.0x1.0 mm max, 0.50 mm pitch, no EP (TPS62821DLCR SLVSDV6C pp. 29-31)",
               (0.75, 1.00), (1.20, 1.25), pads, pin1=(-1.10, -1.05), mask_margin=0.05,
               ds="https://www.ti.com/lit/ds/symlink/tps62821.pdf")


def adi_dfn10_dd():
    # Verified vs ADI LTC4368 Rev. C pp. 2 & 20 (LTC DWG # 05-08-1699 Rev C):
    # Body 3.00 x 3.00 x 0.75 mm; TOP VIEW pins 1-5 on left, 6-10 on right, 0.50 mm pitch.
    # Outer span 3.55 mm, inner span 2.15 mm -> 0.70 x 0.25 mm pads @ x=+/-1.425 mm.
    # Exposed pad (pin 11): 1.65 (X) x 2.38 (Y) mm centered at (0,0) with 2x2 split paste (~58% coverage).
    CM = ["F.Cu", "F.Mask"]
    CMP = ["F.Cu", "F.Mask", "F.Paste"]
    P_ONLY = ["F.Paste"]
    ys = (-1.00, -0.50, 0.00, 0.50, 1.00)
    pads = [(str(i + 1), -1.425, ys[i], 0.70, 0.25, "roundrect", CMP) for i in range(5)]
    pads += [(str(10 - i), 1.425, ys[i], 0.70, 0.25, "roundrect", CMP) for i in range(5)]
    pads.append(("11", 0.0, 0.0, 1.65, 2.38, "roundrect", CM))
    extra_paste = [
        ("", sx, sy, 0.65, 0.90, "roundrect", P_ONLY)
        for sx in (-0.42, 0.42) for sy in (-0.58, 0.58)
    ]
    return _fp("ADI_DFN-10-1EP_3x3mm_P0.5mm_DD10", "ltc4368 dfn10 dd10",
               "ADI DD 10-Lead 3.0x3.0x0.75 mm Plastic DFN, 0.50 mm pitch, 1.65x2.38 mm EP (LTC4368 Rev C p. 20)",
               (1.50, 1.50), (2.05, 1.80), pads, pin1=(-1.90, -1.45), mask_margin=0.05,
               extra_pads=extra_paste, ds="https://www.analog.com/media/en/technical-documentation/data-sheets/ltc4368.pdf")


def vishay_powerpak_1212_8w_dual():
    # Verified vs Vishay SQS966ENW Doc 75966 p.1 & Doc 72598 Rev 01-Sep-2020 (For BW package, p.10):
    # Body 3.30 x 3.30 x 1.07 mm max (mold 3.05 x 3.05 mm).
    # TOP VIEW: Bottom row y=+1.335 (1 S1, 2 G1, 3 S2, 4 G2) @ x=-0.975, -0.325, +0.325, +0.975 (0.35x0.76 mm).
    # Top drain pads (gap 0.19 mm at x=+/-0.095): D1 (pins 8, 7) on LEFT, D2 (pins 6, 5) on RIGHT:
    #   Main drain body: 1.01 x 1.40 mm @ x=+/-0.600, y=-0.415 (spans y=-1.115..+0.285).
    #   BW wettable flank side tab: 0.50 x 0.43 mm @ x=+/-1.355, y=-0.020 (spans x=+/-1.105..+/-1.605, y=-0.235..+0.195).
    #   Top drain fingers (0.40 x 0.60 mm @ y=-1.415): 8 (-0.975), 7 (-0.325), 6 (+0.325), 5 (+0.975).
    CM = ["F.Cu", "F.Mask"]
    CMP = ["F.Cu", "F.Mask", "F.Paste"]
    P_ONLY = ["F.Paste"]
    xs = (-0.975, -0.325, 0.325, 0.975)
    pads = [
        # Bottom row source/gate leads (1=S1, 2=G1, 3=S2, 4=G2)
        ("1", xs[0], 1.335, 0.35, 0.76, "roundrect", CMP),
        ("2", xs[1], 1.335, 0.35, 0.76, "roundrect", CMP),
        ("3", xs[2], 1.335, 0.35, 0.76, "roundrect", CMP),
        ("4", xs[3], 1.335, 0.35, 0.76, "roundrect", CMP),
        # Left drain D1 (pins 8 & 7)
        ("8", -0.600, -0.415, 1.01, 1.40, "rect", CM),
        ("8", -1.355, -0.020, 0.50, 0.43, "rect", CM),
        ("8", xs[0],  -1.415, 0.40, 0.60, "roundrect", CMP),
        ("7", xs[1],  -1.415, 0.40, 0.60, "roundrect", CMP),
        # Right drain D2 (pins 6 & 5)
        ("5",  0.600, -0.415, 1.01, 1.40, "rect", CM),
        ("5",  1.355, -0.020, 0.50, 0.43, "rect", CM),
        ("6", xs[2],  -1.415, 0.40, 0.60, "roundrect", CMP),
        ("5", xs[3],  -1.415, 0.40, 0.60, "roundrect", CMP),
    ]
    # Split ~65% paste on large D1 & D2 drain blocks + side tabs
    extra_paste = [
        ("", -0.600, -0.76, 0.84, 0.54, "roundrect", P_ONLY),
        ("", -0.600, -0.06, 0.84, 0.54, "roundrect", P_ONLY),
        ("", -1.355, -0.02, 0.40, 0.34, "roundrect", P_ONLY),
        ("",  0.600, -0.76, 0.84, 0.54, "roundrect", P_ONLY),
        ("",  0.600, -0.06, 0.84, 0.54, "roundrect", P_ONLY),
        ("",  1.355, -0.02, 0.40, 0.34, "roundrect", P_ONLY),
    ]
    return _fp("Vishay_PowerPAK_1212-8W_Dual", "sqs966enw powerpak 1212 dual",
               "Vishay PowerPAK 1212-8W Dual (BW), 3.3x3.3x1.07 mm (SQS966ENW Doc 75966 & Doc 72598)",
               (1.65, 1.65), (1.90, 2.00), pads, pin1=(-1.40, 1.65), mask_margin=0.04,
               extra_pads=extra_paste, ds="https://www.vishay.com/docs/75966/sqs966enw.pdf")


def tdk_tfm201610alm():
    # Verified vs TDK TFM201610ALM datasheet (20231123) p. 3:
    # Body 2.00 x 1.60 x 1.00 mm max; land pattern: two 0.60 x 1.60 mm pads with 1.20 mm gap -> centers at +/-0.90 mm.
    pads = [("1", -0.90, 0.0, 0.60, 1.60, "roundrect"), ("2", 0.90, 0.0, 0.60, 1.60, "roundrect")]
    return _fp("TDK_TFM201610ALM_2.0x1.6mm", "inductor tdk tfm201610alm 2016",
               "TDK TFM201610ALM 2.0x1.6x1.0 mm power inductor, manufacturer land pattern (p. 3)",
               (1.00, 0.80), (1.45, 1.05), pads,
               ds="https://product.tdk.com/system/files/dam/doc/product/inductor/inductor/smd/catalog/inductor_commercial_power_tfm201610alm_en.pdf")


def bourns_sod323_bidir():
    # Verified vs Bourns CDSOD323-TxxC datasheet p. 2:
    # Body 1.75 x 1.30 mm (overall 2.70 x 1.45 x 1.14 mm max); bidirectional (no cathode band).
    # Recommended footprint: L=0.80 mm, S=1.40 mm, W=0.50 mm -> pad centers at +/-1.10 mm.
    pads = [("1", -1.10, 0.0, 0.80, 0.50, "roundrect"), ("2", 1.10, 0.0, 0.80, 0.50, "roundrect")]
    return _fp("Bourns_SOD-323_CDSOD323", "tvs bourns sod323 cdsod323",
               "Bourns CDSOD323-T15C bidirectional SOD-323 TVS, 2.70x1.45x1.14 mm max (p. 2 recommended footprint)",
               (1.35, 0.725), (1.75, 0.95), pads,
               ds="https://www.bourns.com/docs/Product-Datasheets/CDSOD323-TxxC.pdf")


def bourns_sf0603f():
    # Verified vs Bourns SinglFuse SF-0603F datasheet p. 2:
    # Body 1.60 x 0.80 x 0.45 mm; recommended pad layout: total 2.10 mm, gap 0.80 mm -> pads 0.65 x 0.90 mm @ +/-0.725 mm.
    pads = [("1", -0.725, 0.0, 0.65, 0.90, "roundrect"), ("2", 0.725, 0.0, 0.65, 0.90, "roundrect")]
    return _fp("Bourns_SF-0603F_0603", "fuse bourns sf0603f 0603",
               "Bourns SinglFuse SF-0603F 0603 fast-acting thin-film SMD fuse, 1.6x0.8x0.45 mm (p. 2 recommended pads)",
               (0.80, 0.40), (1.30, 0.70), pads,
               ds="https://www.bourns.com/products/circuit-protection/details/singlfusethinfilmchipfuses/sf0603fseries")


ALL = (
    as7058_wlcsp42, tmp119_ybg, ti_ybh0006_dsbga6, ti_dlc0008b_vson8,
    adi_dfn10_dd, vishay_powerpak_1212_8w_dual, tdk_tfm201610alm,
    bourns_sod323_bidir, bourns_sf0603f,
    adxl367_lga12, plea67, cx1612, fc1610bn, lscnd1608,
    cell_tabs, electrode_contact, harwin_s7241,
    sfh7074, da7280_fcqfn12, ant_2450at18d, lra_solder_pads,
)


def write(fp_dir: pathlib.Path):
    out = []
    for fn in ALL:
        tree = fn()
        p = fp_dir / f"{tree[1]}.kicad_mod"
        p.write_text(kg.dump(tree) + "\n")
        out.append(p.name)
    return out
