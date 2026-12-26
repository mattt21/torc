"""Band Rev D (EVT0) 4-layer KiCad PCB starting floorplan generator.

Run with KiCad's bundled Python (which provides pcbnew):
  /Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 \
      hardware/tools/gen_band_d_pcb.py [--force]

Architecture (hardware/band/band-d/ARCHITECTURE.md):
  - 42.0 x 22.0 mm relaxed EVT0 bench-bringup envelope (4 layers, 1.0 mm, r = 1.5 mm).
  - Stackup: F.Cu (components + short routes), In1.Cu (solid GND),
             In2.Cu (power pours + slow signals), B.Cu (skin face + test pads).
  - Right edge x >= 35.3 mm (6.7 mm full-width strip): all-layer antenna keep-out for
    AE101 Johanson 2450AT18D0100 (exceeds 6.0 x 4.0 mm minimum).
  - Inner-layer copper keep-out under RF matching network (L102-L104, C109-C111).
  - Skin face (B.Cu): D301 SFH 7074 centered, flanked side-by-side by E301/E302/E304
    (Harwin S7241-45R springs), U4 TMP119 thermally coupled beside E304 (REF),
    J501 Tag-Connect TC2030-NL near U1, TP517-TP524 rail pads along top edge.
  - Component face (F.Cu): U1 nRF54L15 + crystals + RF chain on right; U3 AS7058A +
    U7 TPS7A2018P clear of D301 pads; U2 nPM1300 + U9 TPS61299 + U8 DA7280 + M201 LRA +
    U6 W25N01JW + U5 ADXL367 + charging FETs/springs + J201/BT1 on left/center.
  - Preserves schematic KIID paths so "Update PCB from Schematic" stays in sync.
"""
import json
import pathlib
import subprocess
import sys
import tempfile
import pcbnew

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import kicadgen as kg

KDIR = HERE.parent / "band" / "band-d" / "kicad"
SCH = KDIR / "band-d.kicad_sch"
BOARD = KDIR / "band-d.kicad_pcb"
PRO = KDIR / "band-d.kicad_pro"
KICAD_CLI = "/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli"
STOCK = pathlib.Path("/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints")
HKD = HERE.parent / "lib" / "band-d" / "healthkit-band-d.pretty"

MM = pcbnew.FromMM
X0, Y0 = 100.0, 100.0
BW, BH = 46.0, 24.0
ANT_X = 39.3   # 6.7 mm right-edge RF/antenna zone

# Manual placement: ref -> (x, y, rot_deg, side) in board mm
MANUAL = {
    # --- Right: RF & MCU (F.Cu)
    # AE101 rotated 90 deg at right center-edge per Johanson Rev 5.0 p.3 (4.0x6.0 mm keepout):
    # Pad 1 (FEED) at (44.05, 13.50); feed approaches from solid In1.Cu GND below y=14.0 (<=0.5 mm in keepout!).
    "AE101": (44.7, 12.0, 90, "F"),
    "U1":    (28.5, 12.0, 0, "F"),       # nRF54L15 QFN48 (6x6 mm)
    "Y101":  (34.1, 8.35, 90, "F"),      # Epson FA-128 2016 32 MHz 8 pF 60R (0-via F.Cu <3.6 mm!)
    "Y102":  (23.95, 9.85, 270, "F"),    # 32.768 kHz crystal right beside U1.1/U1.2 (pin 1 XL1 top, pin 2 XL2 bot, 0-via F.Cu!)
    "L101":  (28.10, 7.35, 0, "F"),      # Murata LQM18PN4R7MFRL 0603 4.7 uH 0.55R max tight at U1.45/46
    "C101":  (25.05, 7.20, 90, "F"),     # 10 uF +1V8 bulk tight at U1.47/48 VDD (<1.9 mm, H4!)
    "C114":  (26.10, 7.55, 90, "F"),     # 100 nF +1V8 HF cap tight at U1.47/48 (<1.2 mm!)
    "C104":  (28.30, 5.55, 0, "F"),      # 2.2 uF 0402 16V DECD cap tight at L101.2 & U1.45 (<2.0 mm, H4!)
    "FB101": (30.20, 5.55, 90, "F"),     # 120R ferrite bead tight between C104 (DECD) & C105 (DECA)
    "C105":  (30.20, 7.35, 90, "F"),     # 2.2 uF 0402 16V DECA cap tight above U1.43 (<2.0 mm, H4!)
    "C106":  (31.25, 7.45, 90, "F"),     # 10 nF DECA cap tight beside C105
    "C107":  (32.75, 10.60, 90, "F"),     # 2.2 nF DECA cap tight at U1.33 (leaves F.Cu corridor for XC1/XC2 & C109->U1.32!)
    # RF matching Pi-network straight from U1 ANT (31.45, 11.8) over 100% solid In1.Cu GND,
    # then ANT_FEED curves south over solid In1.Cu GND along y=14.5 to C112 right below AE101.1!
    "L102":  (33.10, 11.8, 0, "F"),
    "C109":  (34.05, 10.68, 90, "F"),     # 1st shunt cap NORTH of L102: direct F.Cu GND return to U1.32 VSS_PA + EP!
    "L103":  (34.80, 11.8, 0, "F"),
    "C110":  (35.4, 13.3, 270, "F"),
    "L104":  (36.2, 11.8, 0, "F"),
    "C111":  (36.9, 13.3, 270, "F"),
    "R101":  (37.7, 11.8, 0, "F"),
    "C112":  (42.5, 15.1, 270, "F"),     # DNP tuning shunt right at AE101.1 feed over solid In1.Cu GND (no paste!)
    "C116":  (32.65, 13.65, 90, "F"),    # 3.9 pF RESET_U1 filter tight at U1.30 (leaves F.Cu room for C109->U1.32!)
    "R112":  (32.65, 15.20, 90, "F"),    # 1k RESET_U1 series resistor tight beside C116
    "R108":  (31.25, 5.90, 90, "F"),     # 22R AFE_SCK damping near U1.39
    "R109":  (32.25, 5.90, 90, "F"),     # 22R AFE_MOSI damping near U1.38
    "C113":  (32.20, 7.45, 90, "F"),     # 100 nF +1V8 tight near U1.36 (clear of 2016 Y101 & U1!)
    "R102":  (24.30, 15.50, 90, "F"),    # 22R SPI_SCK damping tight at U1.12
    "R103":  (25.9, 16.3, 0, "F"),       # 22R SPI_MOSI damping tight at U1.13
    "C102":  (29.8, 16.3, 0, "F"),       # 100 nF +1V8 tight at U1.22
    "C103":  (24.30, 13.95, 90, "F"),    # 100 nF +1V8 tight at U1.10
    "J502":  (38.35, 2.20, 90, "F"),     # EVT0 1x4 1.27 mm UART/SHPHLD header along top edge
    # Debug ESD protection tight at J502 (<3 mm) and J501 (<3 mm, clear of NPTH guide holes!)
    "D507":  (38.15, 4.65, 90, "F"),
    "R508":  (38.15, 6.25, 90, "F"),
    "D508":  (39.55, 4.65, 90, "F"),
    "R509":  (39.55, 6.25, 90, "F"),
    "D509":  (40.95, 4.65, 90, "F"),
    "R510":  (40.95, 6.25, 90, "F"),
    "D504":  (36.9, 18.2, 0, "F"),
    "R506":  (34.3, 17.4, 0, "F"),
    "D505":  (36.9, 19.6, 0, "F"),
    "R507":  (34.3, 16.2, 0, "F"),
    "D506":  (36.9, 21.0, 0, "F"),
    "E303":  (23.5, 22.0, 0, "F"),       # Top-bezel ECG- ENIG contact pad
    "D308":  (21.4, 22.0, 0, "F"),       # ESD401 tight beside E303

    # --- Center: AFE, analog LDO, accelerometer (F.Cu, clear of D301 pads on B.Cu)
    "U3":    (19.5, 5.8, 0, "F"),        # AS7058A WLCSP-42
    "U7":    (15.2, 5.2, 0, "F"),        # TPS7A2018P +1V8A LDO right beside U3
    "C312":  (15.25, 3.80, 0, "F"),      # 1 uF 25V +VSYS Cin tight at U7.4
    "C303":  (16.0, 7.0, 0, "F"),        # 1 uF 25V +1V8A Cout tight between U7.1 and U3.F1
    "C307":  (19.3, 8.15, 0, "F"),       # 100 pF ECG_REF cap tight at U3.F5 (<1.8 mm)
    "C304":  (21.15, 8.15, 0, "F"),      # 1 uF 25V +1V8A decoupling beside U3.G4
    "C301":  (22.4, 6.70, 90, "F"),      # 1 uF AFE_DVDD tight beside U3.E6
    "C302":  (22.4, 5.05, 90, "F"),      # 100 nF +1V8 tight beside U3.E5 (clears D501!)
    "R316":  (23.75, 5.85, 90, "F"),     # 0R AFE_DVDD shunt tight beside C301/U3.E6 (clears Y102 @ y=9.85!)
    "R317":  (15.2, 8.2, 0, "F"),        # 100k AVDD_EN pulldown near U7.3
    "R301":  (17.15, 3.15, 0, "F"),      # DNP optional I2C CSXN pull-up site (no paste!) near U3.B4
    "R302":  (17.15, 3.85, 0, "F"),      # 47k AFE_GPIO pulldown near U3.C3
    "R303":  (17.15, 4.55, 0, "F"),      # 47k AFE_SYNC pulldown near U3.B3
    # +VLED bulk & HF bypass right over D301.9 (25.44, 10.84), clear of Y102 @ (23.95, 9.85)!
    "C306":  (24.00, 12.25, 270, "F"),   # 100 nF 0402 16V +VLED HF bypass right over D301.9 (<1.8 mm!)
    "C305":  (22.55, 12.70, 270, "F"),   # 22 uF 0603 +VLED bulk tight beside C306/D301.9 (<3.0 mm!)
    "U5":    (25.0, 18.6, 0, "F"),       # ADXL367 LGA-12
    "C401":  (27.0, 17.7, 90, "F"),      # 100 nF VS cap tight at U5.10 (<1.2 mm!)
    "C403":  (27.0, 19.35, 90, "F"),     # 220 nF VREG_OUT stability cap tight at U5.9 (<1.5 mm!)
    "C402":  (24.25, 16.70, 0, "F"),     # 100 nF VDDIO cap tight at U5.12 (<1.2 mm!)
    "R401":  (27.8, 20.7, 0, "F"),       # 0R ACC_VS shunt tight beside U5.10/C401

    # --- Left: Storage, Power, Boost, Haptics, Charging (F.Cu)
    "U6":    (5.0, 5.0, 0, "F"),         # W25N02JWZEIF 8x6 mm SLC NAND (top-left)
    "C404":  (9.85, 2.70, 90, "F"),      # 100 nF +VSTORE HF cap tight at U6.8 (<1.1 mm!)
    "C405":  (9.85, 4.45, 90, "F"),      # 4.7 uF +VSTORE bulk cap tight at U6.8 (<1.8 mm!)
    "R402":  (1.6, 1.15, 0, "F"),        # 10k MEM_CS_N pull-up tight above U6.1 (<2.0 mm!)
    "R403":  (2.0, 8.75, 0, "F"),        # 10k MEM_WP_N pull-up near U6.3 (<3.2 mm!)
    "R404":  (9.85, 6.20, 90, "F"),      # 10k MEM_HOLD_N pull-up tight at U6.7 (<2.1 mm!)

    # Symmetric reversible clip springs (- / + / -): E502 (-) / E501 (+) / E503 (-) @ 4.8 mm pitch
    "E502":  (12.60, 1.35, 0, "F"),      # CHG- left outer spring (no paste)
    "E501":  (17.40, 1.35, 0, "F"),      # CHG+ CENTER spring (no paste)
    "E503":  (22.20, 1.35, 0, "F"),      # CHG- right outer spring (no paste)
    # F501 0.50 A 50 V fuse <2 mm from E501 ahead of D501/D502; CDSOD323-T15C bidir TVS; Q501 + U10 LTC4368-2
    "F501":  (19.55, 3.15, 0, "F"),      # Bourns SF-0603F050-2 0603 fuse (pin 1 CHG_P_EXT left -> E501, pin 2 CHG_P right)
    "D503":  (12.40, 3.45, 0, "F"),      # Bourns CDSOD323-T15C CHG_N<->GND <2.1 mm below E502
    "D501":  (22.90, 3.35, 0, "F"),      # Bourns CDSOD323-T15C CHG_P<->CHG_N <1.5 mm from F501 & E503
    "D502":  (25.65, 2.25, 90, "F"),     # Bourns CDSOD323-T15C CHG_P<->GND tight between D501 & Q501
    "Q501":  (28.60, 2.35, 0, "F"),      # Vishay SQS966ENW-T1_GE3 60 V dual NFET (D1 left=CHG_P, D2 right=CHG_SENSE)
    "C504":  (31.52, 0.85, 0, "F"),      # 1 uF 25V 0402 local VBUS bypass directly on load side of R514.2 (ADI p.7/18!)
    "R514":  (31.52, 2.88, 90, "F"),     # 0.10 Ohm 1% 0603 shunt directly between Q501.D2 & U10.9/8 (pad 1 CHG_SENSE bot, pad 2 VBUS top!)
    "U10":   (34.60, 2.35, 180, "F"),    # ADI LTC4368-2 3x3 mm DD10 (rot=180: GATE/SENSE/VOUT left facing R514!)
    "R511":  (12.50, 5.45, 0, "F"),      # 12.0 M 1% 0603 OV divider top (CHG_P -> CHG_OV)
    "R512":  (12.50, 6.90, 0, "F"),      # 1.02 M 1% 0402 OV divider bot (CHG_OV -> GND)
    "R502":  (36.20, 4.63, 0, "F"),      # 510k CHG_P -> CHG_UV tight at U10.2
    "C502":  (36.20, 5.48, 0, "F"),      # 220 nF CHG_RETRY cooldown cap tight at U10.4
    "R503":  (36.20, 6.33, 0, "F"),      # 510k CHG_P -> CHG_SHDN near U10.6
    "R513":  (34.95, 4.95, 90, "F"),     # 22k inrush RGATE near U10.10
    "C503":  (33.70, 4.65, 0, "F"),      # 1 nF inrush CGATE tight at U10.10 & R513 (clears R109!)

    "U2":    (11.2, 12.6, 180, "F"),     # nPM1300 QFN32 (BUCK1/2 retired; VBAT/VBUS left, I2C top)
    "C202":  (7.0, 9.8, 90, "F"),        # 2.2 uF 16V VBAT tight at U2.19
    "C204":  (7.0, 11.8, 90, "F"),       # 10 uF 10V +VSYS tight at U2.20
    "C201":  (7.0, 13.8, 90, "F"),       # 1 uF 25V VBUS tight at U2.21
    "C205":  (7.0, 15.8, 90, "F"),       # 1 uF 25V VBUSOUT tight at U2.22

    # U11 TI TPS62821DLCR dedicated 1.830 V PWM digital buck + TDK TFM201610ALM-R47MTAA + 2x10 uF
    "U11":   (15.85, 11.45, 0, "F"),     # TI TPS62821DLCR VSON-HR-8 (right: VIN/SW/PGND; left: EN/FB/AGND)
    "C203":  (16.05, 9.55, 0, "F"),      # 10 uF 10V +VSYS Cin tight at U11.7/5 (<1.8 mm + direct GND via!)
    "L201":  (18.25, 11.50, 90, "F"),    # TDK TFM201610ALM-R47MTAA 0.47 uH 2.0x1.6x1.0 mm right at U11.6 SW
    "C206":  (20.05, 9.75, 90, "F"),     # 10 uF 6.3V +1V8 Cout1 tight at L201.2
    "C208":  (20.05, 11.75, 270, "F"),   # 10 uF 6.3V +1V8 Cout2 tight beside C206 (TI Table 3 2x10 uF)
    "C207":  (21.25, 9.55, 0, "F"),      # 100 nF +1V8 HF bypass tight at C206
    "R202":  (14.90, 13.76, 90, "F"),    # 205k 0.1% 0402 FB top resistor tight at U11.2
    "R203":  (15.98, 13.76, 90, "F"),    # 100k 0.1% 0402 FB bottom resistor tight at U11.2/3
    "C209":  (15.35, 15.18, 0, "F"),     # 120 pF C0G feedforward cap parallel to R202

    "C210":  (12.3, 16.45, 0, "F"),      # 2.2 uF 16V VSTORE_RAW tight at U2.31 (<1.5 mm!)
    "C211":  (10.45, 16.45, 0, "F"),     # 100 nF VSTORE_RAW HF bypass tight beside C210
    "R205":  (8.6, 16.45, 0, "F"),       # 0R +VSTORE shunt right beside C211/U2.31

    # H3: Textbook TI SLVSGS9G U9 TPS612994YBHR (DSBGA-6, rot=90: top=[A2:GND, B2:VOUT, C2:VSEL], bottom=[A1:VIN, B1:SW, C1:EN])
    "U9":    (17.15, 16.30, 90, "F"),    # TPS612994YBHR 100 mA input-limited 4.5 V boost (100% F.Cu escape!)
    "L202":  (16.75, 18.60, 0, "F"),     # TDK TFM201610ALM-1R0MTAA 1.0 uH 2.0x1.6x1.0 mm (SW straight south of U9.B1!)
    "C216":  (14.35, 18.10, 270, "F"),   # 22 uF 0603 +VSYS Cin tight at U9.A1 & L202.1 (<2.4 mm!)
    "C217":  (18.25, 14.45, 180, "F"),   # 22 uF 0603 VLED_RAW Cout1 right above U9.B2/A2 (<1.8 mm + direct GND via!)
    "C218":  (20.65, 14.65, 90, "F"),    # 22 uF 0603 VLED_RAW Cout2 tight beside C217
    "R206":  (18.75, 15.90, 0, "F"),     # 14.7k BOOST_VSEL <1.1 mm straight east of U9.C2 (0-via F.Cu, opposite SW!)
    "R207":  (18.75, 16.90, 0, "F"),     # 100k VLED_EN pulldown <1.1 mm straight east of U9.C1
    "R208":  (21.15, 12.10, 90, "F"),    # 0R +VLED shunt directly between C218 & C305/C306/D301.9!
    "R209":  (21.45, 10.45, 0, "F"),     # 510k gentle +VLED bleed right beside R208 (8.8 uA @ 4.5 V)
    # U8 DA7280 haptic driver + LRA
    "U8":    (11.2, 19.8, 0, "F"),       # DA7280 haptic driver FCQFN-12 (no EP)
    "C213":  (11.35, 22.8, 0, "F"),      # 1 uF 25V +VSYS VDD tight at U8.4
    "C214":  (9.25, 22.8, 0, "F"),       # 100 nF 0402 16V +VSYS HF bypass tight at U8.4
    "C215":  (13.65, 20.45, 90, "F"),    # 100 nF +1V8 VDDIO tight at U8.9 (<1.5 mm!)
    "M201":  (17.5, 21.8, 0, "F"),       # LRA flex/wire solder pads
    # Battery & low-side charging switch
    "J201":  (3.6, 12.2, 90, "F"),       # EVT0 JST-SH (Pin 1 = GND, Pin 2 = VBAT, silkscreen +/-)
    "BT1":   (3.75, 17.4, 0, "F"),       # LiPo cell tab solder pads
    "RT201": (7.0, 17.85, 90, "F"),      # 10k NTC thermistor tight beside BT1/J201 (M4!)
    "Q502":  (6.2, 21.4, 0, "F"),        # Diodes DMN6075S-7 60 V low-side isolation N-MOSFET
    "R504":  (3.2, 20.2, 0, "F"),        # 1k VBUS -> Q502 gate
    "R505":  (3.2, 21.3, 0, "F"),        # 510k Q502 gate pulldown
    "R501":  (3.2, 22.4, 0, "F"),        # 100k VBUS pulldown

    # --- Skin Face (B.Cu): exact wearable sensor-face cluster centered at (23.0, 12.0)
    "D301":  (23.0, 12.0, 0, "B"),       # SFH 7074 12.0 x 4.1 mm optical module centered
    "E301":  (14.8, 12.0, 90, "B"),      # Skin ECG+/EDA+ spring (left of D301, no paste)
    "D306":  (14.8, 14.3, 0, "B"),       # ESD401 tight beside E301 (<1.5 mm!)
    "E302":  (33.5, 12.0, 90, "B"),      # Skin EDA-/BioZ spring (right of D301, no paste)
    "D307":  (33.5, 15.20, 0, "B"),      # ESD401 tight beside E302 (clear of C109 RF GND via!)
    "E304":  (21.5, 17.6, 0, "B"),       # Skin REF spring (below D301, no paste)
    "D309":  (24.2, 17.6, 90, "B"),      # ESD401 tight beside E304.1 (<1.7 mm!)
    "U4":    (21.5, 20.6, 90, "B"),      # TMP119 thermally coupled beside E304 (REF)
    "C311":  (19.6, 20.6, 90, "B"),      # 100 nF +1V8 tight beside U4.B1 (<2.0 mm!)
    "J501":  (32.5, 19.6, 0, "B"),       # Tag-Connect TC2030-NL (near U1 SWD, NPTH clear of F.Cu)
}

# EVT0 1.0 mm rail test pads along top edge of B.Cu
for idx, ref in enumerate(("TP517", "TP518", "TP519", "TP520", "TP521", "TP522", "TP523", "TP524")):
    MANUAL[ref] = (5.0 + 3.0 * idx, 2.4, 0, "B")

# Tight per-subsystem regions for the few remaining analog/pull-up passives (R104/105, R304-R315, C308-C310)
REGIONS = [
    ("rf_mcu",  lambda r, n: 100 <= n < 200, (22.0, 8.0, 25.0, 15.5, "F"),  (24.0, 12.8)),
    ("sensing", lambda r, n: 300 <= n < 400, (16.5, 7.5, 24.5, 16.0, "F"),  (20.0, 10.0)),
    ("power",   lambda r, n: 200 <= n < 300, (6.0, 8.0, 21.0, 23.0, "F"),   (13.0, 14.0)),
    ("motion",  lambda r, n: 400 <= n < 500, (1.0, 1.0, 28.5, 23.0, "F"),   (24.0, 18.0)),
    ("debug",   lambda r, n: 500 <= n < 600, (1.0, 1.0, 38.5, 23.0, "F"),   (12.0, 6.0)),
]

BARE_COPPER = ("TP", "J501", "E303", "BT1", "M201")


def netlist():
    tmp = pathlib.Path(tempfile.mkdtemp()) / "band-d.net"
    subprocess.run([KICAD_CLI, "sch", "export", "netlist", "-o", str(tmp), str(SCH)],
                   check=True, capture_output=True)
    t = kg.parse(tmp.read_text())[0]
    comps = {}
    for c in kg.find(kg.first(t, "components"), "comp"):
        ref = str(kg.first(c, "ref")[1])
        fp = kg.first(c, "footprint")
        sp = kg.first(c, "sheetpath")
        fields = {}
        fl = kg.first(c, "fields")
        for f in (kg.find(fl, "field") if fl else []):
            fields[str(kg.first(f, "name")[1])] = str(f[2]) if len(f) > 2 else ""
        props = {str(kg.first(p, "name")[1]) for p in kg.find(c, "property")}
        comps[ref] = dict(
            value=str(kg.first(c, "value")[1]),
            fp=str(fp[1]) if fp else "",
            fields=fields,
            dnp="dnp" in props,
            exclude_from_bom="exclude_from_bom" in props,
            path=str(kg.first(sp, "tstamps")[1]) + str(kg.first(c, "tstamps")[1]),
            sheetname=str(kg.first(sp, "names")[1]),
        )
    pins = {}
    for n in kg.find(kg.first(t, "nets"), "net"):
        name = str(kg.first(n, "name")[1])
        for node in kg.find(n, "node"):
            pins[(str(kg.first(node, "ref")[1]), str(kg.first(node, "pin")[1]))] = name
    return comps, pins


def P(x, y):
    return pcbnew.VECTOR2I(MM(X0 + x), MM(Y0 + y))


def seg(board, layer, a, b, w=0.1):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(*a))
    s.SetEnd(P(*b))
    s.SetLayer(layer)
    s.SetWidth(MM(w))
    board.Add(s)


def arc(board, layer, c, start, angle_deg, w=0.1):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_ARC)
    s.SetCenter(P(*c))
    s.SetStart(P(*start))
    s.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(angle_deg, pcbnew.DEGREES_T), True)
    s.SetLayer(layer)
    s.SetWidth(MM(w))
    board.Add(s)


def text(board, layer, s, x, y, size=0.65):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(s)
    t.SetLayer(layer)
    t.SetPosition(P(x, y))
    t.SetTextSize(pcbnew.VECTOR2I(MM(size), MM(size)))
    t.SetTextThickness(MM(size * 0.12))
    t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
    board.Add(t)


def outline(board, r=1.5):
    e = pcbnew.Edge_Cuts
    seg(board, e, (r, 0), (BW - r, 0))
    seg(board, e, (BW, r), (BW, BH - r))
    seg(board, e, (BW - r, BH), (r, BH))
    seg(board, e, (0, BH - r), (0, r))
    arc(board, e, (BW - r, r), (BW - r, 0), 90)
    arc(board, e, (BW - r, BH - r), (BW, BH - r), 90)
    arc(board, e, (r, BH - r), (r, BH), 90)
    arc(board, e, (r, r), (0, r), 90)


def zone(board, layers, pts, net=None, name="", keepout=False, priority=0, clearance=0.12):
    z = pcbnew.ZONE(board)
    ls = pcbnew.LSET()
    for l in layers:
        ls.AddLayer(l)
    z.SetLayerSet(ls)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in pts:
        ol.Append(MM(X0 + x), MM(Y0 + y))
    if keepout:
        z.SetIsRuleArea(True)
        z.SetDoNotAllowZoneFills(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
    else:
        z.SetNet(net)
        z.SetAssignedPriority(priority)
        z.SetMinThickness(MM(0.10))
        z.SetLocalClearance(MM(clearance))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    if name:
        z.SetZoneName(name)
    board.Add(z)
    return z


def rules(board):
    ds = board.GetDesignSettings()
    ds.SetBoardThickness(MM(1.0))
    # JLCPCB 6-layer JLC06101H-3313 published minimums (free ENIG + free POFV via-in-pad):
    # 0.090 mm (3.5 mil) min trace/space, 0.15 mm drill / 0.25 mm via pad, 0.25 mm hole-to-hole
    ds.m_MinClearance = MM(0.090)
    ds.m_TrackMinWidth = MM(0.090)
    ds.m_ViasMinSize = MM(0.25)
    ds.m_MinThroughDrill = MM(0.15)
    ds.m_ViasMinAnnularWidth = MM(0.05)
    ds.m_CopperEdgeClearance = MM(0.25)
    ds.m_HoleClearance = MM(0.140)    # 0.05 mm POFV annular ring + 0.090 mm copper clearance
    ds.m_HoleToHoleMin = MM(0.25)     # JLCPCB 6-layer standard 0.25 mm min different-net hole-to-hole (0.40 - 0.15 = 0.25 inside U3!)
    ds.m_SolderMaskMinWidth = MM(0.08)
    ds.m_SilkClearance = MM(0.05)


NETCLASSES = [
    ("Default",     0.090, 0.10, 0.25, 0.15, 0.10, 0.10),  # JLCPCB 6L 0.090 mm floor; 0.25/0.15 POFV for 0.40 mm WLCSP-42
    ("Power",       0.100, 0.25, 0.25, 0.15, 0.25, 0.15),  # supply & LED cathode rails (low IR drop)
    ("HighCurrent", 0.100, 0.30, 0.25, 0.15, 0.30, 0.15),  # charging CHG_P/N, boost VLED_RAW, SW1, BOOST_SW, +VLED
    ("RF50",        0.150, 0.16, 0.40, 0.20, 0.16, 0.20),  # 50.4 ohm microstrip on JLC06101H-3313 (h=0.0994 mm, Er=4.1)
    ("Analog",      0.120, 0.10, 0.25, 0.15, 0.12, 0.12),  # high-Z ECG/BioZ/PD nets (wide spacing away from digital clocks)
    ("Fine",        0.090, 0.090, 0.25, 0.15, 0.090, 0.090),
]
PATTERNS = [
    ("RF_ANT", "RF50"), ("/mcu_rf/RF*", "RF50"), ("/mcu_rf/ANT_FEED", "RF50"),
    ("/power/VLED_RAW", "HighCurrent"), ("/debug_charge/CHG_P*", "HighCurrent"),
    ("/debug_charge/CHG_N", "HighCurrent"), ("/debug_charge/CHG_CS", "HighCurrent"),
    ("/debug_charge/CHG_SENSE", "HighCurrent"), ("/power/BUCK_SW", "HighCurrent"),
    ("/power/BOOST_SW", "HighCurrent"), ("+VLED", "HighCurrent"),
    ("VBUS", "Power"), ("VBAT", "Power"), ("/power/VSTORE_RAW", "Power"),
    ("+VSYS", "Power"), ("+1V8", "Power"), ("+1V8A", "Power"), ("+VSTORE", "Power"), ("GND", "Power"),
    ("/power/LRA_*", "Power"), ("/sensing/LED_*", "Power"),
    ("/sensing/ECG_*", "Analog"), ("/sensing/PD*", "Analog"),
    ("/sensing/BIOZ*", "Analog"), ("/sensing/BZ*", "Analog"),
    ("/sensing/E1", "Analog"), ("/sensing/E2", "Analog"),
    ("/sensing/E3", "Analog"), ("/sensing/EREF", "Analog"),
]


def write_netclasses():
    d = json.loads(PRO.read_text())
    tmpl = {
        "bus_width": 12, "line_style": 0, "microvia_diameter": 0.2, "microvia_drill": 0.1,
        "diff_pair_via_gap": 0.25, "pcb_color": "rgba(0, 0, 0, 0.000)",
        "schematic_color": "rgba(0, 0, 0, 0.000)", "tuning_profile": "", "wire_width": 6,
    }
    classes = []
    for i, (n, clr, tw, vd, vdr, dpw, dpg) in enumerate(NETCLASSES):
        c = dict(tmpl, name=n, clearance=clr, track_width=tw, via_diameter=vd, via_drill=vdr,
                 diff_pair_width=dpw, diff_pair_gap=dpg, priority=2147483647 if n == "Default" else i)
        classes.append(c)
    d["net_settings"] = {
        "classes": classes, "meta": {"version": 5}, "net_colors": {},
        "netclass_assignments": {},
        "netclass_patterns": [{"netclass": c, "pattern": p} for p, c in PATTERNS],
    }
    # Keep .kicad_pro DRC floor strictly synced to JLCPCB 6-layer 0.090 mm minimum
    br = d.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rules", {})
    br["min_clearance"] = 0.09
    br["min_track_width"] = 0.09
    br["min_hole_clearance"] = 0.14
    br["min_hole_to_hole"] = 0.25
    PRO.write_text(json.dumps(d, indent=2) + "\n")


def load_fp(fpid):
    lib, name = fpid.split(":")
    fp = pcbnew.FootprintLoad(str(HKD if lib == "healthkit" else STOCK / f"{lib}.pretty"), name)
    assert fp is not None, f"Missing footprint: {fpid}"
    fp.SetFPIDAsString(fpid)
    return fp


def put(fp, x, y, rot, side):
    fp.SetPosition(P(x, y))
    if rot:
        fp.SetOrientationDegrees(rot)
    if side == "B":
        fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)


def box(fp, gap=0.16):
    """Tight courtyard bounding box (excluding silk/fab text) in board mm."""
    crtyd = fp.GetCourtyard(fp.GetLayer())
    if crtyd and not crtyd.IsEmpty():
        bb = crtyd.BBox()
    else:
        bb = fp.GetBoundingBox(False, False)
    return (
        pcbnew.ToMM(bb.GetLeft()) - X0 - gap,
        pcbnew.ToMM(bb.GetTop()) - Y0 - gap,
        pcbnew.ToMM(bb.GetRight()) - X0 + gap,
        pcbnew.ToMM(bb.GetBottom()) - Y0 + gap,
    )


def hits(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


PARKED = []


def pack(parts, region, occ, anchor, step=0.20):
    x1, y1, x2, y2, side = region
    occupied = occ[side]
    left = []
    parts = sorted(parts, key=lambda fp: -(box(fp, 0)[2] - box(fp, 0)[0]) * (box(fp, 0)[3] - box(fp, 0)[1]))
    for fp in parts:
        placed = False
        for rot in (0, 90):
            put(fp, x1, y1, rot, side)
            bx = box(fp)
            w, h = bx[2] - bx[0], bx[3] - bx[1]
            ox, oy = x1 - bx[0], y1 - bx[1]
            cands = []
            y = y1
            while y + h <= y2:
                x = x1
                while x + w <= x2:
                    cands.append(((x + w / 2 - anchor[0]) ** 2 + (y + h / 2 - anchor[1]) ** 2, x, y))
                    x += step
                y += step
            cands.sort()
            for _, x, y in cands:
                cand = (x, y, x + w, y + h)
                if not any(hits(cand, o) for o in occupied):
                    fp.SetPosition(P(x + ox, y + oy))
                    occupied.append(box(fp))
                    placed = True
                    break
            if placed:
                break
        if not placed:
            fp.SetPosition(P(BW + 4.0, 2.0 + 2.5 * len(PARKED)))
            PARKED.append(fp.GetReference())
            left.append(fp.GetReference())
    return left


def main():
    if BOARD.exists() and "--force" not in sys.argv:
        print("board exists; not overwriting (use --force)")
        return
    comps, pins = netlist()
    write_netclasses()

    board = pcbnew.NewBoard(str(BOARD))
    board.SetCopperLayerCount(6)
    rules(board)

    nets = {}
    for name in sorted(set(pins.values())):
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        nets[name] = ni

    outline(board)
    occupied = {"F": [], "B": []}
    # Keep F.Cu auto-placed parts out of antenna keepout strip, RF matching corridor, and U3/U1 fanout collars
    occupied["F"].append((ANT_X - 0.3, 0.0, BW, BH))
    occupied["F"].append((32.5, 9.0, ANT_X, 15.2))
    occupied["B"].append((ANT_X - 0.3, 0.0, BW, BH))

    fps, nofp = {}, []
    for ref, c in sorted(comps.items()):
        if not c["fp"]:
            nofp.append(ref)
            continue
        fp = load_fp(c["fp"])
        fp.SetReference(ref)
        fp.SetValue(c["value"])
        fp.SetPath(pcbnew.KIID_PATH(c["path"]))
        fp.SetSheetname(c["sheetname"])
        for name, val in c["fields"].items():
            if name == "Footprint":
                continue
            fp.SetField(name, val)
            fld = fp.GetField(name)
            if fld and name not in ("Reference", "Value"):
                fld.SetVisible(False)
        if c["dnp"]:
            fp.SetDNP(True)
            # Strip solder paste from DNP footprints (e.g. C112 RF tuning stub) so reflow leaves clean flat ENIG pads
            for pad in fp.Pads():
                ls = pad.GetLayerSet()
                ls.RemoveLayer(pcbnew.F_Paste)
                ls.RemoveLayer(pcbnew.B_Paste)
                pad.SetLayerSet(ls)
        if c["exclude_from_bom"]:
            fp.SetExcludedFromBOM(True)
        if ref.startswith(BARE_COPPER):
            fp.SetExcludedFromBOM(True)
            fp.SetExcludedFromPosFiles(True)
        fp.Reference().SetLayer(pcbnew.F_Fab)
        fp.Reference().SetTextSize(pcbnew.VECTOR2I(MM(0.45), MM(0.45)))
        fp.Reference().SetTextThickness(MM(0.07))
        fp.Value().SetVisible(False)
        for pad in fp.Pads():
            n = pins.get((ref, pad.GetNumber()))
            if n:
                pad.SetNet(nets[n])
        board.Add(fp)
        fps[ref] = fp

    for ref, (x, y, rot, side) in MANUAL.items():
        if ref not in fps:
            continue
        fp = fps[ref]
        put(fp, x, y, rot, side)
        b = box(fp)
        occupied[side].append(b)
        if ref == "J501":
            # Tag-Connect TC2030-NL NPTH guide holes pass through the PCB
            for pad in fp.Pads():
                if pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                    hx = pcbnew.ToMM(pad.GetPosition().x) - X0
                    hy = pcbnew.ToMM(pad.GetPosition().y) - Y0
                    occupied["F"].append((hx - 1.2, hy - 1.2, hx + 1.2, hy + 1.2))
        elif ref == "J502":
            # Through-hole 1.27 mm bench header occupies both sides
            occupied["B"].append(box(fp, 0.3))
        elif ref in ("U1", "U3", "U2"):
            # Reserve a clean fanout collar around fine-pitch ICs so passives never block escape
            occupied["F"].append(box(fp, 0.75))

    groups = {}
    for ref, fp in fps.items():
        if ref in MANUAL:
            continue
        n = int("".join(ch for ch in ref if ch.isdigit()) or 0)
        for name, pred, region, anchor in REGIONS:
            if pred(ref, n):
                groups.setdefault(name, (region, anchor, []))[2].append(fp)
                break
        else:
            groups.setdefault("misc", ((1.0, 1.0, ANT_X - 0.5, BH - 1.0, "F"), (20.0, 11.0), []))[2].append(fp)

    unplaced = []
    order = [r[0] for r in REGIONS] + ["misc"]
    for name in sorted(groups, key=order.index):
        region, anchor, parts = groups[name]
        left = pack(parts, region, occupied, anchor)
        if left:
            # Fallback 1: any open F.Cu space left of antenna keepout
            for r in left:
                PARKED.remove(r)
            left = pack([fp for fp in parts if fp.GetReference() in left],
                        (0.6, 0.6, ANT_X - 0.4, BH - 0.6, "F"), occupied, anchor)
        if left:
            # Fallback 2: open B.Cu left bench margin (away from optical/electrode center)
            for r in left:
                PARKED.remove(r)
            left = pack([fp for fp in parts if fp.GetReference() in left],
                        (0.8, 3.8, 9.0, BH - 0.8, "B"), occupied, (5.0, 12.0))
        unplaced += left

    # Copper zones: twin solid GND reference planes on In1.Cu (L2) and In4.Cu (L5)
    # Tight 0.12 mm clearance preserves >85% GND plane fill under U3 WLCSP-42 (vs 44.9% voiding at 0.20 mm)
    # Stackup (JLCPCB 6-layer JLC06101H-3313, Green mask, free ENIG + free POFV):
    #   F.Cu (L1) parts/RF | In1.Cu (L2) GND | In2.Cu (L3) sig/pwr | In3.Cu (L4) sig/pwr | In4.Cu (L5) GND | B.Cu (L6) skin face
    gnd = nets["GND"]
    full = [(0.3, 0.3), (BW - 0.3, 0.3), (BW - 0.3, BH - 0.3), (0.3, BH - 0.3)]
    zone(board, [pcbnew.In1_Cu], full, gnd, "GND_L2", clearance=0.12)
    zone(board, [pcbnew.In4_Cu], full, gnd, "GND_L5", clearance=0.12)

    # Exact Johanson 2450AT18D0100001E Rev 5.0 p.3 all-layer GND keep-out (4.0 mm along edge x 6.0 mm inward):
    # AE101 centered at (44.7, 12.0, rot=90): pads at y = 10.50 (outer 10.00) and y = 13.50 (outer 14.00).
    zone(board, [pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.In3_Cu, pcbnew.In4_Cu, pcbnew.B_Cu],
         [(39.8, 10.0), (BW, 10.0), (BW, 14.0), (39.8, 14.0)],
         keepout=True, name="ANT_2450AT18D_KEEPOUT_INNER")
    zone(board, [pcbnew.F_Cu],
         [(39.8, 10.9), (43.6, 10.9), (43.6, 13.1), (39.8, 13.1)],
         keepout=True, name="ANT_2450AT18D_KEEPOUT_TOP")

    # Via-only keepout directly beneath the 50-ohm F.Cu RF microstrip (RF_ANT..RF3 & ANT_FEED) so no
    # signal via (e.g. RESET_U1) can ever punch an In1.Cu antipad beneath the RF launch!
    for vname, vpts in (
        ("RF_MICROSTRIP_VIA_KO", [(31.6, 11.4), (39.5, 11.4), (39.5, 12.2), (31.6, 12.2)]),
        ("RF_FEED_VIA_KO",       [(38.8, 14.1), (44.3, 14.1), (44.3, 14.9), (38.8, 14.9)]),
    ):
        vz = zone(board, [pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.In3_Cu], vpts, keepout=True, name=vname)
        vz.SetDoNotAllowZoneFills(False)
        vz.SetDoNotAllowTracks(False)
        vz.SetDoNotAllowVias(True)

    # Reserve small inner/bottom keep-out boxes around post-SES exposed-pad thermal GND vias
    # so Freerouting never routes other-net tracks across U1/U2/U6 thermal via locations
    ep_keep_layers = [pcbnew.In2_Cu, pcbnew.In3_Cu, pcbnew.B_Cu]
    for kname, (kx, ky, rx, ry) in (
        ("U1_EP_VIAS",  (28.5, 12.0, 1.55, 0.35)),
        ("U2_EP_VIAS",  (11.2, 12.6, 1.15, 1.15)),
        ("U6_EP_VIAS",  (5.0,  5.0,  1.20, 0.40)),
        ("U10_EP_VIAS", (34.60, 2.35, 0.45, 0.85)),
    ):
        zone(board, ep_keep_layers,
             [(kx - rx, ky - ry), (kx + rx, ky - ry), (kx + rx, ky + ry), (kx - rx, ky + ry)],
             keepout=True, name=kname)

    # Explicit battery polarity silkscreen markings on F.SilkS beside J201 (Pin 1=GND '-', Pin 2=VBAT '+') & BT1
    text(board, pcbnew.F_SilkS, "-", 0.45, 12.85, 0.85)
    text(board, pcbnew.F_SilkS, "+", 0.45, 11.55, 0.85)
    text(board, pcbnew.F_SilkS, "+", 2.25, 15.65, 0.85)
    text(board, pcbnew.F_SilkS, "-", 5.25, 15.65, 0.85)

    # Floorplan annotations on User.Comments
    notes = [
        "Band Rev D (EVT0) 46 x 24 mm 6-layer JLCPCB JLC06101H-3313 POFV board (gen_band_d_pcb.py).",
        "Stackup: F.Cu parts/RF | In1.Cu GND | In2.Cu sig/pwr | In3.Cu sig/pwr | In4.Cu GND | B.Cu skin face (SFH 7074 + 3x 316L + TMP119).",
        "All 21 custom footprints & IC pinouts verified from official maker PDFs (0 provisional footprints remaining).",
        "RF: C109 local F.Cu GND return to U1.32 VSS_PA + EP; 50-ohm microstrip over solid In1.Cu; Johanson 2450AT18D0100 4x6 mm keepout.",
    ]
    for i, s in enumerate(notes):
        text(board, pcbnew.Cmts_User, s, 0.0, BH + 1.4 + 1.0 * i, 0.65)

    pcbnew.SaveBoard(str(BOARD), board)
    # Inject explicit JLCPCB 6-layer JLC06101H-3313 (1.0 mm, Green mask, ENIG) dielectric stackup
    # so KiCad's board setup & exported .gbrjob report exact 0.0994 mm L1-L2 / 0.109 mm L3-L4 prepreg (Er=4.1)
    stackup_block = """\t\t(stackup
\t\t\t(layer "F.SilkS" (type "Top Silk Screen"))
\t\t\t(layer "F.Paste" (type "Top Solder Paste"))
\t\t\t(layer "F.Mask" (type "Top Solder Mask") (color "Green") (thickness 0.01))
\t\t\t(layer "F.Cu" (type "copper") (thickness 0.035))
\t\t\t(layer "dielectric 1" (type "prepreg") (thickness 0.0994) (material "FR4 3313") (epsilon_r 4.1) (loss_tangent 0.02))
\t\t\t(layer "In1.Cu" (type "copper") (thickness 0.0152))
\t\t\t(layer "dielectric 2" (type "core") (thickness 0.25) (material "FR4") (epsilon_r 4.6) (loss_tangent 0.02))
\t\t\t(layer "In2.Cu" (type "copper") (thickness 0.0152))
\t\t\t(layer "dielectric 3" (type "prepreg") (thickness 0.109) (material "FR4 3313") (epsilon_r 4.1) (loss_tangent 0.02))
\t\t\t(layer "In3.Cu" (type "copper") (thickness 0.0152))
\t\t\t(layer "dielectric 4" (type "core") (thickness 0.25) (material "FR4") (epsilon_r 4.6) (loss_tangent 0.02))
\t\t\t(layer "In4.Cu" (type "copper") (thickness 0.0152))
\t\t\t(layer "dielectric 5" (type "prepreg") (thickness 0.0994) (material "FR4 3313") (epsilon_r 4.1) (loss_tangent 0.02))
\t\t\t(layer "B.Cu" (type "copper") (thickness 0.035))
\t\t\t(layer "B.Mask" (type "Bottom Solder Mask") (color "Green") (thickness 0.01))
\t\t\t(layer "B.Paste" (type "Bottom Solder Paste"))
\t\t\t(layer "B.SilkS" (type "Bottom Silk Screen"))
\t\t\t(copper_finish "ENIG")
\t\t\t(dielectric_constraints yes)
\t\t)
"""
    txt = BOARD.read_text()
    assert "(setup\n" in txt, "Missing (setup block in saved board"
    txt = txt.replace("(setup\n", "(setup\n" + stackup_block, 1)
    BOARD.write_text(txt)
    print(f"saved {BOARD} ({len(fps)} footprints placed, explicit JLC06101H-3313 stackup)")
    print("no footprint:", nofp)
    print("did not fit:", unplaced)


if __name__ == "__main__":
    main()
