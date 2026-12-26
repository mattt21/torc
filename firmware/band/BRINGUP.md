# First power-up of a Rev D board

This is the procedure for an assembled board: inspect it, power it, flash it, then work through the measurements. Expected values come from the schematic, the datasheets and the tested firmware. No Rev D board has been built yet, so write down what you measure next to each one, and [share it](../../CONTRIBUTING.md).

**You need:** a current-limited bench supply, multimeter, oscilloscope, nRF54L15-DK as the programmer, and a Tag-Connect TC2030-NL cable. The later gates also use a current probe, source-measure unit, thermal chamber and ESD gun.

Take **one board** through all the steps in order before powering the rest. Stop at the first failure.

---

## Safety rules: read before connecting power

1. **Cell polarity (`J201` / `BT1`) has NO reverse-polarity protection.** Always measure cell leads with a DMM before plugging or soldering. `J201` Pin 1 = `GND (−)`, Pin 2 = `VBAT (+)` (verify against F.SilkS `−` / `+` marks). Never connect a bench supply and a cell to `VBAT` simultaneously, and never exceed 4.20 V on `VBAT`.
2. **Never enable `VLED_EN` (`P0.04`) while `VBUS` is present or while `AVDD_EN` (`P0.02`) is low.** `U9` (`TPS612994YBHR`) disables input current limiting in pass-through (`VSYS > 4.5 V` on USB), and `AS7058A` DS001077 Table 4 forbids `V_VCSELS < V_AVDD`. Always power up `AVDD_EN → +1 ms → VLED_EN` and power down `AVDD_EN = 0 → +5 ms active discharge → VLED_EN = 0`.
3. **Never fit `R301` on SPI builds or paste `C112` (RF shunt tuning).** Both are DNP. R301 pulls CSXN high for the proposed I²C fallback.
4. **Bench supplies on `VBAT` cannot sink charge current.** Keep `CONFIG_BAND_SELFTEST_ENABLE_CHARGING=n` whenever powering `VBAT` from a unidirectional supply (most bench supplies). Any test with the charger enabled requires either a source/sink battery simulator or a Renata-qualified cell (`ICP501421PS-01` or `ICP581323PA-01`).
5. **Charging contacts (`E502 − / E501 + / E503 −`):** The intended sustained wrong-adapter fault envelope is ±12 V ±10% behind `F501` (0.50 A fuse) and `D501–D503` (±15 V bidir TVS), feeding `U10` (`LTC4368-2`, whose **`LTC4368` input rating is −40 to +100 V**), `Q501` (`SQS966ENW`), and `Q502` (`DMN6075S-7`), with 6.05–6.72 V rising OV cutoff and 0.30–0.70 A dead-short threshold with a nominal `R514 = 0.10 Ω` shunt (0.50 A nominal). Still verify normal 5.0 V charging with a 200 mA current-limited supply before running fault-injection tests in §7.

---

## Connectors and test points

| Ref | Side | Type | Pin / Net Map |
|---|---|---|---|
| `J501` | `B.Cu` | Tag-Connect `TC2030-NL` (SWD) | `1 = +1V8`, `2 = SWDIO` (`R506`/`D504`), `3 = RESET` (`R112`/`D506`), `4 = SWDCLK` (`R507`/`D505`), `5 = GND`, `6 = NC` |
| `J502` | `F.Cu` | `1×4 1.27 mm` vertical header | `1 = UART_TX` (`P0.00`), `2 = UART_RX` (`P0.01`), `3 = SHPHLD` (`U2`), `4 = GND` (all ESD-protected) |
| `TP517–TP524` | `B.Cu` (top edge) | 1.0 mm ENIG test pads (3.0 mm pitch) | `TP517 = +1V8`, `TP518 = VBAT`, `TP519 = VBUS`, `TP520 = GND`, `TP521 = +1V8A`, `TP522 = +VLED`, `TP523 = +VSYS`, `TP524 = +VSTORE` |
| `E502 / E501 / E503` | `F.Cu` (top edge) | `Harwin S7241-45R` springs (4.8 mm pitch) | **`E502` (left, `x=12.60`) = `CHG−`**, **`E501` (center, `x=17.40`) = `CHG+`**, **`E503` (right, `x=22.20`) = `CHG−`** |
| **`J201` / `BT1`** | `F.Cu` (left edge) | `JST-SH` 2-pin / LiPo solder pads | `J201`: Pin 1 = `GND (−)`, Pin 2 = `VBAT (+)` · `BT1`: Pad 1 = `VBAT (+)`, Pad 2 = `GND (−)` |

---

## 1. Visual Inspection (Microscope, Both Sides, Unpowered)

| Check | Failure Consequence |
|---|---|
| `U3` (`AS7058A-BWLM` WLCSP-42) & `U9` (`TPS612994YBHR` DSBGA-6) ball A1 marks | Rotated BGA/WLCSP: **do not apply power** |
| Pin 1 orientation on `U1` (`nRF54L15`), `U2` (`nPM1300`), `U6` (`W25N02JWZEIF`), `U7` (`TPS7A2018P`), `U8` (`DA7280`), `U10` (`LTC4368-2` `DD10`), `U11` (`TPS62821DLCR`), `Q501` (`SQS966ENW`), `Q502` (`DMN6075S-7`), `U4` (`TMP119`), `D301` (`SFH 7074`) | Wrong orientation: do not power |
| `C112` and `R301` are **empty** (DNP, flat clean ENIG pads, no paste) | Fitted `R301` changes the intended SPI startup bias |
| `F501` (`SF-0603F050-2`), `D501–D503` (`CDSOD323-T15C`, bidirectional — no polarity band), `L201` (0.47 µH TDK), `L202` (1.0 µH TDK), `L101` (4.7 µH), `R202` (205 kΩ), `R203` (100 kΩ), `C209` (120 pF) | Wrong `R202`/`R203` shifts `+1V8` outside 1.75–1.95 V |
| `E301/E302/E304/E501–E503` pads clean & paste-free (hand-solder springs only after electrical bring-up) | Solder bumps prevent flat spring seating |
| No solder bridges on 0.40 mm (`U1`, `U3`, `U9`) or 0.50 mm (`U2`, `U10`, `U11`) pads | Short circuit |

---

## 2. Unpowered Resistance & Polarity Checks

Black lead on `TP520` (`GND`). Wait for capacitive rails to settle.

| Measurement | Expected | Stop If |
|---|---|---|
| `TP518` (`VBAT`) → `GND` | High, climbing | < 1 kΩ steady |
| `TP523` (`+VSYS`) → `GND` | High, climbing | < 1 kΩ steady |
| `TP517` (`+1V8`) → `GND` | High, climbing (~32 µF bulk, ~305 kΩ `R202+R203`) | < 10 kΩ steady |
| `TP521` (`+1V8A`) → `GND` | High (`U7` internal discharge) | < 100 Ω |
| `TP522` (`+VLED`) → `GND` | ~510 kΩ (`R209` low-bleed) after 66 µF settles | < 10 kΩ steady |
| `TP524` (`+VSTORE`) → `GND` | High, climbing | < 1 kΩ steady |
| `TP519` (`VBUS`) → `GND` | ~100 kΩ (`R501`) | < 50 kΩ |
| Rail-to-rail (`+1V8` ↔ `+VSYS`, `+1V8` ↔ `+1V8A`, `+VLED` ↔ `+VSYS`, `VBAT` ↔ `+VSYS`) | High | Near 0 Ω |
| **Charge spring polarity check (`E502/E501/E503`)**: `E502` ↔ `E503` | < 0.5 Ω (outer contacts tied on `CHG−`) | Open (> 2 Ω) |
| `E501` (center) ↔ `F501.2` (`CHG_P`) | ~0.3 Ω (through `F501`) | Open or shorted to `E502`/`E503` |
| `E501` ↔ `E502`/`E503` | High (> 10 MΩ both polarities; `R511+R512 = 13.02 MΩ` behind `Q502`) | < 1 MΩ |

---

## 3. First Power-Up (No Cell, Blank MCU)

1. Set bench supply to 3.80 V, current limit 50 mA, output **OFF**.
2. Solder short leads to `TP518` (`VBAT +`) and `TP520` (`GND −`).
3. Put an oscilloscope on `TP517` (`+1V8`), single-shot rising trigger at 1.0 V.
4. Enable output and verify:

| Signal | Expected | Action If Wrong |
|---|---|---|
| Supply current | < 10 mA steady | At 50 mA limit: **power off immediately**, inspect for hot component |
| `TP523` (`+VSYS`) | ~3.75–3.80 V | 0 V: pulse `J502.3` (`SHPHLD`) to `GND` briefly to exit ship mode |
| `TP517` (`+1V8`) | **1.830 V nominal** (1.808–1.852 V calculated steady PWM; acceptance window 1.75–1.95 V across startup, PSM, and load steps) | < 1.75 V or > 1.95 V (or steady PWM outside 1.808–1.852 V): check `U11` (`TPS62821DLCR`), `L201` (0.47 µH), `R202` (205 kΩ), `R203` (100 kΩ), `C209` (120 pF) |
| `TP521` (`+1V8A`) | 0.00 V (`R317` 100 kΩ pull-down holds `U7` off) | > 0.1 V: stop, check `U7` / `P0.02` |
| `TP522` (`+VLED`) | 0.00 V on cold-discharged start (`R207` 100 kΩ pull-down holds `U9` in 60 nA shutdown; note `R209 = 510 kΩ` passive decay from `4.5 V → 0.1 V` across nominal 66 µF with no sensor load is ~128 s, so distinguish cold start from quick restart) | > 0.1 V on cold start: stop, check `U9` / `P0.04` |
| `TP524` (`+VSTORE`) | 0.00 V (`U2 LDSW2` boot-off) | > 0.1 V: check `U2` |
| `TP519` (`VBUS`) | 0.00 V | > 0.1 V: check `U10` / `Q501` |

---

## 4. Connect Programmer (`J501` Tag-Connect `TC2030-NL`) & Flash

1. Connect `TC2030-IDC-NL` cable + 10-pin Cortex adapter to `nRF54L15-DK` **P19 (Debug Out)**. Keep cable < 10 cm. Do **not** feed power from the DK.
2. Verify the target is the pod (not the DK's own chip) via `nrfutil device device-info` (turning off the pod bench supply must break the target read).
3. From the repo root, inside your nRF Connect SDK environment, build and flash the default (non-charging) self-test firmware using the pinned **`nRF Connect SDK v3.4.2` (LTS)** / **Zephyr `4.4.2`** / **Zephyr SDK `1.0.1`** toolchain (verified to include `nrfx_spim` **nRF54L15 Erratum 8** and `nordic,npm13xx` `active-discharge` support; compile-time `BUILD_ASSERT` guards enforce `nordic,npm1300` on pod builds and `nordic,npm1304` on DK kit builds):

```bash
west build -p always -b healthkit_band_d/nrf54l15/cpuapp firmware/band -d /tmp/band-build-pod -- -DBOARD_ROOT=$(pwd)/firmware/band
west flash -d /tmp/band-build-pod --recover
```

---

## 5. Run Boot Self-Test (RTT & Optional `J502` 1.8 V UART)

Open J-Link RTT Viewer on `nRF54L15_M33` (or connect a 1.8 V USB-UART adapter to `J502` pin 1 TX, pin 2 RX, pin 4 GND at `115200 8N1`). Keep the board still at 15–35 °C, and **place a matte white card or fingertip over `D301` (`SFH 7074`)** during default pod bring-up so the pod SPI Green PPG optical delta check (`CONFIG_BAND_POD_PPG_REQUIRE_DELTA=y`) can pass (set `-DCONFIG_BAND_POD_PPG_REQUIRE_DELTA=n` only for bare open-air debugging with no target).

| Self-Test Line | Expected PASS Condition |
|---|---|
| `pmic.present` / `pmic.revision` | `nPM1300` answers at `0x6B` |
| `pmic.buck1` & `pmic.buck2` | **Both OFF** (`VSET1/2 = GND`; `U11 TPS62821DLCR` supplies `+1V8`) |
| `pmic.ldsw2` | `+VSTORE` configured as load switch (`LDOSEL=0`), soft-start ON (`LDSWCONFIG` bit 1 = `0`), **active discharge ON** (`LDSWCONFIG` bit 7 = `1`, `nPM1300 PS v1.3` p. 83), `GPISEL=0`, OFF at entry |
| `chg.config` | **4.20 V normal / 4.10 V warm**, 64 mA, **200 mA discharge limit** (`MSB=42, LSB=0`), **10 kΩ NTC** |
| `chg.ntc_window` | +11 / +11 / +38 / +42 °C (`codes 651, 651, 392, 360 ± 1`; Zephyr `npm13xx_charger.c` integer-truncates +38 °C to `392` vs `393` rounded) |
| `chg.ntc_monitor` / `chg.disabled` / `chg.error` | NTC monitor active (`DISABLENTC=0`), charger OFF (default build), `BCHGVBATLOWCHARGE=0` (except opt-in Gate 1C UVP recovery), no latched error |
| `i2c.bus_a` | Exactly `0x1D` (`ADXL367`), `0x48` (`TMP119`), `0x4A` (`DA7280`), `0x6B` (`nPM1300`) |
| `accel.id` / `accel.status` / `accel.sample` | Pre-init `SOFT_RESET (0x1F=0x52)` on Pass 1 only; `AD 1D F7`; post-init `STATUS` b7 (`ERR_USER_REGS`) and `STATUS2 (0x45)` b7:6 (`ERR_FUSE_REGS \| FUSE_REFRESH`) all `0`; ~1 g magnitude (0.7–1.3 g) |
| `temp.id` / `temp.sample` | `0x2117` (`TMP119`), 5–50 °C |
| `haptic.id` / `haptic.mode` | `CHIP_REV 0xBA`, `TOP_CTL1[3:0] == 0x00` (`IDLE` 0.36 µA, `STANDBY_EN == 0` & `OPERATION_MODE == 0`; normal runtime enforces LRA/VLED interlock) |
| `afe.power` / `afe.id` / `afe.ppg` | On battery (`VBUS` absent): `AVDD_EN → +1 ms → VBUS re-read → VLED_EN`, `SILICON_ID 0x92` over `SPIM22` using **`DS001077` Figs. 59–60 framing (`{reg, 0x80, 0}` / `{reg, 0x00, val}` / `{0xFD, 0x80, 0, 0, 0}`)** strictly verified before any SPI write (on ID failure, executes one read-only prose-order diagnostic probe `{0x80, 0xEC, 0}` and logs `afe.spi_diag` while keeping writes blocked), then unified pod SPI Green PPG burst (`PPG1_PDSEL1 = 0x03` summing `PD1+PD2`, `VCSEL_CFG=0xC0`, `sinc_randext_en=0`, `STATUS_LED led_lowvds==0`, `STATUS_SEQ` clean, `band_afe_vbus_guard()` polled throughout, `CONFIG_BAND_POD_PPG_CYCLES=1`, reflective card/finger target required when `CONFIG_BAND_POD_PPG_REQUIRE_DELTA=y`), then `AVDD_EN=0 → +5 ms → VLED_EN=0`. **On `VBUS` (or live `VBUS` abort):** rails stay inhibited/shut down safely and firmware emits **`SKIP afe.*`** so a VBUS-inhibited run never false-passes as `SELFTEST RESULT: PASS`. *(Kits target `CONFIG_BAND_TARGET_KITS=y`: `TWIM22` I²C `0x55` to `MIKROE-6851` Click v102 — `PPG1_PDSEL1 = 0x02`, 3× LED-OFF/LED-ON 32-sample cycles; use `KIT_WIRING.md` Stage 0 Click-only or Stage 1 Bus-A-only configs as appropriate.)* |
| `flash.power` / `flash.id` / `flash.power_off` | `+VSTORE` ON as switch (`0x04`), **`W25N02JW` (`EF BF 22`, 256 MB)** verified strictly (`W25N01JW` `EF BC 21` FAILS), SPI isolated, `+VSTORE` confirmed OFF (`0x00`) |
| `SELFTEST RESULT` | `PASS` (0 failures, 0 skips — requires battery run with `VBUS` absent for pod optical pass) |

---

## 6. Connect Renata Cell (`ICP501421PS-01` or `ICP581323PA-01`)

Only after §§1–5 pass completely:

1. **Disconnect bench supply, J-Link, and UART** so the board floats completely.
2. Measure cell voltage (3.0–4.2 V) and polarity with a DMM. Confirm `BT1` Pad 1 (`+`) ↔ `TP518` (`VBAT`) and Pad 2 (`−`) ↔ `TP520` (`GND`) continuity.
3. Solder black lead (`−`) first, then red lead (`+`). Measure `TP518` (`VBAT`) and `TP517` (`+1V8 = 1.83 V`).
4. Do **not** leave a cell connected long-term on self-test firmware (which never enters deep sleep or low-battery cutoff).

---

## 7. Measurements to complete before the next revision

Each gate checks one design decision on real hardware. Keep the scope captures and readings with your results.

### Gate 1 — Charge Startup & `Q502` Bootstrap (Split Into Cold Depleted-Pack & Valid-Window Ramp)
- **Gate 1A — Cold Depleted-Pack Bootstrap (0 °C, 0 V pack, charging inhibited by 11 °C NTC cutoff):**
  - **Setup:** Chill board to 0 °C in environmental chamber / cold pack with a **depleted or PCM-disconnected (0 V `VBAT`)** cell simulator on `BT1`. Apply 4.75 V (worst-case USB-C clip minimum) across `E501 (+)` and `E502/E503 (−)`.
  - **Capture:** Scope `Q502` `V_GS` (**`CHG_NG` to `GND`** — single-ended if clip supply floats, or differential probe if ground-referenced; do **not** measure `CHG_NG` to `CHG_N`, which is `V_GD`), `Q502` `V_DS` (`CHG_N` to `GND`), input current in `E501`, `TP519` (`VBUS`), and `TP523` (`+VSYS`) from clip touch through the `LTC4368-2` 32 ms debounce.
  - **Pass criteria:** Clean monotonic `Q502` bootstrap and `U10` startup into regulation without oscillation; `nPM1300` detects `VBUS` and brings up `+VSYS` while keeping battery charging inhibited (`T < 11 °C` cold cutoff). Capture clip-insertion input current and `VBUS` ringing together (`C_OUT = C504 + C201 = 2.0 µF` nominal, `C503 = 1 nF` → **~70 mA typical / ~120 mA at the 60 µA gate-current corner** for capacitor inrush before tolerance and load).
- **Gate 1B — Valid-Window Charge Startup & Current-Step Ramp (25 °C, plus optional 15 °C):**
  - **Setup:** Repeat at 25 °C (and optionally 15 °C, inside the +11..+38 °C charge window) with a valid 3.0 V pack on `BT1` and 4.75 V across `E501 (+)` / `E502 (−)`.
  - **Capture:** Scope `Q502` `V_GS` (`CHG_NG` to `GND`), `Q502` `V_DS` (`CHG_N` to `GND`), `E501` input current, and `TP519` (`VBUS`) from clip insertion through 64 mA and target production charge-current steps (`0.5 C–0.8 C`).
  - **Pass criteria:** `Q502` remains fully enhanced (`V_DS < 50 mV` at full charge current), `VBUS` ringing stays well below `U10` rising OV (6.05–6.72 V) and `nPM1300` limits, and `nPM1300` enters clean CC regulation without nuisance breaker trips.
- **Gate 1C — PCM-Tripped UVP Pack Revival (25 °C, Real Renata Pack):**
  - **Setup:** Drive a real Renata `ICP501421PS-01` pack gently into PCM UVP (verified `VBAT ≈ 0 V` under board load). Build pod self-test with `-DCONFIG_BAND_SELFTEST_ENABLE_CHARGING=y -DCONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY=y -DCONFIG_BAND_SELFTEST_REPEAT_S=5` (keeps `vbatlow-charge-enable;` omitted from DTS and arms `BCHGVBATLOWCHARGE` `0x03:0x50=1` ONLY with `VBUS` present, valid voltage read < 2.10 V, NTC active, +11..+42 °C, and zero latched errors). Attach 5.0 V clip to `E501 (+)` / `E502 (−)`.
  - **Pass criteria:** `nPM1300` 6.4 mA trickle (`10% × 64 mA`) releases the Renata PCM well inside hardware `tOUTTRICKLE = 10 min` (`nPM1300 PS v1.3` Table 16 p. 35), transitions cleanly to 64 mA CC above 2.9 V, firmware auto-clears `BCHGVBATLOWCHARGE = 0` once `VBAT ≥ 2.20 V` (while keeping trickle enabled through 2.20–2.79 V), and zero false `COMPLETED` termination loops occur. Negative check: repeat with open/shorted `BT1` and confirm clean hardware `TRICKLETIMEOUT` shutdown with zero `TASKRELEASEERR` writes and automatic `0x03:0x50 = 0` clear.

### Gate 2 — R511 lot check, VBUS breaker trip and retry waveform
- **Separate rising OV check before fault tests.** For each R511 substitute, use the normal current-limited charging fixture, off body, with no output short. Record U10 input (`F501.2` to board GND) at cutoff detected on `TP519` relative to `TP520`. Use independent differential measurements or a verified floating setup. A shared instrument ground between `CHG_N` and board GND bypasses Q502. Hold any result outside 6.05–6.72 V or any ambiguous transition for review. Record board, part lot, uncertainty and trace. Do not keep raising input voltage to find a missing trip.
- **Keep probes off the OV midpoint** (`R511.2 / R512.1 / U10.3`). A 10 MΩ probe there raises nominal cutoff by 0.60 V. Disconnect voltage probes and debug cables for the separate leakage measurement.
- **Short-circuit setup:** Apply 5.0 V (1.5 A-capable source) across `E501 (+)` and `E502 (−)`. Apply a hard low-impedance short from `TP519` (`VBUS`) to `TP520` (`GND`).
- **Capture:** Current probe in `E501` lead + `TP519` (`VBUS`) + `Q501` gate (`CHG_GATE`), capturing **input current and `VBUS` ringing together** across both the initial dead-short trip (3–18 µs) and 3 consecutive `C502` (220 nF, ~1.2 s) auto-retry pulses.
- **Pass criteria:** Breaker trips cleanly inside the 0.30–0.70 A dead-short threshold (with nominal true-Kelvin `R514 = 0.10 Ω`, locally bypassed by `C504 = 1 µF / 25 V`), peak transient current & `VBUS` ringing stay safe for `Harwin S7241-45R` springs (1 A cont.), `U10`, `U2`, and `F501` (`SF-0603F050-2`, `I²t = 0.005 A²s` must NOT blow on downstream `VBUS` short.), and retry thermal dissipation is negligible. Repeat across the ±12 V ±10% intended sustained wrong-adapter fault envelope (+13.2 V OV and −13.2 V reverse DC; `LTC4368` input rating −40 to +100 V) and confirm clean recovery when 5.0 V is restored.

### Gate 3 — Contact ESD Stress & Negative-Transient Margin (`F501` + `D501–D503` + `U10`)
- **Setup:** Powered band (with battery installed). Strike `E501`, `E502`, and `E503` with **10× ±8 kV contact** and **10× ±15 kV air** IEC 61000-4-2 ESD pulses.
- **Capture:** High-bandwidth probe at `U10.1` (`IN` / `CHG_P`, `LTC4368` input rating −40 to +100 V), `TP519` (`VBUS`, `nPM1300` limit 22 V), and `F501` resistance before/after.
- **Pass criteria:** `F501` (`SF-0603F050-2`) remains intact with unchanged DCR (~0.29 Ω), peak negative transient at `U10.1` stays safely inside the `LTC4368` −40 V input rating, `VBUS` stays well inside `nPM1300` rating, and self-test passes post-stress.

### Gate 4 — `BND-13` Off-Charger Contact Leakage (< 100 nA @ ±1 V)
- **Loose-part check, before assembly:** Because `LTC4368.pdf` (pp. 3–5) specifies `I_VIN` only for 2.5–60 V (no sub-UVLO data below 1.8–2.4 V where +1.00 V through `Q502`'s forward-biased body diode lands ~0.65–0.85 V on `U10.VIN`), measure a loose `LTC4368IDD-2` (with 510 kΩ on `UV`/`SHDN`, 12.0 MΩ / 1.02 MΩ `OV`) + `CDSOD323-T15C` + `DMN6075S-7` at 0.2–1.0 V with a picoammeter / SMU.
- **EVT0 assembled-board setup:** Assembled EVT0 board with live Renata battery installed (3.8–4.2 V), charger disconnected, dry clean contacts. Use a picoammeter / SMU (±1.00 V DC) across `E501` and `E502/E503` in **both polarities**.
- **Pass criteria:** Measured steady-state current < 100 nA in both +1.00 V and −1.00 V polarities (status: **pending assembled-board measurement**; accounts for `R511+R512 = 13.02 MΩ`, `U10` sub-UVLO `VIN/UV/SHDN`, `D501–D503` leakage, and `Q502` off-state isolation).

### Gate 5 — `U11 TPS62821DLCR` Digital Rail Accuracy, Transients & `ADXL367` Reset
- **Setup & Capture:** Scope `TP517` (`+1V8`) across:
  1. Startup ramp from 0 °C and 25 °C at `VBAT = 3.0 V` and 4.2 V;
  2. Light-load power-save mode (PSM) static accuracy & ripple (0 °C, 25 °C, 45 °C);
  3. Load steps: coincident BLE TX (Phase-2 build) + `W25N02JW` NAND write burst + `AS7058A` SPI burst;
  4. **Ship-mode entry/wake and rapid power-cycling** directly at `U5` (`ADXL367` `VS` / `C401.1`) using `-DCONFIG_BAND_GATE5_ENTER_SHIP_MODE=y` (triggers `nPM1300 SHIP TASKENTERSHIPMODE` `0x0B:0x02=1` with `VBUS` absent; pulse `J502.3` `SHPHLD` low to wake). Because `U11` ties `EN = VIN = +VSYS`, `TPS62821` active discharge is disabled (`TPS62821.pdf` p. 8 §8.3.1), giving passive RC decay `305 kΩ × 32 µF → τ ≈ 9.8 s → ~35 s` to < 50 mV. Run BOTH **short (< 5 s)** ship-mode cycles (verifying firmware Pass-1 `SOFT_RESET 0x1F=0x52` + `STATUS/STATUS2` `ERR_USER/FUSE/REFRESH == 0` recovery) and **long (> 40 s)** cycles (verifying full < 50 mV for ≥ 300 ms POR).
- **Pass criteria:** Shared digital rail `+1V8` remains strictly inside the 1.75–1.95 V acceptance window across startup, PSM, and all load steps (1.808–1.852 V calculated range applies to steady PWM operation; worst-case minimum > 1.75 V `nRF54L15 VDDPOR`, maximum < 1.95 V `W25N02JW` / `AS7058A`). On long ship-mode cycle, `ADXL367 VS` reaches < 50 mV for ≥ 300 ms; on both short (< 5 s) and long (> 40 s) wakeups, `accel.id`, `accel.status`, and `accel.sample` pass cleanly.

### Gate 5B — `AS7058A` Cold-Boot SPI Determinism (`CSXN` Latch) & SPI Byte Order
- **Setup:** On EVT0 pod (`R301` DNP, default pod firmware using Figs. 59–60 framing `{reg, 0x80, 0}` / `{reg, 0x00, val}`), execute **`≥ 20` full cold power-ups** (`+1V8` completely discharged < 50 mV before each boot) at 0 °C and 25 °C with a reflective target over `D301`.
- **Pass criteria:** 100% (`≥ 20/20` at each temperature) achieve `PASS afe.id` (`SILICON_ID = 0x92`) and `PASS afe.ppg` over `SPIM22`. *(Fallback without a new board if `CSXN` proves non-deterministic in SPI mode: populate `R301 = 47 kΩ` to `+1V8` to strap I²C `0x55` on `TWIM22` `P1.10/P1.11` with internal pull-ups. If `afe.id` fails and `afe.spi_diag` returns `0x92` on `{0x80, 0xEC, 0}`, stop before any SPI write and review the framing.)*

### Gate 6 — `U9 TPS612994YBHR` (100 mA Boost) Startup, Rapid Restart, Live Charger Attach & Peak Load
- **Setup:** Live aged/cold Renata `ICP501421PS-01` (115 mAh, 3.2–3.4 V low SoC) or equivalent impedance-matched source (+0.3 Ω series R). Keep `dischg-limit-microamp = <200000>` (`IBATLIMLOW`). Run four scenarios:
  1. **Cold-discharged startup (`+VLED < 0.1 V`):** Enable `AVDD_EN → +1 ms (tST_VCSELS, DS001077 Fig. 61) → VBUS re-read → VLED_EN` (4.5 V fast) and verify zero unintended LED flash during startup;
  2. **Runtime interlock & coincident peak load:** First verify normal runtime **LRA/VLED interlock** (`band_haptic_dro_pulse(..., false)` returns `-EBUSY` while `+VLED` is active, preventing coincident draw). Next build with `-DCONFIG_BAND_GATE6_STRESS_TEST=y` (confirming `CONFIG_BAND_LRA_FREQ_HZ`, `NOMMAX`, `ABSMAX`, `IMAX` against the soldered `M201` LRA datasheet.) to trigger simultaneous **SFH 7074 `LED1` (25 mA) + `DA7280` LRA DRO pulse** on battery (`band_afe_vbus_guard()` active; coincident BLE TX staged in Phase-2 bench build);
  3. **Shutdown & rapid restart (`R209 = 510 kΩ`):** Sequence `AVDD_EN = 0 → ≥ 5 ms active discharge → VLED_EN = 0`, then immediately re-enable while `+VLED` is still partially charged (510 kΩ passive bleed from `4.5 V → 0.1 V` across nominal 66 µF takes ~128 s with no sensor load);
  4. **Live charger attachment while optical boost (`+VLED`) is already running:** Build pod self-test with `-DCONFIG_BAND_GATE6_VBUS_HOLD_MS=10000` (holds `+VLED` + `+1V8A` active for 10 s while polling `band_afe_vbus_guard()` every 1 ms). Plug a 5.0 V clip into `E501/E502` during that window and confirm firmware detects `VBUS` insertion, executes the `DS001077` Table 4 shutdown (`AVDD_EN=0 → 5 ms active discharge → VLED_EN=0`), logs `NOTE afe.vbus_abort` + `SKIP afe.*` (never false-`PASS`), and keeps both rails off cleanly. *(Hold loop and abort transition covered by dedicated `CONFIG_BAND_GATE6_VBUS_HOLD_MS=10` host build in `firmware/band/tests/host/run.sh`.)*
- **Capture:** Scope battery current `I_BAT`, `VBAT` (`TP518`), `+VSYS` (`TP523`), `+1V8A` (`TP521`), and `+VLED` directly at **`D301.9` / `C306.1`** (verifying < 2 mm bypass loop droop).
- **Pass criteria:** Zero brownouts or `nPM1300` 200 mA `IBATLIMLOW` `VSYSPOF` resets (consider `IBATLIMHIGH = 1 A` only if Gate 6.2 proves unavoidable `VSYSPOF` vs Renata 230 mA 2C pulse rating); `V_VCSELS >= V_AVDD` holds across settled operation, peak pulse droop, shutdown (`AVDD_EN` low ≥ 5 ms before `VLED_EN`), rapid restart, and live charger attachment; `I_BAT` stays within Renata's 115 mA continuous / 230 mA non-continuous (`ICP501421PS-01`) envelope; evaluate whether `+VLED` can drop to 3.6–4.0 V in DVT only after measuring real wrist LED currents and confirming pass-through behavior.

### Gate 7 — Enclosed Pouch-vs-Thermistor Thermal Tracking (`RT201` ΔT Sweep)
- **Setup:** Bond a fine-gauge thermocouple directly to the Renata pouch inside the closed EVT0 mock enclosure alongside board thermistor `RT201`. Run full charge cycles (64 mA and target production rate `0.5 C–0.8 C`) in 25 °C ambient, 35 °C ambient, and **warm-off-wrist (36 °C band placed immediately onto charger)**.
- **Pass criteria:** Record worst-case `T_pouch − T_RT201` offset and lag. Confirm pouch never exceeds Renata's 45 °C charging limit (and never charges below 10 °C). Use the measured ΔT to lock final production `thermistor-warm-millidegrees` and `thermistor-hot-millidegrees` (starting at +38 °C warm 4.10 V / +42 °C hot stop for EVT0).

### Gate 8 — Untethered Wrist PPG Capture & Bench `nRF-PPK2` Replay vs. 10-Day Runtime Budget *(Phase-2 Bench Build)*
- **Window and storage comparison.** Use a fixed target before wrist testing. Compare bare, window-only and masked-window variants at matched LED drive. Log actual committed bytes per second for each proposed schedule, including snapshots and headers, against measured usable capacity.
- **Firmware staging:** Minimal boot `selftest.c` intentionally stays zero-BLE and RC-32 kHz-safe (`prj.conf:26-29`) for first-board bring-up. Continuous 64 Hz PPG + `ADXL367` FIFO + `W25N02JW` NAND burst logging + BLE telemetry + console-off `PPK2` replay (along with Gate 6.2 BLE TX and LED-on/off BioZ crosstalk) live in the **Phase-2 bench-characterization build**, prototyped on the physical `nRF54L15-DK` + Click + `EVAL-ADXL367Z` stack (`KIT_WIRING.md` §5) first.
- **Setup (2-step executable procedure):**
  1. **Untethered wrist capture (on battery):** Wear the assembled EVT0 pod untethered on its Renata cell running continuous 64 Hz PPG + accelerometer to record real wrist PPG waveforms, signal-quality index (SQI), and the actual LED drive current & duty-cycle schedule across skin contact/motion.
  2. **Bench `nRF-PPK2` replay:** Power the EVT0 pod on the bench through `nRF-PPK2` (3.75 V source mode on `TP518/TP520`, cell disconnected) and **replay the recorded LED schedule together with representative accelerometer, `W25N02JW` NAND burst logging, and BLE advertising/sync activity** (`R209 = 510 kΩ` reduces continuous `+VLED` bleed to 8.8 µA rail / ~12 µA battery vs ~64 µA at 100 kΩ). Also measure **`SPIM22 MISO` (`P1.14`)** idle level & pull-down current (if `AS7058A MISO` idles high against internal ~13 kΩ `bias-pull-down`, suspend `SPIM22` between bursts to recover ~140 µA).
- **Pass criteria:** Compare replayed average board current against the ten-day **minimum-capacity target** of **367 µA total** (110 mAh min `ICP501421PS-01` × 80% usable / 240 h), or about **361 µA at the board** after allowing ~6 µA for pack-protection (PCM) draw and before self-discharge. Also record margin against the **383 µA typical-capacity budget** (115 mAh typ × 80% / 240 h). Use these measurements plus wrist SQI to confirm whether `ICP501421PS-01` meets 10-day autonomy or whether `ICP581323PA-01` (145 mAh typ / 483 µA typ budget) is required for DVT.

### Additional EVT0 Characterization & DVT Tracking Items
- **Optical & BioZ/ECG Noise Floor (LED-on/off BioZ test — Phase-2 Bench Build):** The pre-fab layout rule enforces zero qualifying `In2/In3` parallel runs longer than 0.30 mm within 0.18 mm centerline separation for the listed analog/aggressor nets; on the released EVT0 board, **`BIOZ1` and `LED_G` run parallel for 0.678 mm at 0.217 mm centerline separation**. Keep the **LED-on/off BioZ noise test** on EVT0 (Phase-2 build) and compare `AS7058A` dark offsets and PPG/ECG/BioZ SNR on `D301` with LEDs, `W25N02JW` NAND writes, BLE TX, and `DA7280` haptics toggled individually and together. Verify `W25N02JW` real recording days under actual sampling cadence and compression ratio (`BND-04`).
- **HFXO & LFXO Crystal Trim:** `nRF54L15` `load-capacitance-femtofarad` is confirmed per-pin `C_INT` (15000 fF nominal for `Y101` `Epson FA-128` 8 pF, pullability `-8.2 ppm/pF` of `C_INT`; 17000 fF nominal for `Y102` `ABS05` 9 pF). Sweep `&hfxo` across 13000–17000 fF and verify BLE carrier offset within ±20 ppm; also sweep `&lfxo` (`Y102` 32.768 kHz) across 15000–18000 fF and verify clean startup + sleep-clock accuracy (`≤ ±50 ppm`).
- **Carry Forward into DVT Tracking:**
  - **Production enclosure fit:** Dual-PCB / rigid-flex packaging around Renata swollen-cell dimensions (5.4 mm / 6.2 mm max), thin LRA (`M201`), recessed potted 316L charging pins (≥ 0.3 mm), and IP67/IP68 sealing.
  - **Antenna (`AE101` + `C109` local return):** Measure conducted TX harmonics (2nd/3rd) separately from antenna return loss (`S11`), then validate wrist BLE packet delivery at `≥ 3 m` in both orientations with the metallic `E3` top-bezel mock-up and final production housing; tune `L102–L104`, `C109–C112`, `R101`.
  - **Sensor interface:** Optical flat-glass window gap/aperture/AR coating over `SFH 7074`, 316L skin-contact electrode plates (`E1`, `E2`, `REF`, `E3`) and nickel-release compliance (`BND-15`), `TMP119` thermal bonding under `REF`, and BioZ/LED routing isolation in the DVT layout.
