"""Build the band's KiCad symbol and footprint library.

Usage: python3 hardware/tools/gen_lib.py   -> hardware/lib/band-d/healthkit-band-d.kicad_sym + .pretty/
"""
import pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).parent))
import kicadgen as kg

LIBROOT = pathlib.Path(__file__).resolve().parents[1] / "lib"
BAND_D_SYM = LIBROOT / "band-d" / "healthkit-band-d.kicad_sym"
BAND_D_FP = LIBROOT / "band-d" / "healthkit-band-d.pretty"

BAND_D_RAILS = {
    "+VSYS": "System rail from nPM1300 VSYS (3.0-4.2 V on battery, 200 mA discharge cap; up to 5.5 V on USB)",
    "VBAT": "Single LiPo pack 3.0-4.2 V (Renata ICP501421PS-01 115 mAh, 4.28 V PCM OVP)",
    "+1V8": "1.830 V centered digital rail (U11 TPS62821DLCR, 205k/100k 0.1%, 1.809-1.851 V DC in 1.750-1.950 V window)",
    "+1V8A": "1.8 V low-noise AFE analog rail (U7 TPS7A2018P from +VSYS, enabled by AVDD_EN on P0.02)",
    "+VLED": "4.5 V boosted PPG LED supply (U9 TPS612994YBHR 100 mA input-limited boost from +VSYS, enabled by VLED_EN on P0.04)",
    "+VSTORE": "1.830 V power-gated SPI NAND rail (nPM1300 LDSW2 from +1V8, active discharge enabled)",
}


def rail(name, desc):
    sym = kg.flat_symbol(kg.KICAD_SYMBOLS / "power.kicad_sym", "+3.3V")
    def walk(n):
        for i, c in enumerate(n):
            if isinstance(c, list): walk(c)
            elif isinstance(c, kg.Q) and c.startswith("+3.3V"): n[i] = kg.Q(name + c[len("+3.3V"):])
    walk(sym)
    for p in kg.find(sym, "property"):
        if p[1] == "Description": p[2] = kg.Q(f"Power symbol: {desc}")
    return sym


def build(path, rails, extra=()):
    syms = [rail(n, d) for n, d in rails.items()] + list(extra)
    tree = ["kicad_symbol_lib", ["version", "20251024"], ["generator", kg.Q("kicad_symbol_editor")],
            ["generator_version", kg.Q("10.0")]] + syms
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(kg.dump(tree) + "\n")
    kg._libcache.pop(str(path), None)
    return path


def build_band_d():
    import sym_band_d, fp_band_d
    BAND_D_FP.mkdir(parents=True, exist_ok=True)
    return [build(BAND_D_SYM, BAND_D_RAILS, sym_band_d.all_symbols()), fp_band_d.write(BAND_D_FP)]


if __name__ == "__main__":
    for p in build_band_d(): print(p)
