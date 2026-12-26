# Health Band: requirements and architecture (Rev D)

Requirement numbers (`BND-xx`) are used across the docs and test guides. **EVT0** is the first engineering build, **DVT** is the refined build that follows it, and **DNP** marks a part left off the board. Numbers marked pending or target have not been measured yet.

---

## 1. What it is

A screenless wrist band you can simply wear, or fully own. It is designed to measure heart rate, HRV, SpO₂, skin temperature and motion continuously, take a single-lead ECG with synchronized PPG for pulse arrival time and blood pressure trends, and sense BioZ and EDA. Hardware, firmware and data formats are open, with no subscription.

Raw signals are always available (`BND-22`, `BND-25`), so any algorithm can be re-run on old data.

---

## 2. Core Hardware Architecture (Rev D / EVT0)

```
  Charging Contacts (E502 CHG- / E501 CHG+ / E503 CHG-, 4.8 mm symmetric pitch, Harwin S7241-45R)
        │  F501 (0.50 A 50 V fuse) -> D501-D503 (CDSOD323-T15C ±15 V bidir TVS)
        │  -> U10 (ADI LTC4368-2, IC input rating -40..+100 V; ±12 V ±10% fault env, 6.05-6.72 V OV,
        │     0.30-0.70 A nominal-shunt breaker) + Q501 (SQS966ENW) + Q502 (DMN6075S-7 60 V CHG- FET)
        ▼
  ┌───────────────────────────────────────────────────────────────────────────────────┐
  │ U2 Nordic nPM1300-QEAA (QFN32) · 32-800 mA Charger · 200 mA/1 A VSYS · Fuel Gauge │
  │   ├─ BUCK1/BUCK2 retired (VSET1/2=GND, VOUT1/2=+VSYS per Nordic Fig. 63)         │
  │   ├─ +VSYS ──► U11 TI TPS62821DLCR (+1V8: 1.75-1.95 V window; 1.808-1.852 V PWM) │
  │   │              ├─► U1 nRF54L15 · U4 TMP119 · U5 ADXL367 · U3/U8 I/O            │
  │   │              └─► U2 LDSW2 (+VSTORE, gated 1.83 V) ──► U6 W25N02JW (256 MB)   │
  │   ├─ +VSYS ──► U9 TI TPS612994YBHR (95 nA boost, 100 mA input lim -> 4.5 V VLED) │
  │   ├─ +VSYS ──► U7 TI TPS7A2018P (+1V8A low-noise LDO for AS7058A)                │
  │   └─ +VSYS ──► U8 Renesas DA7280 (I2C 0x4A) -> LRA M201                          │
  └───────────────────────────────────────────────────────────────────────────────────┘
        │
        ├─ SPIM00 (P2.01/02/04/05) ──► U6 W25N02JWZEIF (256 MB SLC NAND, +VSTORE gated)
        ├─ SPIM22 (P1.11/10/14/05) ──► U3 AS7058A (PPG/ECG/BioZ/EDA)
        │                                ├─ D301 ams OSRAM SFH 7074 (G/R/IR + 3 PDs + barrier)
        │                                └─ E1, E2, REF (316L plates on springs) + E3 (top bezel)
        ├─ TWIM21 (P1.08/07, 2.2k) ──► Quiet Bus A: nPM1300 (0x6B), ADXL367 (0x1D),
        │                                           TMP119 (0x48, under REF plate), DA7280 (0x4A)
        └─ RF (50 Ohm 6L JLC06101H) ──► AE101 Johanson 2450AT18D0100 (72% eff, 6.0x4.0 mm keepout)
```

---

## 3. System Requirements (`BND-xx`)

### Power, Battery & Charging
| ID | Requirement | Rev D Implementation / Target |
|---|---|---|
| **BND-01** | Research default schedule runtime: **≥14–18 days** at 80% aged cell capacity | Renata `ICP501421PS-01` (110 mAh min / 115 mAh typ, preferred long-life SKU) or `ICP581323PA-01` (145 mAh), 4.20 V normal / 4.10 V warm (+38 °C), 4.28 V ± 25 mV PCM OVP; 0 µA gated flash idle; 95 nA boost Iq; record wrist PPG untethered on battery and replay on `nRF-PPK2` at the bench |
| **BND-02** | Continuous 64 Hz raw PPG + accel runtime: **≥10 days** at 80% capacity | **367 µA total** ten-day minimum-capacity target (110 mAh min × 80% / 240 h), or **~361 µA at the board** after ~6 µA pack-protection draw and before self-discharge (383 µA typical-capacity budget for 115 mAh typ); high-efficiency `SFH 7074` + `TPS612994` (100 mA avg input limit, 4.5 V fast) headroom down to 3.0 V cutoff |
| **BND-03** | Full charge in ≤120 min (target ≤90 min); charges from USB-C chargers and iPhone | `nPM1300` 32–800 mA charger (64 mA EVT0 bring-up, `0.5 C`–`1 C` qualified after enclosed pouch-temperature test) + `LTC4368-2` (−40 to +100 V `LTC4368` input rating; ±12 V ±10% intended sustained wrong-adapter fault envelope; 6.05–6.72 V rising OV; 0.30–0.70 A dead-short threshold with nominal 0.10 Ω shunt; **~70 mA typ / ~120 mA at 60 µA gate-current corner** cap inrush before tolerance & load) + `SQS966ENW` + `DMN6075S-7` + `F501` 0.50 A fuse + USB-C clip with independent 5.1 kΩ `Rd` resistors |
| **BND-13** | Charging contacts on pod edge (not skin face), recessed ≥0.3 mm, isolated off-charger (<100 nA @ ±1 V, ≥1 MΩ between contacts) | Potted 316L pins + symmetric `− / + / −` internal SMD springs (`E502 / E501 / E503`) + `F501` (`SF-0603F050-2`) + `D501–D503` (`CDSOD323-T15C`, ±15 V bidir) + `LTC4368-2` (13.02 MΩ OV divider = 76.8 nA @ full 1 V) + `Q502` (`DMN6075S-7`) — **< 100 nA at ±1 V pending assembled-board measurement in both polarities with battery installed** |

### Storage, Connectivity & SDK
| ID | Requirement | Rev D Implementation / Target |
|---|---|---|
| **BND-04** | Offline storage: **≥7 days** continuous raw PPG + motion + snapshots, and ≥30 days features | `Winbond W25N02JWZEIF` **256 MB (2 Gbit)** 1.8 V SLC NAND on `+VSTORE` + lossless delta-Rice compression (firmware strictly enforces `EF BF 22` density gate; verify real cadence & compression ratio on EVT0) |
| **BND-16** | BLE range **≥3 m** on the wrist in both orientations | `Johanson 2450AT18D0100` (72% eff.) on controlled 50 Ω **6-layer `JLC06101H-3313`** feed (0.16 mm over 0.0994 mm L1–L2 prepreg, `C109` local `F.Cu` return to `VSS_PA`); production dual-PCB places antenna 7–8 mm above skin |
| **BND-22** | Single Zephyr/SDK codebase, configured by build options | Unified `firmware/band/` (`healthkit_band_d`) |
| **BND-23** | Algorithms versioned independently; raw inputs retained (`BND-25`) | Immutable versioned blocks exported as EDF+ / Parquet with monotonic timestamps, SQI, and motion context |
| **BND-25** | Keep raw data: every reading an algorithm uses is stored raw with its signal-quality figures, so any result can be recomputed later | Raw blocks stored next to derived values |

### Sensing, Biocompatibility & Mechanics
| ID | Requirement | Rev D Implementation / Target |
|---|---|---|
| **BND-05** | Pod form factor: compact back-of-wrist capsule (EVT0 relaxed 6-layer 46×24 mm bring-up board → miniaturized production dual-PCB) | Thin 3.2–3.5 mm LRA + narrow 4.1 mm `SFH 7074` + Renata `ICP501421PS-01` (5.4 mm max after 500-cycle swelling) recover length/height over earlier single-board pod |
| **BND-08** | Water resistance: **IP67 minimum, IP68 target** (shower & hand-washing) | Single flat glass optical window over `SFH 7074` + potted 316L charging pins + removable PCB on internal springs |
| **BND-11** | Optical accuracy: resting HR MAE ≤3 bpm; overnight RMSSD within ±10% on ≥80% of nights; SpO₂ ARMS ≤4% across skin tones | `SFH 7074` internal optical barrier + `TPS612994` 4.5 V rail (100 mA avg input limit + 4× 22 µF `0603` bulk for pulsed LED peaks) + `AS7058A` AAOC |
| **BND-14** | ECG electrodes (`E1 ≥30 mm²`, `E2`, `REF`, `E3`) in the same bare biocompatible metal (±300 mV DC offset max) | Bare 316L stainless steel first (`E1, E2, REF` on `Harwin S7241-45R` springs beside `SFH 7074`; `E3` top bezel) |
| **BND-15** | EU REACH nickel-release limit (`≤0.5 µg/cm²/week`) and ISO 10993-5/-10 on all skin-contact materials | Certified 316L / titanium / medical-grade polymer & glass; no nickel-under-gold exposed to skin in production |
| **BND-19** | High-rate PPG snapshots (≥250 Hz, 30 s) + synchronized accelerometer + skin temp for cuffless BP research (`BND-21`, `BND-27`) | `AS7058A` on `SPIM22` (2 MHz bring-up, up to 8 MHz after SI check) + `ADXL367` + `TMP119` thermally bonded under `REF` plate |
| **BND-21** | Cuff calibration: reference blood pressure readings (systolic, diastolic, time, posture, cuff model) are stored and linked to the nearest ECG reading and snapshots. A calibration is at least three readings from a validated upper-arm cuff, and its date is kept | App and data format; planned |
| **BND-26** | Every snapshot carries posture, stillness, skin temperature and a contact measure (optical DC level and pulse amplitude) | `ADXL367` + `TMP119` + `AS7058A`; planned firmware |
| **BND-27** | The blood pressure estimator is judged by person, never by time window, beside a simple baseline. Targets: mean error within ±5 mmHg and standard deviation under 8 mmHg on static, stability and change tests | Method in the [research note](research/blood-pressure.md) |


---

## 4. Where it goes next

1. **Rev D boards:** build the first 46 × 24 mm boards and work through [BRINGUP.md](../firmware/band/BRINGUP.md).
2. **Wearable pod:** shrink the proven circuit onto a smaller stack inside a sealed metal pod, with a glass optical window and stainless skin electrodes.
3. **Software:** Bluetooth streaming, on-device recording, open file export and our algorithms, with an open interface for yours.
