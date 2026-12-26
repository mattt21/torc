"""Project footprints for parts with no stock KiCad footprint (land patterns from the makers' recommended layouts).

  SW_CK_KMT0_3.4x2.6mm   C&K KMT0 series (KMT021 NGJ LHS), ITT/C&K datasheet "KMT0 Series" page B-8, recommended layout:
                         pads 0.65 x 0.7 mm at x = +/-1.475, y = +/-0.95 (outer 3.6 x 2.6, inner 2.3 x 1.2).
                         The two top pads are one contact, the two bottom pads the other -> pad numbers 1,1 / 2,2.
  LED_Kingbright_APTF1616 Kingbright APTF1616LSEEZGKQBKC datasheet (V.9B, 2025-03-19) recommended soldering pattern:
                         pads 0.85 x 0.5 mm at x = +/-0.875, y = +/-0.5 (overall 2.6 x 1.5, gaps 0.9 / 0.5).
                         Top view: 3 (green K) top-left, 4 (blue K) top-right, 2 (red K) bottom-left, 1 (common anode) bottom-right.
"""
import pathlib
import kicadgen as kg
Q = kg.Q

def _line(tag, x1, y1, x2, y2, layer, w):
    return ["fp_line", ["start", kg.f(x1), kg.f(y1)], ["end", kg.f(x2), kg.f(y2)],
            ["stroke", ["width", kg.f(w)], ["type", "solid"]], ["layer", Q(layer)],
            ["uuid", Q(kg.uid("fp", tag, layer, x1, y1, x2, y2))]]

def _rect(tag, hx, hy, layer, w):
    return [_line(tag, a, b, c, d, layer, w) for (a, b, c, d) in
            ((-hx, -hy, hx, -hy), (hx, -hy, hx, hy), (hx, hy, -hx, hy), (-hx, hy, -hx, -hy))]

def _prop(tag, k, v, x, y, layer, hide=False):
    p = ["property", Q(k), Q(v), ["at", kg.f(x), kg.f(y), "0"], ["layer", Q(layer)]]
    if hide: p.append(["hide", "yes"])
    return p + [["uuid", Q(kg.uid("fp", tag, "prop", k))], ["effects", ["font", ["size", "0.8", "0.8"], ["thickness", "0.12"]]]]

def _fp(name, tag, descr, body, court, pads, pin1=None, ds=""):
    fp = ["footprint", Q(name), ["version", "20260206"], ["generator", Q("pcbnew")], ["generator_version", Q("10.0")],
          ["layer", Q("F.Cu")], ["descr", Q(descr)], ["tags", Q(tag)],
          _prop(tag, "Reference", "REF**", 0, -court[1] - 0.9, "F.SilkS"), _prop(tag, "Value", name, 0, court[1] + 0.9, "F.Fab"),
          _prop(tag, "Datasheet", ds, 0, 0, "F.Fab", True), _prop(tag, "Description", descr, 0, 0, "F.Fab", True),
          ["attr", "smd"]]
    fp += _rect(tag, body[0], body[1], "F.Fab", 0.1) + _rect(tag, court[0], court[1], "F.CrtYd", 0.05)
    if pin1:
        fp.append(["fp_circle", ["center", kg.f(pin1[0]), kg.f(pin1[1])], ["end", kg.f(pin1[0] + 0.12), kg.f(pin1[1])],
                   ["stroke", ["width", "0.24"], ["type", "solid"]], ["fill", "yes"], ["layer", Q("F.SilkS")],
                   ["uuid", Q(kg.uid("fp", tag, "pin1"))]])
    for i, (num, x, y, w, h) in enumerate(pads):
        fp.append(["pad", Q(num), "smd", "roundrect", ["at", kg.f(x), kg.f(y)], ["size", kg.f(w), kg.f(h)],
                   ["layers", Q("F.Cu"), Q("F.Mask"), Q("F.Paste")], ["roundrect_rratio", "0.2"],
                   ["uuid", Q(kg.uid("fp", tag, "pad", i))]])
    fp.append(["embedded_fonts", "no"])
    return fp

def kmt0():
    pads = [("1", -1.475, -0.95, 0.65, 0.7), ("1", 1.475, -0.95, 0.65, 0.7),
            ("2", -1.475, 0.95, 0.65, 0.7), ("2", 1.475, 0.95, 0.65, 0.7)]
    return _fp("SW_CK_KMT0_3.4x2.6mm", "kmt0", "C&K KMT0 nano tact switch, IP68, 3.4x2.6 mm, 0.65 mm tall; C&K recommended layout",
               (1.7, 1.3), (2.05, 1.55), pads, ds="https://www.ckswitches.com/")

def aptf1616():
    pads = [("1", 0.875, 0.5, 0.85, 0.5), ("2", -0.875, 0.5, 0.85, 0.5),
            ("3", -0.875, -0.5, 0.85, 0.5), ("4", 0.875, -0.5, 0.85, 0.5)]
    return _fp("LED_Kingbright_APTF1616", "aptf1616", "Kingbright APTF1616 1.6x1.6 mm RGB LED, common anode pin 1; maker's soldering pattern",
               (0.8, 0.8), (1.55, 1.0), pads, pin1=(1.55, 1.15),
               ds="https://www.kingbrightusa.com/images/catalog/SPEC/APTF1616LSEEZGKQBKC.pdf")

def write(pretty_dir):
    out = []
    for fn in (kmt0, aptf1616):
        fp = fn()
        path = pathlib.Path(pretty_dir) / f"{fp[1]}.kicad_mod"
        path.write_text(kg.dump(fp) + "\n"); out.append(path)
    return out
