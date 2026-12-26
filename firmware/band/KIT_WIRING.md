# Try it on evaluation boards

This guide wires up off-the-shelf boards with the same sensors as the band, in three stages. You can stop after any of them. Pin names were checked against the makers' schematics (`PCA10156` Rev 1.0.0, `PCA10195` Rev 0.9.0, `02_069054` Rev B and `MIKROE-6851` v102), but check the printing on your own boards before applying power.

Set `NCS` and `APP` as described in [README.md](README.md) before running the build commands.

Stage 0 needs only the first two boards.

- **Nordic `nRF54L15-DK`** (`PCA10156`)
- **Mikroe `MIKROE-6851` Life Metrics Click** (`AS7058A` + `SFH 7074`, v102)
- **Nordic `nPM1304-EK`** *(not the band's `nPM1300`; the evaluation build uses the matching driver)*
- **Analog Devices `EVAL-ADXL367Z`** (`ADXL367`)
- **Nordic `nRF-PPK2`** (Power Profiler Kit II)

---

## 1. Before you start

1. **The Life Metrics Click cannot be connected to a 1.8 V host.** Its I²C and `INT` pins sit behind a `TXS0108E` level shifter on the Click's `VCC` rail (`JP1 = 3V3` default), and its 1.8 V analog/digital regulators are fed from that same rail. Its LED supply (`U9 NCP186AMX330`, 3.3 V) is powered separately from **mikroBUS +5V**.
2. **The optical test needs ONLY the DK + Click (Stage 0 below).** Using the Click-only configuration (`nrf54l15dk_click_only.conf` + `nrf54l15dk_click_only.overlay`), the DK runs at 3.0 V via Nordic Board Configurator, wires straight to the Click (with +5V), instantiates **zero PMIC/charger drivers**, and requires **no `nPM1304-EK` and no battery cell**.
3. **The DK needs no soldering.** `PMIC_INT` connects directly to `P1.04`, so leave resistors `R21` and `R22` where they are.
4. **No `TMP119` or `DA7280` on these kits.** Both are optional on the DK kits build (their absence on Bus A logs as a `NOTE`, not a failure) and are validated on EVT0 pods.

| Stage | Boards | Logic voltage | What it proves |
|---|---|---|---|
| **0: optical** | DK + Life Metrics Click | 3.0 V, from the DK | Green, red and infrared readings and the sensor interrupt |
| **1: power and motion** | DK + `nPM1304-EK` + `EVAL-ADXL367Z`, Click disconnected | 1.8 V, from EK `BUCK1` | Charger settings, battery temperature sensing, motion and both interrupts at the band's real logic voltage |
| **2: everything** | Stage 1 + Life Metrics Click | 3.0 V, from EK `BUCK2` | All sensors running together |

---

## 2. Stage 0: optical sensor only (start here)

This stage uses no battery, no charger and no soldering.

### DK & Click Prep (Power Off First)
1. **nRF54L15-DK (`PCA10156` Rev 1.0.0):** Leave the `P6` jumper (`JP1` across middle Pin 2 `nRF54 ◄` and left Pin 3 `IDD ►`) **fitted**. Connect USB-C (`J3`), switch `SW4` (`POWER`) to `ON`, open **nRF Connect for Desktop → Board Configurator**, and set:
   - **`VDD (nPM VOUT1)`:** 3.0 V (matches Click `JP1 = 3V3`; stays safely inside `nRF54L15` 1.8–3.6 V and Click `TXS0108E` VCC range)
   - **`VCOM0`:** On, `VCOM0 HWFC autodetect lines` off (console on `P0.00`/`P0.01`, `115200 8N1`; confirm exact port via `nrfutil device list`, since macOS still lists a second TTY node even with `VCOM1` off)
   - **`VCOM1`:** **Off** *(mandatory — leaving `VCOM1` On with only HWFC off keeps `U5 TMUX1511` switches closed on `P1.04 PMIC_INT` & `P1.05`)*
   - **Power to LEDs:** **Off** (`LED1` shares `P1.10` = Click `SDA`)
   - **Button 2 (`SW5`):** Do not press (`P1.08`)
2. **MIKROE-6851 Life Metrics Click (v102):** Confirm soldered 0 Ω SMD jumper **`JP1` (VCC SEL) = `3V3`** (left, default) and leave soldered SMD jumper **`JP2` (CLK SEL)** as delivered. *(Note: `LD1 PWR` is fed from `VCC`/3.3V only — it does not confirm +5V is connected.)*

### Stage 0 Wiring (6 Jumpers)

![Stage 0 wiring](assets/stage0-wiring.svg)

| # | Signal | From (`nRF54L15-DK` actual silkscreen) | To (Life Metrics Click mikroBUS) | Level |
|---|---|---|---|---|
| 1 | `VDD:IO` | DK `VDD:IO` (`P0`/`P1`/`P2` header) | Click 3.3V | 3.0 V |
| 2 | **+5V (Required)** | DK `P5V0` (`P30`/`P31`/`P32` pins 1 or 3) | Click +5V | 5.0 V |
| 3 | `GND` | DK `GND` | Click `GND` | 0 V |
| 4 | `SCL` (`TWIM22`) | DK `P1.11` (printed `11` on `P1`) | Click `SCL` | 3.0 V |
| 5 | `SDA` (`TWIM22`) | DK `P1.10` (printed `10` on `P1`) | Click `SDA` | 3.0 V |
| 6 | `AFE_INT` *(recommended)* | DK `P1.06` (printed `06` on `P1`) | Click `IT1` *(mikroBUS `INT` slot)* | 3.0 V |

- **Click v102 supply topology (`MIKROE-6851_Life_Metrics_Click_schematic.pdf`):** `VCSELS` (`C2`) is tied to `DVDD` (1.8 V), `VCSELA` (`C1`) is open (`NC`), and mikroBUS +5V feeds `U9` (`NCP186AMX330`) → `VLED` (3.3 V) for `SFH 7074` LED anodes. Wire 2 (+5V) **must be connected**; without +5V, `STATUS_LED` (`led_lowvds`) trips and optical delta fails.
- Leave Click `IT2` (`AN` slot = `LIS2DH12`), `PWM`, `CS`, and `RST` open. Pull-ups (10 kΩ to `VCC`) are on the Click.

### Stage 0 Build, Flash & Capture
```bash
cd $NCS/ws && \
ZEPHYR_SDK_INSTALL_DIR=$NCS/sdk/zephyr-sdk-1.0.1 \
$NCS/.venv/bin/west build -p always -b nrf54l15dk/nrf54l15/cpuapp \
  $APP -d /tmp/band-build-dk-click -- \
  -DBOARD_ROOT=$APP \
  -DEXTRA_CONF_FILE=boards/nrf54l15dk_click_only.conf \
  -DEXTRA_DTC_OVERLAY_FILE=boards/nrf54l15dk_click_only.overlay
$NCS/.venv/bin/west flash -d /tmp/band-build-dk-click
```
Place a fixed diffuse target (e.g., matte white/grey cardstock or fingertip at constant distance) over `SFH 7074`, reset the DK, and capture the full RTT / `VCOM0` log. A single pass (~6 s) automatically executes:
- **3 consecutive LED-OFF (32 samples) → LED-ON (32 samples) cycles** of primary Green `LED1 → PD2` (`SFH 7074 PD1`, `CONFIG_BAND_CLICK_PPG_CYCLES=3`, `FIFO_CTRL` `sinc_randext_en = 0`), logging all 32 samples per phase (`afe.ppg_off.c1..c3`, `afe.ppg_on.c1..c3`) and verifying non-flatline (`p2p > 0`), repeatable positive optical delta (`≥ 100` counts), zero `led_lowvds`, zero overflow/bad markers, and clean shutdown;
- **Multi-wavelength verification (`CONFIG_BAND_CLICK_MULTI_LED=y`):** 1 LED-OFF/LED-ON cycle each for second green `afe.ppg_g2` (`LED1 → AS7058 PD3` = `SFH 7074 PD2`), Red `afe.ppg_red` (`LED2 → AS7058 PD5` = `SFH 7074 PD3` broadband), and IR `afe.ppg_ir` (`LED3 → AS7058 PD5` = `SFH 7074 PD3` broadband);
- **Active IRQ check:** `PASS afe.int` (`0→1→0` FIFO-threshold IRQ toggle with `INT_CFG int_inv=1`) when Wire 6 is connected (or `NOTE afe.int` if Wire 6 is omitted).
Save logs from **at least two separate runs after reset against the same fixed target**.

---

## 3. Set the jumpers for stages 1 and 2

Change jumpers with all power removed. The `nPM1304` reads its `VSET` pins only at power-up.

### nRF54L15-DK (Stages 1 & 2)

| Item | Setting | Why |
|---|---|---|
| Jumper on `P6` (`VDD CURRENT MEASURE`, **3-pin header.**) | **Remove `JP1`** | `P6` (`PCA10156` Sheet 6/13) has **3 pins**: Pin 3 (left) = `IDD ►` (DK regulator, LEAVE OPEN), **Pin 2 (middle) = `nRF54 ◄`** (**CONNECT WIRE 1 HERE**), Pin 1 (right) = `GND ⏚` (**NEVER CONNECT WIRE 1 HERE — DEAD SHORT.**) The DK's `U15`/`Q4` `VDD:IO` buffer automatically tracks `P6` Pin 2 (1.8 V in Stage 1, 3.0 V in Stage 2); never refit `JP1` while 1.8 V-only hardware is wired because `IDD` stays live at 3.0 V. |
| 0 Ω resistors `R21, R22` | **Leave untouched (NO rework)** | Band Rev D assigns `PMIC_INT` to `P1.04` (not `P1.02`/NFC1), so NFC resistors never need to be moved |
| Board Configurator: `VCOM0` | On, flow control off (default) | Console on `P0.00`/`P0.01`; leaves `P0.03` free for `ACC_INT1` |
| Board Configurator: `VCOM1` | **Off** *(mandatory)* | Electrically opens `U5 TMUX1511` on `P1.04`–`P1.07` so `PMIC_INT` (`P1.04`) and `I2C_SDA` (`P1.07`) have zero contention |
| Board Configurator: Power to LEDs | **Off** | `LED1` shares `P1.10` (`TWIM22 SDA`) |
| Board Configurator: External memory | On (default) | DK's `MX25R64` sits on `P2.01/02/04/05` (`SPIM00`); self-test logs it as a `NOTE` (`C2 28 17`) |
| Button 2 (`SW5`) | **Do not press** | Shorts `P1.08` (`I2C_SCL`) to ground |

Keep the DK's USB-C cable (`J3`) connected throughout (debugger + console); Nordic recommends powering the DK over USB before applying external supply through `P6`.

### `nPM1304-EK` (`nordic,npm1304` Driver on DK Build)

| Item | Stage 1 (1.8 V) | Stage 2 (3.0 V) | Notes / Pod Comparison |
|---|---|---|---|
| USB cable on `J5` ("nPM CONTROLLER") | **Unplugged** | Unplugged | Frees the EK I²C bus from the onboard controller |
| `P13` (`VSET1`) | `VSET1–RSET1` (default 1.8 V) | Same | Pod retires `BUCK1` to `U11 TPS62821DLCR` (1.830 V) |
| `P14` (`VSET2`) | `VSET2–GND` (`BUCK2` off) | `VSET2–RSET2` (default 3.0 V) | Pod grounds `VSET2`; Stage 2 uses 3.0 V for Click level shifter |
| `P18` (`VDDIO` source) | `VDDIO–VOUT1` (1.8 V) | `VDDIO–VOUT2` (3.0 V, default) | Must match `VDD:nRF` logic level. |
| `P15` pins 1–2 (`VOUT2` to `LSIN2`) | Leave as delivered | Leave as delivered | On Rev D pod, `LDSW2` (`LDO2`) is `+VSTORE` (1.8 V load switch for `W25N02JW` NAND), NOT `+VLED`; kits build skips `LDSW2` switching |
| `P3` (`NTC`) | Jumper on 2–3 (fixed 10 kΩ = 25 °C; ships without cap , so use one from `P17`) | Same | Matches pod `RT201` (10 kΩ, B = 3380); open `P3` blocks charging |
| `P1` pins 1–2 (`VBAT` to chip) | Fitted (default) | Fitted | Cell / PPK2 connection point |
| `P17` (three LED jumpers) | Remove for current measurements | Same | Pod leaves LED pins open |
| `SW5` (active load) | **OFF (middle)** | **OFF (middle)** | Middle position of `LS \| OFF \| VSYS` |

**Charger safety & `nPM1304` vs. `nPM1300` warning:**
- The DK build (`nrf54l15dk_nrf54l15_cpuapp.overlay`) selects `nordic,npm1304-charger` and verifies `nPM1304` register encodings (`BCHGVTERM = 6` → 4.20 V normal, `BCHGVTERMR = 4` → 4.10 V warm from +38 °C, hot stop +42 °C, cold/cool +11 °C, 1-byte `BCHGISETMSB = 128` → 64 mA, fixed 125 mA discharge limit). Charging stays **disabled** unless `CONFIG_BAND_SELFTEST_ENABLE_CHARGING=y`.
- **Never flash a pod (`healthkit_band_d`) binary onto the `nPM1304-EK`:** `nPM1300` VTERM codes `8`/`6` would program 4.30 V / 4.20 V (+100 mV overvoltage) on an `nPM1304`.
- **Cells:** The `nPM1304-EK`'s bundled 20 mAh cell is rated for only 10 mA charging; **never enable `CONFIG_BAND_SELFTEST_ENABLE_CHARGING=y` with that cell connected.** Do not charge uncharacterized bench cells (`MIKROE-2625` without verified spec). Always verify `J1`/`J2` polarity (`pin 1 = GND`) with a DMM before plugging any cell.
- To test NTC thresholds on `P3` pin 2 to ground (10 kΩ, B = 3380): +11 °C cold cutoff ≈ 17.45 kΩ (18.2 kΩ blocks, 16.9 kΩ allows); +38 °C warm step ≈ 6.1 kΩ; +42 °C hot stop ≈ 5.3 kΩ.

### `EVAL-ADXL367Z` (`02_069054` Rev B)
Ships with two loose `1×5` pin headers for `P1`/`P2` in the box and onboard 2-pin jumper `J1` (`PEC02SAAN`) pre-installed bridging `VS` (`P1` pin 1) and `VDDIO` (`P1` pin 2) — if `J1` has its shunt installed, omit Wire 7. No onboard I²C pull-ups. Straps 11 and 12 below put it in I²C mode at `0x1D`.

---

## 4. Stage 1: power and motion at 1.8 V

![Stage 1 wiring](assets/stage1-wiring.svg)

DK pins match `PCA10156` header silkscreen. "EK" = `nPM1304-EK` (`PCA10195` Rev 0.9.0), "ACC" = `EVAL-ADXL367Z` (`02_069054` Rev B).

| # | Pod Net | From | To | Level |
|---|---|---|---|---|
| 1 | `+1V8` | EK `P4` pin 1 (`VOUT1`) | DK **`P6` Pin 2 (middle, `nRF54 ◄`)** — *NEVER Pin 1 (`GND`) or Pin 3 (`IDD`).* | 1.8 V |
| 2 | `GND` | EK `P4` pin 3 (`GND`) | DK `GND` | 0 V |
| 3 | `I2C_SCL` | EK `P11` pin 2 (`SCL`, confirm silkscreen) | DK `P1.08` | 1.8 V |
| 4 | `I2C_SDA` | EK `P11` pin 1 (`SDA`, confirm silkscreen) | DK `P1.07` | 1.8 V |
| 5 | `PMIC_INT` | EK `P12` pin 1 (`GPIO0` / `SW2`) | DK `P1.04` *(direct — NO `R21/R22` rework.)* | 1.8 V |
| 6 | `+1V8` | EK `P4` pin 2 (`VOUT1`) | ACC `P1` pin 1 (`VS`) | 1.8 V |
| 7 | `+1V8` | ACC `P1` pin 1 (`VS`) | ACC `P1` pin 2 (`VDDIO`) *(omit if `J1` shunt is fitted)* | 1.8 V |
| 8 | `GND` | EK `P4` pin 4 (`GND`) | ACC `P2` pin 1 (`GND`) | 0 V |
| 9 | `I2C_SCL` | ACC `P2` pin 5 (`CS/SCL`) | DK `P1.08` (or EK `P11.2 SCL`) | 1.8 V |
| 10 | `I2C_SDA` | ACC `P2` pin 3 (`MOSI/SDA`) | DK `P1.07` (or EK `P11.1 SDA`) | 1.8 V |
| 11 | `GND` (I²C mode strap) | ACC `P2` pin 2 (`SCLK`) | `GND` | 0 V |
| 12 | `GND` (`0x1D` addr strap) | ACC `P2` pin 4 (`MISO/ASEL`) | `GND` | 0 V |
| 13 | `ACC_INT1` | ACC `P1` pin 5 (`INT1`) | DK `P0.03` | 1.8 V |

Notes:
- **Wires 1 & 2 (`P6` 3-pin & `P4` column check — CRITICAL):** On `nPM1304-EK` `P4` (`2×2`), both pins in the right column (toward `U1`) are `VOUT1` and both pins in the left column (toward `J4`) are `GND`. On `nRF54L15-DK`, with `P6` jumper `JP1` removed and **all power OFF**, check Continuity (`•)))`) from each `P6` pin to `GND`: Pin 1 (right, `GND ⏚`) **beeps** (NEVER wire here.); Pin 2 (middle, `nRF54 ◄`) is **open** to `GND`. Then power DK USB `J3` alone and check DC voltage (20 V): Pin 3 (left, `IDD ►`) reads ~3.0 V (leave open); **Pin 2 (middle, `nRF54 ◄`) floats around ~0.0–0.4 V** *(typically ~0.31 V from `U15 TLV271` high-Z input leakage — normal)* **AND did not beep to `GND`** — that middle pin takes Wire 1.
- **Bus A pull-ups:** The Rev D pod fits 2.2 kΩ pull-ups (`R104/R105`); because the breakouts omit pull-ups (and `nPM1304-EK` `U3` is Hi-Z with `J5` unplugged), `nrf54l15dk_nrf54l15_cpuapp.overlay` enables internal ~13 kΩ pull-ups on `TWIM21` (100 kHz). If Bus A NACKs due to jumper capacitance (`ADXL367.pdf` Table 4 specifies `tRCL/tRDA ≤ 120 ns`), add external 2.2 kΩ–4.7 kΩ pull-ups from `SCL`/`SDA` to `VOUT1` (1.8 V) / `VOUT2` (3.0 V) on the breadboard.
- **Unused pod enables on Stage 1/2:** `AVDD_EN` is on DK `P0.02` and `VLED_EN` is on DK `P0.04` (moved off Port 1 to avoid nRF54L15 Erratum 100). On the kits build, `VLED_EN` is never asserted because the Click powers `SFH 7074` from its own `U9` 3.3 V LDO.
- **Flash & Console:** No extra wires. DK `MX25R64` shares `SPIM00` (`P2.01/02/04/05`) and logs as `NOTE flash.id C2 28 17`; `VCOM0` (`P0.00/P0.01`, `115200 8N1`) and RTT carry the output.
- **Power-up order:** DK USB (`J3`) first, then `nPM1304-EK` (via `P1` supply/PPK2 or `J4` USB PMIC).

### Stage 1 Build, Flash & Expected Result
Because the 3.3 V Life Metrics Click is intentionally disconnected at 1.8 V, build Stage 1 with the Bus-A-only config so `TWIM22` Click probing is skipped (keeping Click strictly required for Stages 0 and 2):

```bash
cd $NCS/ws && \
ZEPHYR_SDK_INSTALL_DIR=$NCS/sdk/zephyr-sdk-1.0.1 \
$NCS/.venv/bin/west build -p always -b nrf54l15dk/nrf54l15/cpuapp \
  $APP -d /tmp/band-build-dk-stage1 -- \
  -DBOARD_ROOT=$APP \
  -DEXTRA_CONF_FILE=boards/nrf54l15dk_stage1_bus_a.conf \
  -DEXTRA_DTC_OVERLAY_FILE=boards/nrf54l15dk_stage1_bus_a.overlay
$NCS/.venv/bin/west flash -d /tmp/band-build-dk-stage1
```

A healthy Stage 1 hookup prints `SELFTEST RESULT: PASS` (**`14` pass, `0` fail, `0` skipped**) with:
- `PASS pmic.present` (`nPM1304` answers at `0x6B`), `PASS pmic.buck2` (`off, as strapped`), `PASS pmic.ldsw2` (`+VSTORE: load-switch mode, soft-start on, ..., off`), and `PASS pmic.int` (`PMIC_INT (P1.04) active toggle 0->1->0 (GPIO0)`) *(plus `NOTE pmic.buck1` when EK `BUCK1` powers the DK at 1.8 V)*
- `PASS chg.config` (`nPM1304: 4.20 V norm (code 6) / 4.10 V warm (code 4), 64 mA (ISET=128), 125 mA fixed dischg, 10 k NTC`), `PASS chg.ntc_window`, `PASS chg.ntc_monitor`, `PASS chg.disabled`, `PASS chg.error` (`none`)
- `PASS i2c.bus_a` (`found 0x1D 0x6B`), `PASS accel.id` (`AD 1D F7`), `PASS accel.status` (`ERR_USER/FUSE/REFRESH clear`), `PASS accel.int1` (`ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)`), and `PASS accel.sample` (~1 g)
- `NOTE kits.mode` (`Stage 1 Bus-A-only mode (1.8 V): TWIM22 Click skipped`), plus `NOTE` lines for optional `TMP119`/`DA7280` and DK `MX25R64` (`C2 28 17`).

---

## 5. Stage 2: add the optical sensor at 3.0 V

![Stage 2 wiring](assets/stage2-wiring.svg)

Power everything off. On `nPM1304-EK`, move `P14` to `VSET2–RSET2` (3.0 V) and `P18` to `VDDIO–VOUT2` (3.0 V). Move wires 1 and 6 from `VOUT1` to `VOUT2` and add wires 14–19:

| # | Change | From | To | Level |
|---|---|---|---|---|
| 1 | **Move** | EK `P5` right col (`VOUT2`) | DK **`P6` Pin 2 (middle, `nRF54 ◄`)** | 3.0 V |
| 6 | **Move** | EK `P5` right col (`VOUT2`) | ACC `P1` pin 1 (`VS`) | 3.0 V |
| 14 | Add: Click logic | `DK VDD:IO` *(tracks `P6` Pin 2 at 3.00 V via `U15`/`Q4 PBSS4330PA`; or EK `P5 VOUT2`)* | Click 3.3V | 3.0 V |
| 15 | Add: Click GND | `DK GND` *(or EK `P5` left col `GND`)* | Click `GND` | 0 V |
| 16 | Add: `SCL` (`TWIM22`) | Click `SCL` | DK `P1.11` | 3.0 V |
| 17 | Add: `SDA` (`TWIM22`) | Click `SDA` | DK `P1.10` | 3.0 V |
| 18 | Add: `AFE_INT` | Click `IT1` *(mikroBUS `INT` slot)* | DK `P1.06` | 3.0 V |
| 19 | **Required for optical test** | DK `P5V0` (`P30`/`P31`/`P32` pins 1 or 3) *(or external 5.0 V bench supply sharing `GND`)* | Click +5V | 5.0 V |

- **Important (`PCA10195` sheet 4):** **NEVER power Click +5V (Wire 19) from `nPM1304-EK P6` (`VBUSOUT`).** Nordic's schematic explicitly specifies `"Only for host VBUS reference, not a power domain"` — and `VBUSOUT` is 0 V whenever the EK runs from `PPK2` (`P1 VBAT`). Always feed Wire 19 from DK `P5V0` (`P30`/`P31`/`P32`) or an external 5.0 V supply sharing `GND`.
- **Never run Stage 2 with `P18` still on `VOUT1` (1.8 V)** or with the DK SoC still at 1.8 V — the Click's 3.0 V pull-ups would overdrive 1.8 V pins.
- Build and flash the full kits image (banner prints `DK Stage 2 full kits`):
  ```bash
  cd $NCS/ws && \
  ZEPHYR_SDK_INSTALL_DIR=$NCS/sdk/zephyr-sdk-1.0.1 \
  $NCS/.venv/bin/west build -p always -b nrf54l15dk/nrf54l15/cpuapp \
    $APP -d /tmp/band-build-dk -- \
    -DBOARD_ROOT=$APP
  $NCS/.venv/bin/west flash -d /tmp/band-build-dk
  ```

### How the Life Metrics Click (v102) Differs from the Rev D Board

| | Life Metrics Click (v102) | Band Rev D Pod (EVT0) |
|---|---|---|
| Host interface | I²C (`0x55`) via `TXS0108E` level shifter (3.0–3.3 V, `CSXN` pulled high by `R11`) | Dedicated `SPIM22` (1.8 V, CPOL=1 CPHA=0, `R301` DNP) |
| `INT` | Through `TXS0108E` level shifter; `R14 10 kΩ` pull-up → `INT_CFG int_inv=1` (active-low) | Direct to `P1.06`, push-pull, no pull-up → `INT_CFG int_inv=0` (active-high) |
| Analog supply | Always on (`U5 AP2112K-1.8TRG1` from `VCC`) | Switched by `AVDD_EN` (`P0.02` → `U7 TPS7A2018P`) |
| `AS7058` `VCSELS` / `VCSELA` | **`VCSELS` (`C2`) tied to `DVDD` (1.8 V); `VCSELA` (`C1`) open** | `VCSELS` on switched `+VLED` (4.5 V); `VCSELA` open |
| LED supply | `U9 NCP186AMX330` (3.3 V LDO) powered from **mikroBUS +5V**, always on | `U9 TI TPS612994YBHR` (4.5 V, 100 mA avg input limit) switched by `VLED_EN` (`P0.04`), inhibited on `VBUS` |
| LEDs & Photodiodes | `SFH 7074`: `LED1` (G), `LED2` (R), `LED3` (IR); **`PD1` (green IR-cut) → `AS7058 PD2` (`0x02`)**, **`PD2` (green IR-cut) → `AS7058 PD3` (`0x04`)**, **`PD3` (broadband) → `AS7058 PD5` (`0x10`)**; `AS7058 PD1` → `TP7` | `SFH 7074`: `LED1` (G), `LED2` (R), `LED3` (IR); `PD1`/`PD2` (green IR-cut) → `AS7058 PD1/PD2` (`0x03`), `PD3` (broadband) → `AS7058 PD3` |
| ECG & BioZ | `J1/J2/J3` wired to `ECG_P`/`ECG_N`/`ECG_R`; `BIOZ1–4` are **NC** | `BIOZ1–4` & ECG routed to skin electrodes (`E301–E304`) |
| PMIC | `nPM1304-EK` (`nordic,npm1304-charger`, 125 mA fixed discharge) or omitted in Stage 0 | `nPM1300-QEAA-R7` (`nordic,npm1300-charger`, 200 mA / 1 A discharge) + `U11 TPS62821DLCR` (`+1V8`) |
| Other parts on Click I²C bus | `LIS2DH12` (`0x18`), `AS6223A` (`0x54`) | Separate quiet Bus A (`TWIM21`: `nPM1300`, `ADXL367`, `TMP119`, `DA7280`) |

---

## 6. Measuring current with the `nRF-PPK2`

The `PPK2` sources or measures in one direction only (cannot sink charge current into a cell).

| Question | PPK2 Mode | Wiring |
|---|---|---|
| Whole bench stack battery current (Stage 1 / Stage 2 system-only) | Source meter, 3.75 V | PPK2 `VOUT` → EK `P1` pin 3 (`VBAT`); PPK2 `GND` → EK `P1` pin 5. Keep `P1` 1–2 jumper; no cell, no USB on `J4`; remove `P17` LED jumpers *(Stage 2: measures MCU + PMIC + Accel + Click AFE only — **0 µA of Click `SFH 7074` LED current.**)* |
| `nRF54L15` current alone from 1.8 V | Ampere meter, in series with wire 1 | PPK2 `VIN` → EK `P4` pin 1 (`VOUT1`); PPK2 `VOUT` → DK `P6` Pin 2 (`nRF54 ◄`); `GND` common. Close serial terminals |
| Click AFE logic/analog current (Stage 2) | Ampere meter, in series with wire 14 | PPK2 `VIN` → EK `P5` (`VOUT2`); PPK2 `VOUT` → Click 3.3V; `GND` common *(excludes LED current)* |
| **Click `SFH 7074` LED current (Stage 2 — REQUIRED for optical budget.)** | **Ampere meter, in series with wire 19 (+5V)** | PPK2 `VIN` → DK `P5V0`; PPK2 `VOUT` → Click +5V; `GND` common. Scale measured `I_LED` to Rev D `TPS612994` 4.5 V battery draw via `I_BAT_LED ≈ I_LED × (4.5 V / 3.7 V) / 0.88` |

*(Whole-band EVT0 runtime validation uses `BRINGUP.md` Gate 8: untethered wrist capture on the Renata cell followed by bench `nRF-PPK2` replay of the recorded LED schedule + accel/NAND/BLE against the 367 µA total / ~361 µA board minimum-capacity 10-day target.)*
