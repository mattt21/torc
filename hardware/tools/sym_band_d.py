"""Band Rev D (EVT0) self-contained KiCad symbol library (zero legacy ring/band-a/b/c imports).

Pin tables (all verified directly from official manufacturer PDFs):
  nRF54L15_QFN48    Nordic nRF54L15 datasheet (QFN48 QFAA, 49 = die pad VSS)
  nPM1300_QFN32     Nordic nPM1300 PS v1.3 (QFN32, 33 = EP AVSS; Fig. 63 unused BUCKs)
  TPS62821_DLC      TI SLVSDV6C p.3 DLC0008B VSON-HR-8 (1 EN, 2 FB, 3 AGND, 4 NC, 5 PGND, 6 SW, 7 VIN, 8 PG)
  TPS61299_YBH      TI SLVSGS9G p.4 Table 5-1 YBH0006 DSBGA-6 (A1 VIN, B1 SW, C1 EN, C2 VSEL, B2 VOUT, A2 GND)
  AS7058            ams OSRAM DS001077 v2-00 Table 2 + Figure 2 (WLCSP-42)
  TPS7A20_DQN       TI SBVS338H X2SON-4 (1 OUT, 2 GND, 3 EN, 4 IN, 5 PAD)
  SFH7074           ams OSRAM SFH 7074 BIOFY 10-pad module (1 PD1_K, 2 G_K, 3 R_K, 4 PD2_A, 5 PD3_K, 6 PD3_A, 7 PD2_K, 8 IR_K, 9 A, 10 PD1_A)
  TMP119_YBG        TI SNIS236 Table 5-1 (DSBGA-6 YBG)
  ADXL367           ADI ADXL367 Rev. 0 Table 9 / Figure 19 (LGA-12)
  DA7280_QFN12      Renesas DA7280-00FV2 FCQFN-12 3x3 mm (CFR0011-120-00 Rev 3.2 Table 2, no EP)
  W25N01JW          Winbond W25N02JWZEIF 2 Gbit 1.8 V SPI SLC NAND, WSON-8 8x6 mm (1 /CS, 2 DO, 3 /WP, 4 GND, 5 DI, 6 CLK, 7 /HOLD, 8 VCC, 9 EP)
  2450AT18D0100     Johanson 2450AT18D0100001E (1 FEED, 2 GND, 3 GND, 4 GND)
  Q_NMOS_GSD_SOT23  Diodes DMN6075S-7 60 V N-MOSFET, SOT-23 (DS37023 Rev 7-2: 1 G, 2 S, 3 D)
  LTC4368_DD10      ADI LTC4368 Rev. C p.2 DD-10 3x3 mm DFN (1 VIN, 2 UV, 3 OV, 4 RETRY, 5 GND, 6 SHDN, 7 /FAULT, 8 VOUT, 9 SENSE, 10 GATE, 11 EP)
  SQS966ENW_Dual    Vishay SQS966ENW Doc 75966 p.1 PowerPAK 1212-8W Dual (1 S1, 2 G1, 3 S2, 4 G2, 5/6 D2, 7/8 D1)
"""
import kicadgen as kg
Q = kg.Q

P, PI, PO, I, O, B, OD, NC = "passive", "power_in", "power_out", "input", "output", "bidirectional", "open_collector", "no_connect"


def _font():
    return ["effects", ["font", ["size", "1.27", "1.27"]]]


def _pin(num, name, etype, x, y, ang, length=5.08):
    return ["pin", etype, "line", ["at", kg.f(x), kg.f(y), str(ang)], ["length", kg.f(length)],
            ["name", Q(name), _font()], ["number", Q(num), _font()]]


def _prop(k, v, x, y, hide=False, justify=None):
    e = _font()
    if justify: e.append(["justify", justify])
    if hide: e.append(["hide", "yes"])
    return ["property", Q(k), Q(v), ["at", kg.f(x), kg.f(y), "0"], e]


def ic(name, left, right, top=(), bottom=(), half_w=10.16, desc="", fp="", ds="", mpn="", mfr="", value=None):
    rows = max(len(left), len(right))
    first_y = 2.54 * ((rows - 1) // 2)
    last_y = first_y - 2.54 * (rows - 1)
    top_y = first_y + (7.62 if top else 2.54)
    bot_y = last_y - (7.62 if bottom else 2.54)
    pins = []
    for side, x, ang in ((left, -half_w - 5.08, 0), (right, half_w + 5.08, 180)):
        y = first_y
        for e in side:
            if e: pins.append(_pin(e[0], e[1], e[2], x, y, ang))
            y -= 2.54
    for n, nm, t, x in top:
        pins.append(_pin(n, nm, t, x, top_y + 5.08, 270))
    for n, nm, t, x in bottom:
        pins.append(_pin(n, nm, t, x, bot_y - 5.08, 90))
    return ["symbol", Q(name), ["pin_names", ["offset", "1.016"]], ["exclude_from_sim", "no"],
            ["in_bom", "yes"], ["on_board", "yes"],
            _prop("Reference", "U", -half_w, top_y + 1.27, justify="left"),
            _prop("Value", value or name, half_w, top_y + 1.27, justify="right"),
            _prop("Footprint", fp, 0, bot_y - 8.89, True),
            _prop("Datasheet", ds, 0, bot_y - 11.43, True),
            _prop("Description", desc, 0, 0, True),
            _prop("MPN", mpn, 0, 0, True), _prop("Manufacturer", mfr, 0, 0, True),
            ["symbol", Q(name + "_0_1"),
             ["rectangle", ["start", kg.f(-half_w), kg.f(top_y)], ["end", kg.f(half_w), kg.f(bot_y)],
              ["stroke", ["width", "0.254"], ["type", "default"]], ["fill", ["type", "background"]]]],
            ["symbol", Q(name + "_1_1")] + pins,
            ["embedded_fonts", "no"]]


NRF_QFN = {
    "1": "P1.00/XL1", "2": "P1.01/XL2", "3": "P1.02/NFC1", "4": "P1.03/NFC2", "5": "P1.04", "6": "P1.05", "7": "P1.06",
    "8": "P1.07", "9": "P1.08", "10": "VDD", "11": "P2.00", "12": "P2.01", "13": "P2.02", "14": "P2.03", "15": "P2.04",
    "16": "P2.05", "17": "P2.06", "18": "P2.07", "19": "P2.08", "20": "P2.09", "21": "P2.10", "22": "VDD",
    "23": "P0.00", "24": "P0.01", "25": "SWDIO", "26": "SWDCLK", "27": "P0.02", "28": "P0.03", "29": "P0.04",
    "30": "~{RESET}", "31": "ANT", "32": "VSS_PA", "33": "DECRF", "34": "XC1", "35": "XC2", "36": "VDD",
    "37": "P1.09", "38": "P1.10", "39": "P1.11", "40": "P1.12", "41": "P1.13", "42": "P1.14", "43": "DECA",
    "44": "VSS", "45": "DECD", "46": "DCC", "47": "VDD", "48": "VDD", "49": "VSS",
}
assert len(NRF_QFN) == 49

AS_BALLS = {
    "A1": ("LED5", P), "A2": ("LED7", P), "A3": ("LED8", P), "A4": ("LED4", P), "A5": ("LED3", P), "A6": ("LED1", P),
    "B1": ("LED6", P), "B2": ("PGND2", PI), "B3": ("EXTCLK_SYNC", I), "B4": ("CSXN", I), "B5": ("PGND1", PI), "B6": ("LED2", P),
    "C1": ("VCSELA", P), "C2": ("VCSELS", PI), "C3": ("GPIO", B), "C4": ("MISO", O), "C5": ("SDA_MOSI", B), "C6": ("SCL", I),
    "D1": ("BIOZ3", P), "D2": ("BIOZ1", P), "D3": ("PD6", P), "D4": ("PD4", P), "D5": ("INT", O), "D6": ("DGND", PI),
    "E1": ("BIOZ4", P), "E2": ("BIOZ2", P), "E3": ("PD8", P), "E4": ("PD1", P), "E5": ("IOVDD", PI), "E6": ("DVDD", PI),
    "F1": ("AVDD2", PI), "F2": ("AGND2", PI), "F3": ("PD7", P), "F4": ("PD3", P), "F5": ("ECG_REF", P), "F6": ("ECG_INP", P),
    "G1": ("PDREF", P), "G2": ("PD5", P), "G3": ("PD2", P), "G4": ("AVDD1", PI), "G5": ("AGND1", PI), "G6": ("ECG_INN", P),
}
assert len(AS_BALLS) == 42


def nrf54l15_qfn48():
    by = {v: k for k, v in NRF_QFN.items() if v not in ("VDD", "VSS")}
    def e(nm, t=P): return (by[nm], nm, t)
    left = [(n, "VDD", PI) for n in ("10", "22", "36", "47", "48")] + \
           [None, e("DCC"), e("DECD"), e("DECA"), e("DECRF"), None, e("XC1"), e("XC2"), None, e("ANT"), None,
            e("~{RESET}", I), e("SWDIO", B), e("SWDCLK", I), None, ("44", "VSS", PI), ("49", "VSS", PI), e("VSS_PA", PI)]
    order = lambda s: (int(s[1]), int(s[3:5]))
    right, port = [], None
    for nm in sorted((v for v in NRF_QFN.values() if v.startswith("P")), key=order):
        if port is not None and nm[1] != port: right.append(None)
        port = nm[1]
        right.append((by[nm], nm, B))
    return ic("nRF54L15_QFN48", left, right, half_w=12.7,
              desc="Nordic nRF54L15 BLE SoC, 1.5 MB RRAM / 256 KB RAM, QFN48 6x6 mm, 0.4 mm pitch, 31 GPIOs",
              fp="Package_DFN_QFN:QFN-48-1EP_6x6mm_P0.4mm_EP4.6x4.6mm",
              ds="https://docs.nordicsemi.com/bundle/ps_nrf54l15/page/chapters/pin.html",
              mpn="nRF54L15-QFAA", mfr="Nordic Semiconductor", value="nRF54L15")


def npm1300_qfn32():
    left = [("21", "VBUS", PI), ("23", "CC1", P), ("24", "CC2", P), None, ("19", "VBAT", PI), ("18", "NTC", P), None,
            ("15", "SHPHLD", I), ("17", "VSET1", P), ("16", "VSET2", P), None, ("12", "VDDIO", PI), ("13", "SDA", B),
            ("14", "SCL", I), None, ("7", "GPIO0", B), ("8", "GPIO1", B), ("9", "GPIO2", B), ("10", "GPIO3", B), ("11", "GPIO4", B)]
    right = [("20", "VSYS", PO), ("4", "PVDD", PI), ("22", "VBUSOUT", P), None, ("3", "SW1", P), ("1", "VOUT1", P), None,
             ("5", "SW2", P), ("32", "VOUT2", P), None, ("28", "LSIN1/VINLDO1", PI), ("29", "LSOUT1/VOUTLDO1", P),
             ("30", "LSIN2/VINLDO2", PI), ("31", "LSOUT2/VOUTLDO2", PO), None, ("25", "LED0", OD), ("26", "LED1", OD), ("27", "LED2", OD)]
    bottom = [("2", "PVSS1", PI, -5.08), ("6", "PVSS2", PI, 0), ("33", "AVSS", PI, 5.08)]
    return ic("nPM1300_QFN32", left, right, bottom=bottom, half_w=15.24,
              desc="Nordic nPM1300 PMIC: 32-800 mA charger, 200 mA VSYS discharge cap, LDSW2 flash gate, fuel gauge, QFN32 5x5 mm",
              fp="Package_DFN_QFN:VQFN-32-1EP_5x5mm_P0.5mm_EP3.5x3.5mm",
              ds="https://docs.nordicsemi.com/bundle/ps_npm1300/page/keyfeatures_html5.html",
              mpn="nPM1300-QEAA-R7", mfr="Nordic Semiconductor", value="nPM1300")


def tps62821_dlc():
    # Verified vs TI SLVSDV6C (Rev Nov 2019) p.3 DLC0008B (VSON-HR-8 2.0x1.5 mm)
    left = [("7", "VIN", PI), ("1", "EN", I), ("2", "FB", I), ("4", "NC", NC)]
    right = [("6", "SW", P), ("8", "PG", OD), ("5", "PGND", PI), ("3", "AGND", PI)]
    return ic("TPS62821_DLC", left, right, half_w=8.89,
              desc="TI TPS62821DLCR 1 A +/-1% PWM step-down buck (4 uA Iq, 1.830 V centered digital rail), VSON-HR-8 2.0x1.5 mm",
              fp="healthkit:Texas_DLC0008B_VSON-HR-8_2.0x1.5mm_P0.5mm",
              ds="https://www.ti.com/lit/ds/symlink/tps62821.pdf",
              mpn="TPS62821DLCR", mfr="Texas Instruments", value="TPS62821")


def tps61299_ybh():
    # Verified vs TI SLVSGS9G (Rev Oct 2025) p.4 Table 5-1, YBH0006 (DSBGA-6 1.29x0.90 mm)
    left = [("A1", "VIN", PI), ("C1", "EN", I), ("C2", "VSEL", P)]
    right = [("B1", "SW", P), ("B2", "VOUT", PO), ("A2", "GND", PI)]
    return ic("TPS61299_YBH", left, right, half_w=8.89,
              desc="TI TPS612994YBHR 95 nA Iq boost converter, 100 mA avg input limit, true shutdown, VOUT=4.5 V fast (VSEL=14.7k 1%), DSBGA-6",
              fp="healthkit:TI_DSBGA-6_YBH_1.29x0.90mm_P0.4mm",
              ds="https://www.ti.com/lit/ds/symlink/tps61299.pdf",
              mpn="TPS612994YBHR", mfr="Texas Instruments", value="TPS612994")


def as7058():
    by = {v[0]: k for k, v in AS_BALLS.items()}
    def e(nm): return (by[nm], nm, AS_BALLS[by[nm]][1])
    left = [e(f"PD{i}") for i in range(1, 9)] + [e("PDREF"), None, e("ECG_INP"), e("ECG_INN"), e("ECG_REF"), None] + \
           [e(f"BIOZ{i}") for i in range(1, 5)]
    right = [e("CSXN"), e("SCL"), e("SDA_MOSI"), e("MISO"), e("INT"), e("GPIO"), e("EXTCLK_SYNC"), None] + \
            [e(f"LED{i}") for i in range(1, 9)] + [None, e("VCSELS"), e("VCSELA")]
    top = [("E6", "DVDD", PI, -7.62), ("E5", "IOVDD", PI, -5.08), ("G4", "AVDD1", PI, 5.08), ("F1", "AVDD2", PI, 7.62)]
    bottom = [("D6", "DGND", PI, -7.62), ("G5", "AGND1", PI, -2.54), ("F2", "AGND2", PI, 0),
              ("B5", "PGND1", PI, 5.08), ("B2", "PGND2", PI, 7.62)]
    return ic("AS7058", left, right, top=top, bottom=bottom, half_w=12.7,
              desc="ams OSRAM AS7058A PPG/ECG/BioZ/EDA AFE, 8 LED / 8 PD, SPI/I2C, WLCSP-42 2.77x2.50 mm",
              fp="healthkit:ams_WLCSP-42_2.77x2.50mm_P0.4mm",
              ds="https://look.ams-osram.com/m/6b2e246fe55145c1/original/AS7058-IC-for-PPG-ECG-and-body-impedance-measurement.pdf",
              mpn="AS7058A-BWLM", mfr="ams OSRAM", value="AS7058A")


def ldo_1v8():
    return ic("TPS7A20_DQN", [("4", "IN", PI), ("3", "EN", I)], [("1", "OUT", PO), ("2", "GND", PI), ("5", "PAD", P)], half_w=7.62,
              desc="TI TPS7A2018P 1.8 V 300 mA low-noise LDO (95 dB PSRR @ 1 kHz, Iq 6.5 uA), X2SON-4 1x1 mm",
              fp="Package_SON:Texas_X2SON-4_1x1mm_P0.65mm",
              ds="https://www.ti.com/lit/ds/symlink/tps7a20.pdf",
              mpn="TPS7A2018PDQNR", mfr="Texas Instruments", value="TPS7A2018P")


def sfh7074():
    # Verified vs ams OSRAM SFH 7074 Datasheet v1.2 (2026-02-26) p.23 Pin Description
    left = [("9", "LED_A", P), None, ("2", "K_GREEN", P), ("3", "K_RED", P), ("8", "K_IR", P)]
    right = [("1", "PD1_K", P), ("10", "PD1_A", P), None, ("7", "PD2_K", P), ("4", "PD2_A", P), None,
             ("5", "PD3_K", P), ("6", "PD3_A", P)]
    return ic("SFH7074", left, right, half_w=10.16,
              desc="ams OSRAM SFH 7074 BIOFY optical module: G/R/IR + 2x IR-cut PD (PD1/PD2) + broadband PD3 + internal barrier, 12.0x4.1x0.8 mm",
              fp="healthkit:ams_SFH7074_12.0x4.1mm",
              ds="https://look.ams-osram.com/m/19bbfcad1aed2045/original/SFH-7074.pdf",
              mpn="SFH 7074", mfr="ams OSRAM", value="SFH7074")


def tmp119():
    left = [("B1", "V+", PI), ("A1", "SDA", B), ("A2", "SCL", I)]
    right = [("C2", "ALERT", OD), ("C1", "ADD0", I), ("B2", "GND", PI)]
    return ic("TMP119_YBG", left, right, half_w=7.62,
              desc="TI TMP119 +/-0.08 C digital temperature sensor, I2C 0x48, DSBGA-6 (YBG) 1.49x0.95 mm",
              fp="healthkit:TI_DSBGA-6_YBG_1.49x0.95mm_P0.4mm",
              ds="https://www.ti.com/lit/ds/symlink/tmp119.pdf",
              mpn="TMP119AIYBGR", mfr="Texas Instruments", value="TMP119")


def adxl367():
    left = [("10", "VS", PI), ("12", "VDDIO", PI), ("9", "VREG_OUT", P), None, ("8", "ADC_IN", P)]
    right = [("4", "~{CS}/SCL", I), ("2", "MOSI/SDA", B), ("3", "MISO/ASEL", B), ("1", "SCLK", I), ("5", "INT1", O), ("6", "INT2", O)]
    bottom = [("7", "GND", PI, -2.54), ("11", "GND", PI, 2.54)]
    return ic("ADXL367", left, right, bottom=bottom, half_w=10.16,
              desc="ADI ADXL367 ultralow-power 3-axis accelerometer, 0.89 uA @ 100 Hz, I2C/SPI, LGA-12 2.2x2.3 mm",
              fp="healthkit:ADI_LGA-12_2.2x2.3mm_CC-12-4",
              ds="https://www.analog.com/media/en/technical-documentation/data-sheets/adxl367.pdf",
              mpn="ADXL367BCCZ-RL7", mfr="Analog Devices")


def da7280_qfn12():
    # Verified vs Renesas CFR0011-120-00 Rev 3.2 (02-Mar-2022) Table 2 & Fig. 40 (no exposed pad)
    left = [("4", "VDD", PI), ("9", "VDDIO", PI), None, ("10", "SDA", B), ("11", "SCL", I), ("12", "nIRQ", OD)]
    right = [("5", "OUTP", O), ("8", "OUTN", O), None, ("3", "GPI_0", I), ("2", "GPI_1", I), ("1", "GPI_2", I)]
    bottom = [("6", "GND_1", PI, -2.54), ("7", "GND_2", PI, 2.54)]
    return ic("DA7280_QFN12", left, right, bottom=bottom, half_w=10.16,
              desc="Renesas DA7280-00FV2 LRA/ERM haptic driver, I2C 0x4A, 0.36 uA shutdown, 12-pin FCQFN 3x3 mm (no EP)",
              fp="healthkit:Renesas_FCQFN-12_3x3mm_P0.65mm",
              ds="https://www.renesas.com/en/document/dst/da7280-datasheet",
              mpn="DA7280-00FV2", mfr="Renesas", value="DA7280")


def w25n01jw():
    left = [("8", "VCC", PI), ("1", "~{CS}", I), ("6", "CLK", I), ("5", "DI/IO0", B)]
    right = [("2", "DO/IO1", B), ("3", "~{WP}/IO2", B), ("7", "~{HOLD}/IO3", B), ("4", "GND", PI), ("9", "EP", P)]
    return ic("W25N01JW", left, right, half_w=10.16,
              desc="Winbond W25N01JWZEIG 1 Gbit (128 MB) 1.8 V SPI SLC NAND, WSON-8 8x6 mm, on-chip ECC",
              fp="Package_SON:WSON-8-1EP_8x6mm_P1.27mm_EP3.4x4.3mm",
              ds="https://www.winbond.com/hq/product/code-storage-flash-memory/qspinand-flash/",
              mpn="W25N01JWZEIG", mfr="Winbond", value="W25N01JW")


def ant_2450at18d():
    # Verified vs Johanson Technology 2450AT18D0100001E Rev 5.0 Pages 2-3
    left = [("1", "FEED", P)]
    right = [("2", "GND", P), ("3", "GND", P), ("4", "GND", P)]
    return ic("2450AT18D0100", left, right, half_w=12.7,
              desc="Johanson 2450AT18D0100001E 2.4 GHz chip antenna, 72% eff, 3.2x1.6x1.2 mm, 4.0x6.0 mm all-layer keepout",
              fp="healthkit:Johanson_2450AT18D0100_3.2x1.6mm",
              ds="https://www.johansontechnology.com/datasheets/2450AT18D0100/2450AT18D0100.pdf",
              mpn="2450AT18D0100001E", mfr="Johanson Technology", value="2450AT18D0100")


def q_pmos_sot23():
    return ic("Q_PMOS_GSD_SOT23", [("1", "G", I)], [("3", "D", P), ("2", "S", P)], half_w=5.08,
              desc="Alpha & Omega AO3401A -30 V P-MOSFET, VGS +/-12 V, RDS(on) <100 mOhm @ -2.5 V, SOT-23 (1 G, 2 S, 3 D)",
              fp="Package_TO_SOT_SMD:SOT-23",
              ds="https://www.aosmd.com/res/datasheets/AO3401A.pdf",
              mpn="AO3401A", mfr="Alpha & Omega Semiconductor", value="AO3401A")


def q_nmos_sot23():
    # Verified vs Diodes Incorporated DMN6075S DS37023 Rev 7-2 (Sept 2025) p.1: SOT-23 (1 G, 2 S, 3 D)
    return ic("Q_NMOS_GSD_SOT23", [("1", "G", I)], [("3", "D", P), ("2", "S", P)], half_w=5.08,
              desc="Diodes DMN6075S-7 60 V N-MOSFET, VGS +/-20 V, VGS(th) 1.3-2.7 V, RDS(on) <=120 mOhm @ 4.5 V, SOT-23 (1 G, 2 S, 3 D)",
              fp="Package_TO_SOT_SMD:SOT-23",
              ds="https://www.diodes.com/assets/Datasheets/DMN6075S.pdf",
              mpn="DMN6075S-7", mfr="Diodes Incorporated", value="DMN6075S")


def ltc4368_dd10():
    # Verified vs Analog Devices LTC4368 Rev. C p.2 & p.7: 10-Lead 3x3 mm DD DFN + Pin 11 EP
    left = [("1", "VIN", PI), ("2", "UV", I), ("3", "OV", I), ("4", "RETRY", P), ("6", "SHDN", I)]
    right = [("10", "GATE", O), ("9", "SENSE", P), ("8", "VOUT", P), ("7", "~{FAULT}", OD)]
    bottom = [("5", "GND", PI, -2.54), ("11", "EP", PI, 2.54)]
    return ic("LTC4368_DD10", left, right, bottom=bottom, half_w=10.16,
              desc="ADI LTC4368-2 -40 V..+100 V UV/OV/reverse controller + 50 mV/-3 mV circuit breaker, 32 ms debounce, 10-DFN 3x3 mm",
              fp="healthkit:ADI_DFN-10-1EP_3x3mm_P0.5mm_DD10",
              ds="https://www.analog.com/media/en/technical-documentation/data-sheets/ltc4368.pdf",
              mpn="LTC4368IDD-2#PBF", mfr="Analog Devices", value="LTC4368-2")


def sqs966enw_dual():
    # Verified vs Vishay SQS966ENW Doc 75966 Rev B p.1: PowerPAK 1212-8W Dual (1 S1, 2 G1, 3 S2, 4 G2, 5/6 D2, 7/8 D1)
    left = [("8", "D1_A", P), ("7", "D1_B", P), ("2", "G1", I), ("1", "S1", P)]
    right = [("5", "D2_A", P), ("6", "D2_B", P), ("4", "G2", I), ("3", "S2", P)]
    return ic("SQS966ENW_Dual", left, right, half_w=10.16,
              desc="Vishay SQS966ENW-T1_GE3 Dual 60 V N-MOSFET, VGS +/-20 V, RDS(on) <=48 mOhm @ 4.5 V, AEC-Q101, PowerPAK 1212-8W Dual 3.3x3.3 mm",
              fp="healthkit:Vishay_PowerPAK_1212-8W_Dual",
              ds="https://www.vishay.com/docs/75966/sqs966enw.pdf",
              mpn="SQS966ENW-T1_GE3", mfr="Vishay Siliconix", value="SQS966ENW")


def all_symbols():
    return [
        nrf54l15_qfn48(),
        npm1300_qfn32(),
        tps62821_dlc(),
        tps61299_ybh(),
        as7058(),
        ldo_1v8(),
        sfh7074(),
        tmp119(),
        adxl367(),
        da7280_qfn12(),
        w25n01jw(),
        ant_2450at18d(),
        q_nmos_sot23(),
        ltc4368_dd10(),
        sqs966enw_dual(),
    ]
