# Rev D board architecture

46 × 24 mm, six layers, 159 footprints. ERC and DRC are clean, with no unconnected nets and no schematic mismatches. Every custom footprint was checked against the maker's drawing.

**Regenerate:** `gen_lib.py`, `gen_band_d.py --force`, `gen_band_d_pcb.py --force`, `route_band_d.py`, then `export_band_d_fab.py`, all in `hardware/tools/`. See [hardware/README.md](../../README.md).

---

## 1. What changed in Rev D

Rev C was an internal design that was never released. The comparison shows why each Rev D part was chosen.

| # | Subsystem | Rev C | Rev D | Engineering Impact |
|---|---|---|---|---|
| **D1** | **PMIC & Digital Rail (`+1V8`)** | `nPM1304-QEAA` (100 mA battery cap, 100 mA charge max, `BUCK1` 1.80 V ± 3% overlaps 1.75 V `VDDPOR`) | `nPM1300-QEAA-R7` (200 mA `IBATLIMLOW` / 1 A discharge, 32–800 mA charge, 4.20 V normal / 4.10 V warm `@ 38 °C` / stop `@ 42 °C`; `BUCK1/2` retired per Nordic Fig. 63 `VSET1/2=GND`, `VOUT1/2=+VSYS`) + `U11 TI TPS62821DLCR` (`VSON-HR-8`, ±1% steady-PWM feedback, **1.830 V nominal / 1.808–1.852 V steady PWM** via `205 kΩ / 100 kΩ 0.1%` + 120 pF, `L201 = TDK TFM201610ALM-R47MTAA` 0.47 µH, 2× 10 µF) | Shared digital rail acceptance window 1.75–1.95 V (`nRF54L15 VDDPOR` to `W25N02JW`/`AS7058A` max); steady-PWM calculation is 1.808–1.852 V — scope startup, power-save mode (PSM), and load steps on EVT0 |
| **D2** | **LED Supply (`+VLED`)** | `nPM1304` LDO2 3.3 V / 50 mA (0.10 V margin at 20 mA green, fails cold) | `TI TPS612994YBHR` (`6-DSBGA` 1.29×0.90 mm, **100 mA avg input current limit**, 95 nA Iq / 60 nA true shutdown, `VSEL = 14.7 kΩ` <1.1 mm 0-via `F.Cu` → 4.5 V fast-transient, 100% `F.Cu` escape with 0 via-in-pad), `TDK TFM201610ALM-1R0MTAA` (1.0 µH, Active, replaces NRND `DFE18SBN1R0ME0L`), `0603` `22 µF 10 V` bulk (`C216–C218, C305`), < 2 mm `D301.9` bypass loop, `R209 = 510 kΩ` low-bleed (8.8 µA rail / ~12 µA battery vs ~64 µA at 100 kΩ) | **+1.1–1.3 V green LED headroom** down to `VBAT = 3.0 V` while capping boost average input current near the 115 mAh Renata cell's `1 C` envelope and saving ~52 µA at the battery whenever `+VLED` is active; DS001077 Fig. 61 / Table 4 compliant (`AVDD_EN` → 1 ms → `VLED_EN`; power-down `AVDD_EN=0` → 5 ms → `VLED_EN=0`) |
| **D3** | **Optics** | 2× `SFH 7016` + 3× `VEMD8083` + 5 printed 0.5 mm resin wells + 16 h epoxy cure | `ams OSRAM SFH 7074` BIOFY module (12.0 × 4.1 × 0.8 mm, G/R/IR + 3 PDs + **internal light barrier**) | Eliminates 0.5 mm IR-leak risk, 37–63% well loss, 5-well potting, unmarked PD polarity, and WLCSP/PD via collision; single flat glass window |
| **D4** | **Haptics** | Tall 6.15 mm brushed ERM (`VZ4TH7B2120042P`) adding +3.5 mm pod length | `Renesas DA7280-00FV2` (I²C `0x4A`, 0.36 µA shutdown) + thin **LRA** (`VLV041035L-FP249` / `VG0832022D`) | Crisp haptic feel; recovers 2.5–3.5 mm pod length & 2.5+ mm height |
| **D5** | **AFE & Sensor Buses** | `AS7058` + `TMP119` shared on I²C Bus B (`TMP119` draws 17 µA on busy bus) | **`AS7058` on dedicated `SPIM22`** (2 MHz bring-up, `R301` `CSXN` pull-up **DNP** for SPI); **`TMP119` moved to quiet I²C Bus A** (2.2 kΩ pull-ups) | Faster FIFO burst reads, kills `TMP119` bus-traffic current/noise, meets `ADXL367` ≤120 ns SCL rise time; pin NCS with **nRF54L15 Erratum 8** (`0xC84`) fix |
| **D6** | **Offline Storage** | `W25Q256JW` 32 MB NOR (0.6–1.25 days raw PPG + accel; misses `BND-04`) | `Winbond W25N02JWZEIF` **256 MB (2 Gbit)** 1.8 V SLC NAND (`C2962014`) on **power-gated `+VSTORE` (`nPM1300 LDSW2`, `C210 = 2.2 µF`)** + `zephyr,deferred-init` / `PM_DEVICE` pin isolation | Delivers **10–14+ days** offline raw recording with **0 µA idle flash current** and zero `P2.05` back-powering between bursts |
| **D7** | **Errata & Pinmap** | `AVDD_EN` on `P1.12` (Erratum 100 shorting group); `PMIC_INT` on `P1.02/NFC1` (Q1/Q2 + DK rework) | `AVDD_EN` → `P0.02`, `VLED_EN` → `P0.04` (both Port 0 + 100 kΩ pull-downs); `PMIC_INT` → `P1.04` | Moves safety-critical power enables off Port 1 (Erratum 100 still covers `P1.04–P1.14` at low practical risk), frees NFC pins, kills `INFC_LEAK` & DK rework |
| **D8** | **Charging Front-End & ESD** | 20 V FETs behind 22.5 V `ESD551` clamp; earlier Rev D `+ / − / −` contact swap shorted reversible clip | Symmetric `E502 (−) / E501 (+) / E503 (−)` (4.8 mm pitch) → **`F501` Bourns `SF-0603F050-2`** (0.50 A 50 V upstream fuse) → **`D501–D503` Bourns `CDSOD323-T15C`** (±15 V bidir non-snapback TVS) → **`U10` ADI `LTC4368IDD-2#PBF`** (`LTC4368` input rating −40 to +100 V, 32 ms debounce, 6.05–6.72 V rising OV / 5.65–6.46 V recovery via 12.0 MΩ / 1.02 MΩ = 76.8 nA @ 1 V, 0.30–0.70 A dead-short threshold with nominal true-Kelvin `R514 = 0.10 Ω` directly between `Q501.D2` and `U10.9/8`, `C504 = 1 µF / 25 V` local `VOUT` bypass on `R514.2` load side + `C201` kept at `U2.21`) + **`Q501` Vishay `SQS966ENW-T1_GE3`** (60 V, ±20 V `V_GS`) + **`Q502` Diodes `DMN6075S-7`** (60 V, ±20 V `V_GS`, 1 kΩ gate feed) | Intended sustained wrong-adapter fault envelope is ±12 V ±10% (with `LTC4368` −40 to +100 V input rating providing margin under `D501–D503` transient clamping); preserves exact 0.50 A nominal breaker calibration (`0` shared sense-path copper, `0` vias on `CHG_SENSE`); ~70 mA typ / ~120 mA gate-current corner capacitor inrush before tolerance & load; clears downstream `VBUS` shorts (3–18 µs) and upstream TVS shorts (`F501`); fixes reversible clip polarity; **< 100 nA @ ±1 V (`BND-13`) pending assembled-board measurement in both polarities** |
| **D9** | **Debug & ESD** | 14 bare pogo pads, unprotected `TP101`, zero series R on SWD/UART | **Tag-Connect `TC2030-NL`** + DNP 4-pin EVT0 header + **100 Ω series ESD resistors** behind `ESD401`; `TP101` removed | Closes `nrf54l15.req.esd_pads` (`NOT MET`) and enables instant J-Link bring-up |
| **D10** | **RF Antenna & Stack** | `2450AT07A0100` (no published eff.) 1.8 mm from skin on 77%-dense 6L board | `Johanson 2450AT18D0100001E` (72% eff, 3.2 × 1.6 mm), `Epson FA-128 Q22FA12800025` (`2016`, 8 pF, **60 Ω max ESR**), `Murata LQM18PN4R7MFRL` (`0603` 0.55 Ω max 4.7 µH), **6-layer `JLC06101H-3313` (1.0 mm, Green, 0.090/0.090 mm)** | +6–8 dB wrist RF recovery, 2× HFXO ESR margin, low-DCR DC/DC, and `0`-via `F.Cu` 32 MHz + 32 kHz crystal routes |

---

## 2. Rev D `nRF54L15-QFAA` Pin Map

| Pin | Port | Net | Peripheral / Role | Notes |
|---|---|---|---|---|
| 23 | P0.00 | `UART_TX` | `UARTE30 TX` | 100 Ω series (`R508`) + `ESD401` (`D507`) |
| 24 | P0.01 | `UART_RX` | `UARTE30 RX` | 100 Ω series (`R509`) + `ESD401` (`D508`) |
| 27 | P0.02 | `AVDD_EN` | GPIO out | Controls `U7 TPS7A2018P`; external 100 kΩ pull-down `R317`; outside Port 1 Erratum 100 |
| 28 | P0.03 | `ACC_INT1` | `GPIOTE30` in | `U5 ADXL367` wake interrupt |
| 29 | P0.04 | `VLED_EN` | GPIO out | Controls `U9 TPS61299` 4.5 V boost; external 100 kΩ pull-down `R207`; outside Port 1 Erratum 100 |
| 1, 2 | P1.00/01 | `XL1`, `XL2` | LFXO | `Y102` 32.768 kHz (`ABS05-32.768KHZ-9-T`, 9 pF) |
| 3, 4 | P1.02/03 | NC | NFC1/NFC2 | Reserved / free (eliminates `INFC_LEAK` and DK rework) |
| 5 | P1.04 | `PMIC_INT` | `GPIOTE20` in | `U2 nPM1300 GPIO0` wake interrupt |
| 6 | P1.05 | `AFE_CS_N` | GPIO out | `U3 AS7058 CSXN` (`R301` **DNP** for SPI; optional I²C fallback site) |
| 7 | P1.06 | `AFE_INT` | `GPIOTE20` in | `U3 AS7058 INT` (push-pull) |
| 8 | P1.07 | `I2C_SDA` | `TWIM21 SDA` | Quiet Bus A (2.2 kΩ pull-up): `nPM1300 0x6B`, `ADXL367 0x1D`, `TMP119 0x48`, `DA7280 0x4A` |
| 9 | P1.08 | `I2C_SCL` | `TWIM21 SCL` | Dedicated P1 clock pin (2.2 kΩ pull-up → ≤120 ns rise time) |
| 37 | P1.09 | `AFE_SYNC` | GPIO/GPIOTE out | `U3 AS7058 EXTCLK_SYNC` (47 kΩ pull-down `R303`) |
| 38 | P1.10 | `AFE_MOSI` | `SPIM22 MOSI` | 22 Ω series (`R109`) → `AS7058 SDA_MOSI` |
| 39 | P1.11 | `AFE_SCK` | `SPIM22 SCK` | Dedicated P1 clock pin, 22 Ω series (`R108`) → `AS7058 SCL` (2 MHz bring-up; pin NCS with Erratum 8 fix) |
| 40 | P1.12 | NC | — | Unused (avoids Erratum 100) |
| 41 | P1.13 | `AFE_GPIO` | GPIO bi | `U3 AS7058 GPIO` (47 kΩ pull-down `R302`) |
| 42 | P1.14 | `AFE_MISO` | `SPIM22 MISO` | `U3 AS7058 MISO` |
| 12 | P2.01 | `SPI_SCK` | `SPIM00 SCK` | Dedicated P2 clock pin, 22 Ω series (`R102`) → `U6 W25N02JW CLK` |
| 13 | P2.02 | `SPI_MOSI` | `SPIM00 MOSI` | 22 Ω series (`R103`) → `U6 W25N02JW DI` |
| 15 | P2.04 | `SPI_MISO` | `SPIM00 MISO` | `U6 W25N02JW DO` |
| 16 | P2.05 | `MEM_CS_N` | `SPIM00 CSN` | 10 kΩ pull-up (`R402`) to `+VSTORE` (zero back-powering) |

---

## 3. Datasheet verification log

Checked against the makers' documents listed in [DATASHEETS.md](../../../docs/DATASHEETS.md).

1. **`SFH 7074` (`SFH_7074.pdf`, ams OSRAM v1.2, 2026-02-26):**
   - Replaced provisional footprint with verified `ams_SFH7074_12.0x4.1mm` (`E062.3010.219-05` p. 24: 12.0×4.1×0.8 mm, 10 pads 1.50×1.32 mm, 2.44 mm X-pitch, 2.32 mm Y-pitch, Pin 1 bottom-left CCW top view).
   - Verified 10/10 pins (p. 23): `PD1` & `PD2` are 3.27 mm² IR-cut PDs (50 pF @ 5 V, 400–660 nm) for ambient-immune Green PPG; `PD3` is 3.27 mm² broadband PD (8 pF @ 5 V, 400–1100 nm) for Red/IR SpO₂. Green `VF = 2.35 V typ / 2.8 V max` @ 20 mA (pulsed up to 300 mA). **Assembly note: MSL 4 (72 h floor life).**
2. **`DA7280-00FV2` (`DA7280_datasheet.pdf`, Renesas CFR0011-120-00 Rev 3.2):**
   - **Critical pinout fix applied** from Table 2 (p. 10) and Fig. 40 (p. 77): `1 GPI_2, 2 GPI_1, 3 GPI_0/PWM, 4 VDD, 5 OUTP, 6 GND_1, 7 GND_2, 8 OUTN, 9 VDDIO, 10 SDA, 11 SCL, 12 nIRQ`.
   - **No center exposed pad** on 12-pin FCQFN 3.0×3.0×0.84 mm (replaced provisional footprint with `Renesas_FCQFN-12_3x3mm_P0.65mm`, 12 pads 0.80×0.35 mm at ±1.35 mm; solid GND pour + vias under package joining pins 6 & 7 per Fig. 43). `CHIP_REV (0x00) = 0xBA` and `TOP_CTL1 (0x22)` confirmed.
3. **`TPS612994YBHR` (`TPS61299.pdf`, TI SLVSGS9G Rev Oct 2025):**
   - Verified `TI_DSBGA-6_YBH_1.29x0.90mm_P0.4mm` land pattern (`pp. 35–37`: 0.20 mm NSMD circles, 0.035 mm mask margin, `A1=VIN, B1=SW, C1=EN, A2=GND, B2=VOUT, C2=VSEL`). At `rot=90`, all 6 balls escape 100% on `F.Cu` with zero via-in-pad.
   - Confirmed `TPS612994` fixed **100 mA average input current limit** (80–120 mA), `VSEL = 14.7 kΩ` → **4.5 V (fast)**, <60 nA true shutdown, paired with active `TDK TFM201610ALM-1R0MTAA` (1.0 µH, 3.9 A Isat, 56 mΩ max).
4. **`2450AT18D0100001E` (`2450AT18D0100.pdf`, Johanson Rev 5.0):**
   - Verified `Johanson_2450AT18D0100_3.2x1.6mm` (4.0×6.0 mm keepout, `ANT_FEED` over solid `In1.Cu` GND ≤ 0.50 mm inside keepout). `C109` moved north of `L102` with a direct `F.Cu` local harmonic return strap to `U1.32` (`VSS_PA`) + `U1` EP per Nordic reference layout.
5. **`LTC4368IDD-2#PBF` + `SQS966ENW-T1_GE3` + `DMN6075S-7` + `CDSOD323-T15C` + `SF-0603F050-2` (`LTC4368.pdf`, `SQS966ENW.pdf`, `DMN6075S.pdf`, `CDSOD323-TxxC.pdf`, `Bourns_SF-0603F.pdf`):**
   - Verified all 5 footprints directly from maker drawings (`ADI_DFN-10-1EP_3x3mm_P0.5mm_DD10`, `Vishay_PowerPAK_1212-8W_Dual` wettable flank, `SOT-23`, `Bourns_SOD-323_CDSOD323`, `Bourns_SF-0603F_0603`). Drop-in thermal alt for `U10`: `LTC4368HDD-2#PBF`.
   - Exact KCL on `R511 = 12.0 MΩ 1% 0603` (75 V) / `R512 = 1.02 MΩ 1% 0402`: rising OV = 6.05–6.72 V (6.053–6.720 V), `OV_recover = 5.65–6.46 V` (> 5.50 V USB-C light-load max), 76.8 nA @ full 1.00 V (assembled-board < 100 nA at ±1 V in both polarities pending EVT0 measurement); `R502 = R503 = 510 kΩ` (`UV`/`~SHDN` tied to `IN`), `C502 = 220 nF` (~1.2 s auto-retry), `R513 = 22 kΩ` + `C503 = 1 nF 50 V` with `C_OUT = C504 (1 µF / 25 V local at R514.2) + C201 (1 µF at U2.21) = 2.0 µF` nominal → **~70 mA typical / ~120 mA at the 60 µA gate-current corner** for capacitor inrush before tolerance and load (`LTC4368.pdf` pp. 4, 7, 13, 18); true-Kelvin `R514 = 0.10 Ω 1% 0603` gives 0.30–0.70 A dead-short threshold with a nominal shunt (0.50 A nom / −30 mA reverse block). Intended sustained wrong-adapter fault envelope is ±12 V ±10%; −40 to +100 V is the `LTC4368` input rating.
6. **`TPS62821DLCR` + `TFM201610ALM-R47MTAA` (`TPS62821.pdf`, `TDK_TFM201610ALM.pdf`, `nPM1300_PS_v1.3.pdf` Fig. 63):**
   - Verified `Texas_DLC0008B_VSON-HR-8_2.0x1.5mm_P0.5mm` (`pp. 29–31`) and `TDK_TFM201610ALM_2.0x1.6mm` (0.47 µH, 5.8 A Isat, 32 mΩ max). `R202 = 205 kΩ 0.1%` / `R203 = 100 kΩ 0.1%` + `C209 = 120 pF C0G` sets `+1V8 = 1.830 V` nominal (1.808–1.852 V calculated steady PWM range with ±1% feedback and 0.1% divider) within the 1.75–1.95 V shared digital rail acceptance window; scope startup, power-save mode (PSM), and load steps on EVT0. 2× 10 µF Cout (`C206`, `C208`) + 100 nF (`C207`). `nPM1300 BUCK1` retired (`VSET1=GND`, `SW1=NC`, `VOUT1=+VSYS`).
7. **Battery cell:** Renata `ICP501421PS-01` (110 mAh min / 115 mAh typ) preferred, `ICP581323PA-01` (145 mAh) as the larger option.
8. **Sensors, Storage, Clocks, LDO, ESD & DC/DC Inductor (`ADXL367.pdf`, `W25N02JW.pdf`, `TMP119.pdf`, `TPS7A20.pdf`, `ESD401.pdf`, `ABS05.pdf`, `Epson_FA-128_Q22FA12800025.pdf`, `Murata_LQM18PN4R7MFRL.pdf`):**
   - **`ADXL367BCCZ-RL7` (`ADXL367.pdf`, ADI Rev 0):** Verified `CC-12-4` LGA-12 footprint (Fig. 67), `SCLK=GND` I²C / `ASEL=GND → 0x1D`, < 50 mV for ≥ 300 ms POR requirement (pp. 4–5, 57), `SOFT_RESET (0x1F = 0x52)` → STANDBY (Table 37 p. 37), and `STATUS (0x0B)` b7 `ERR_USER_REGS` + `STATUS2 (0x45)` b7:6 `ERR_FUSE_REGS`/`FUSE_REFRESH` (Table 75 p. 54).
   - **`W25N02JWZEIF` (`W25N02JW.pdf`, Winbond Rev A):** Verified 1.70–1.95 V `VCC`, `EF BF 22h` JEDEC ID (p. 27), and `/CS` pull-up tracking `VCC` (`+VSTORE`, p. 11).
   - **`TMP119AIYBGR` (`TMP119.pdf`, TI SNIS236):** Verified `YBG` DSBGA-6 land pattern (0.4 mm pitch, `Ø0.23 mm` pads, p. 43), `ADD0=GND → 0x48`, and Device ID `0x2117`/`0x0117`.
   - **`TPS7A2018PDQNR` (`TPS7A20.pdf`, TI) & `ESD401DPYR` (`ESD401.pdf`, TI):** Verified `X2SON-4` pinout (150 Ω active output discharge on 2 µF makes the 5 ms power-down wait `≫ τ`) and ±24 kV contact / ±30 kV air ESD diode ratings.
   - **`Q22FA12800025` (`Epson_FA-128_Q22FA12800025.pdf`, `FA-128_E_Ver1.3`), `ABS05-32.768KHZ-9-T` (`ABS05.pdf`, Abracon Rev 08-31-26), & `LQM18PN4R7MFRL` (`Murata_LQM18PN4R7MFRL.pdf`, `JELF243B_0033F-01`):** Verified `FA-128` `#1/#3 X'tal, #2/#4 GND` (32.000 MHz, `CL = 8 pF`, `ESR ≤ 60 Ω`, `C1 = 2.48 fF`, `C0 = 0.70 pF`, ±10 ppm), `ABS05` 9 pF (0.5×1.0 mm pads at ±0.55 mm), and `L101` 4.7 µH ± 20% (`0.44 Ω ± 25% = 0.55 Ω max`, `SRF ≥ 40 MHz`, 620 mA). Cross-check against Nordic's internal-cap equation `CL = (C1'·C2')/(C1'+C2')` with `C1' = C_INT + C_pcb1` gives 15000 fF (`Y101`) and 17000 fF (`Y102`) are per-pin `C_INT` values (`2·CL − C_pcb`), with `FA-128` pullability `−8.2 ppm/pF` of `C_INT` (±1 pF stray = ±8.2 ppm vs. BLE ±30/±40 ppm); trim sweeps remain gated in `BRINGUP.md`.

### Routed EVT0 PCB & Fabrication Status (`hardware/band/band-d/fab/`)
- **Board & Stackup:** 46.0 × 24.0 × 1.0 mm (`r = 1.5 mm`), **6-layer JLCPCB `JLC06101H-3313` (Green soldermask)** with explicit `(stackup ...)` dielectric thicknesses (0.0994 mm L1–L2 / 0.109 mm L3–L4 prepreg, `Er = 4.1`, ENIG, POFV 0.25/0.15 mm, strict 0.090/0.090 mm min trace/space, 0.25 mm min hole-to-hole) propagated into `band-d-job.gbrjob` and included in `band-d-evt0-gerbers.zip`.
- **Authoritative KiCad 10.0.8 DRC + Schematic Parity:** **0 non-lib errors, 0 design warnings, 0 unconnected items, 0 schematic-parity issues** (`kicad-cli pcb drc --refill-zones --schematic-parity --severity-all`, explicitly permitting only the intentional no-paste DNP `lib_footprint_mismatch` warnings on `C112` and `R301` while preserving all paste checks).
- **Pre-Fab Automated Assertions (`export_band_d_fab.py`):** Verifies `E502 (−) / E501 (+) / E503 (−)` physical polarity & center-positive continuity through `F501`; **2D copper-geometry true-Kelvin isolation of `U10.9 (SENSE)` → `R514.1` and `U10.8 (VOUT)` → `R514.2` (`0` vias on `CHG_SENSE`, built-in negative self-test catching mid-segment sense/load bridges outside the shunt pads, `C504` local `VOUT` bypass < 2.0 mm from `R514.2` + GND via < 1.2 mm)**; 0.0994 mm dielectric in `.gbrjob`; `C109.2 → U1.32` `F.Cu` RF return; < 1.2 mm `D301.9` `+VLED` bypass via; `0`-via `F.Cu` `Y101`/`Y102`/`U9.C2`; **zero qualifying `In2/In3` parallel runs longer than 0.30 mm within 0.18 mm centerline separation for the listed analog/aggressor nets (on the released board, `BIOZ1` and `LED_G` run parallel for 0.678 mm at 0.217 mm centerline separation — keep the LED-on/off BioZ noise test on EVT0)**; zero paste on DNP `C112`/`R301` & 6 hand-soldered springs; and 1:1 BOM/CPL parity.

### Open questions, and good places to help

The first Rev D boards have not been built yet. These points come from datasheets and calculation and still need a measurement:

- **AS7058A over SPI.** How `CSXN` is sampled at power-up, and the byte order on DS001077 p. 66, where the text and Figs. 59 and 60 disagree. The bench tests used I²C. Fallback: fit `R301` and run the chip on I²C.
- **Waking a flat battery.** Whether the cell's protection circuit releases at the 6.4 mA trickle setting within the charger's 10-minute limit.
- **Charging-contact leakage.** Target is under 100 nA at ±1 V. The LTC4368 datasheet gives no input current below 2.5 V.
- **Supply rails and antenna.** Startup, load steps and tuning on a real board and wrist.

### Bench checks for assembled boards

The first-board procedure, with expected values and pass criteria, is in [BRINGUP.md](../../../firmware/band/BRINGUP.md). Build targets and host tests are in the [firmware README](../../../firmware/band/README.md).
