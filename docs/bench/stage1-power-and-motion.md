# Stage 1: power and motion at 1.8 V

**Date:** 2026-12-08  
**How to repeat it:** [KIT_WIRING.md](../../firmware/band/KIT_WIRING.md)  
**Result:** **PASS** — **`14/14` self-test checks PASS** (`0 fail, 0 skipped`) at real product logic voltage (1.80 V), plus multi-orientation 3-axis gravity verification (flat `+Z`, `90°` `-Y`, angled `XYZ`), active `0 → 1 → 0` hardware continuity on **both** `PMIC_INT` (`P1.04`) and `ACC_INT1` (`P0.03`), and live Open-NTC hardware fail-safe check (`P3` removed → -88.117 °C, restored → 24.897 °C).

---

## 1. Test Setup & Hardware Verified

| Item | Verified Detail |
|---|---|
| Host MCU Kit | Nordic `nRF54L15-DK` (`PCA10156 Rev 1.0.0`), `P6 JP1` removed, `VCOM0 = ON` (`HWFC autodetect lines = OFF`), `VCOM1 = OFF`, `Power to LEDs = OFF` |
| PMIC Eval Kit | Nordic `nPM1304-EK` (`PCA10195 Rev 0.9.0`, `nPM1304` rev `1.1`, `I2C 0x6B`), `J5` unplugged, powered via USB-C `J4`, `P13 = VSET1–RSET1 (1.8 V)`, `P14 = VSET2–GND (OFF)`, `P18 = VDDIO–VOUT1 (1.8 V)`, `P3` pins `2–3` (10 kΩ = 25 °C, cap borrowed from removed `P17` LEDs), `SW5 = OFF` (middle) |
| Accelerometer Kit | Analog Devices `EVAL-ADXL367Z` (`02_069054` Rev B, `ADXL367` rev `3`, `DEVID = AD 1D F7`, `I2C 0x1D`), included `2× 1×5` headers soldered on `P1`/`P2`, `J1` (`VS–VDDIO`) shunt cap pre-installed, `SCLK = GND`, `MISO/ASEL = GND`, `INT1 → DK P0.03` |
| Bus Splitting & Pull-Ups | Soldered F-F-F `SCL`/`SDA` Y-jumpers (no breadboard); `TWIM21` at 100 kHz with internal ~13 kΩ pull-ups answered cleanly at both `0x1D` and `0x6B` |
| DMM Pre-Checks (Klein `MM325`) | `EK P4 VOUT1 = 1.80 V`, `EK P5 VOUT2 = 0.00 V`, `DK VDD:IO = 1.80 V`, `ACC VS/VDDIO = 1.80 V`, `P6` Pin 1 (`GND`) continuity verified vs Pin 2 (middle `nRF54 ◄`, floats ~0.31 V open with `J3` powered) |
| Firmware & Toolchain | `firmware/band` Stage 1 Bus-A-only build (`nrf54l15dk_stage1_bus_a.conf/.overlay`), `nRF Connect SDK v3.4.2` / `Zephyr OS v4.4.2` |
| Console Port | `VCOM0` (`/dev/tty.usbmodem*`, `115200 8N1`), hardware reset via `nrfutil device reset --reset-kind RESET_PIN` |
| Deferred Optional Checks | `nRF-PPK2` µA baseline trace and dual `VBUS` absent/present toggle not measured in this run |

---

## 2. What we learned

1. **`ADXL367` `accel.int1` Real-Silicon Timing & Standby Register Rule (`ADXL367.pdf` pp. 27, 31, 60):**
   - Initial Stage 1 bring-up passed `12/13` checks and failed only `accel.int1` (`idle=0 active=0 clear=0`) despite verified continuity on `ACC P1.5 INT1 ↔ DK P0.03`.
   - Live `P0.03` hardware diagnostics revealed two real-silicon constraints:
     - **[ADXL367.pdf p. 31](../../docs/DATASHEETS.md):** *"Note that any changes to the registers before the `POWER_CTL` register (Register `0x00` to Register `0x2C`) must be made with the device in standby. If changes are made while the `ADXL367` is in measurement mode, they may be effective for only part of a measurement."* Original `selftest.c` wrote `INTMAP1_LOWER (0x2A)` while in `MEASURE` mode at Zephyr `adi,adxl367`'s default 12.5 Hz ODR (80 ms period) and polled `P0.03` for only 50 ms — missing the first `DATA_RDY` pulse by 4 ms (54 ms measured.)
     - **[ADXL367.pdf p. 60](../../docs/DATASHEETS.md):** Unmapped `INT1` (`INTMAP1_LOWER = 0x00`) enters Hi-Z with a bus keeper that remembers its last level (measured `hiz=1 pu=1 pd=0` immediately after reset).
   - **Fix applied** in [regs.h](../../firmware/band/src/regs.h), [selftest.c](../../firmware/band/src/selftest.c), and host simulator [sim.c](../../firmware/band/tests/host/sim.c):
     - Save `POWER_CTL (0x2D)` and `INTMAP1_LOWER (0x2A)`, enter `STANDBY`, read `XDATA (0x08)` to clear stale `DATA_READY`, map `INTMAP1_LOWER = 0x01` (actively push-pull drives `0`: `hiz=0 pu=0 pd=0`), re-enter `MEASURE` and poll up to 250 ms (observed 145 ms at 12.5 Hz, actively push-pull drives `1`: `hiz=1 pu=1 pd=1`), read `XDATA (0x08)` while `INTMAP1 = 0x01` is still set (clears `DATA_READY` within ≤ 120 µs and actively drives `0`: `hiz=0 pu=0 pd=0`), then restore `INTMAP1_LOWER` in `STANDBY` (leaving the bus keeper latched cleanly at `0`), restore `MEASURE`, and wait for fresh `DATA_READY` before `accel.sample`.
     - Host simulator now enforces `ADXL367.pdf` p. 31 (`accel_intmap1_measure_writes == 0`) and models the Hi-Z bus keeper (`accel_int1_latch`).
   - *Pod impact:* Shared `test_accel()` runs identically on Band Rev D EVT0 hardware, preventing a false `accel.int1` failure on the assembled pod.

2. **Automatic Active `PMIC_INT` (`P1.04`) Continuity Check (`pmic.int`) + `SW2` Schematic Catch:**
   - Checking Nordic's `PCA10195` Sheet 4 schematic (`pca10195_connectivity.SchDoc`) and Zephyr's `mfd_npm13xx.c` showed that `nPM1304-EK` pushbutton `SW2` shorts `GPIO0` (`P12.1`) to `GND`, while `mfd_npm13xx_init()` configures `GPIO0` as `GPOIRQ` (`active-high` = idle 0 V). Pressing `SW2` therefore cannot toggle `PMIC_INT` from `0 → 1` as earlier bench notes assumed.
   - Added an automatic active `0 → 1 → 0` `pmic.int` check in [regs.h](../../firmware/band/src/regs.h), [selftest.c](../../firmware/band/src/selftest.c), and [sim.c](../../firmware/band/tests/host/sim.c) using `nPM1300/1304` `GPIOMODE0` (`0x06:0x00`): pauses the host GPIO IRQ, drives `GPOLOGIC0 (9)` → `GPOLOGIC1 (8)` → restores `orig_mode` (`GPOIRQ = 5`), confirms `P1.04` toggles `0 → 1 → 0`, and re-enables the IRQ. Passed on the first live 1.8 V boot and covers Stage 1, Stage 2, and the Band Rev D EVT0 pod automatically.

3. **Evaluation board notes:**
   - `nPM1304-EK` `P3` (`NTC`) ships **without** a jumper cap (one of the removed `P17` LED caps fits).
   - `nPM1304-EK` `P4` (`2×2` header): right column (toward `U1`) = both `VOUT1`; left column (toward `J4`) = both `GND`.
   - `nRF54L15-DK` `P6` Pin 2 (middle, `nRF54 ◄`) naturally floats to ~0.31 V with `JP1` removed and `J3` powered (`U15 TLV271` high-Z input — normal).
   - `EVAL-ADXL367Z` ships with `2× 1×5` pin headers loose in the box and `J1` (`VS–VDDIO`) shunt cap pre-installed.

---

## 3. Verification Summary

| Test / Run | Key Measured Result | Pass / Fail |
|---|---|---|
| Baseline Restored Run (1.80 V, `P3 = 10 kΩ`) | `pmic.present` (`0x6B` rev `1.1`), `pmic.buck2` off, `pmic.ldsw2` switch/soft-start/act-dischg off, `pmic.int` (`0→1→0`), `chg.config` (4.20/4.10 V, 64 mA `ISET=128`, 125 mA, 10 kΩ), `chg.ntc_window` (+11..+38 / +42 °C), `chg.ntc_temp = 24.897 °C`, `i2c.bus_a` (`0x1D 0x6B`), `accel.id` (`ADXL367 rev 3 AD 1D F7`), `accel.status` (`0x41/0x00`), `accel.int1` (`0→1→0`) | **14/14 PASS** |
| Gravity — Flat (`+Z`) | `x = -48, y = 4, z = 1052 mg` (`|g| = 1.053 g`) | **PASS** |
| Gravity — `90°` On-Edge (`-Y`) | `x = -29, y = -953, z = 41 mg` (`|g| = 0.954 g`) & `x = 46, y = -947, z = 52 mg` (`|g| = 0.950 g`) | **PASS** |
| Gravity — Angled (`XYZ`) | `x = 208, y = -653, z = 747 mg` (`|g| = 1.014 g`) | **PASS** |
| Open-NTC Fail-Safe (`P3` jumper pulled) | `chg.ntc_temp = -88.117 C (outside +11 to +42 C, or NTC open/shorted)`, `chg.disabled`, `chg.error none` | **PASS** |
| Open-NTC Recovery (`P3` 2–3 restored) | `chg.ntc_temp = 24.897 C` restored cleanly | **14/14 PASS** |

---

## 4. Raw Capture Logs

*Captured before the project was named Torc, so the banner shows the earlier working name.*

### Final Verified Stage 1 Run (`14/14 PASS`, `P3 = 10 kΩ` Restored)

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Stage 1 Bus-A self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
PASS  pmic.present         nPM1304 answers at 0x6B
NOTE  pmic.revision        nPM1304 revision 1.1
NOTE  pmic.vbus            VBUS present (0x21)
NOTE  pmic.buck1           on (EK VSET1 jumper; pod retires BUCK1 to U11 TPS62821)
PASS  pmic.buck2           off, as strapped
PASS  pmic.ldsw2           +VSTORE: load-switch mode, soft-start on, active-discharge on, off
PASS  pmic.int             PMIC_INT (P1.04) active toggle 0->1->0 (GPIO0)
PASS  chg.config           nPM1304: 4.20 V norm (code 6) / 4.10 V warm (code 4), 64 mA (ISET=128), 125 mA fixed dischg, 10 k NTC
PASS  chg.ntc_window       charge +11..+38 C @ 4.20 V, +38..+42 C @ 4.10 V, stop > +42 C
PASS  chg.ntc_monitor      battery temperature monitor active
PASS  chg.disabled         charger not enabled
NOTE  chg.vbat             1.298 V (outside 2.8 to 4.25 V: no pack, UVP pack, or wrong pack)
NOTE  chg.ntc_temp         24.897 C
NOTE  chg.die_temp         26.904 C
NOTE  chg.vbus             VBUS present (0x21)
NOTE  chg.status           0x00
PASS  chg.error            none (0x00)
PASS  i2c.bus_a            found 0x1D 0x6B
PASS  accel.id             ADXL367 rev 3 (AD 1D F7)
PASS  accel.status         STATUS=0x41 STATUS2=0x00 (ERR_USER/FUSE/REFRESH clear)
PASS  accel.int1           ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)
PASS  accel.sample         x=208 y=-653 z=747 mg (~1 g)
NOTE  temp.*               no TMP119 at 0x48 (optional on kits)
NOTE  haptic.*             no DA7280 at 0x4A (optional on kits)
NOTE  kits.mode            Stage 1 Bus-A-only mode (1.8 V): TWIM22 Click skipped (Click required for Stages 0 & 2)
NOTE  flash.id             C2 28 17: DK on-board MX25R64
NOTE  pins.idle            PMIC_INT (P1.04) 0, ACC_INT1 (P0.03) 0
---- 14 pass, 0 fail, 14 notes, 0 skipped
SELFTEST RESULT: PASS
```

### Gravity Orientation #1 — Flat (`+Z`)

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Stage 1 Bus-A self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
PASS  pmic.present         nPM1304 answers at 0x6B
NOTE  pmic.revision        nPM1304 revision 1.1
NOTE  pmic.vbus            VBUS present (0x21)
NOTE  pmic.buck1           on (EK VSET1 jumper; pod retires BUCK1 to U11 TPS62821)
PASS  pmic.buck2           off, as strapped
PASS  pmic.ldsw2           +VSTORE: load-switch mode, soft-start on, active-discharge on, off
PASS  chg.config           nPM1304: 4.20 V norm (code 6) / 4.10 V warm (code 4), 64 mA (ISET=128), 125 mA fixed dischg, 10 k NTC
PASS  chg.ntc_window       charge +11..+38 C @ 4.20 V, +38..+42 C @ 4.10 V, stop > +42 C
PASS  chg.ntc_monitor      battery temperature monitor active
PASS  chg.disabled         charger not enabled
NOTE  chg.vbat             1.298 V (outside 2.8 to 4.25 V: no pack, UVP pack, or wrong pack)
NOTE  chg.ntc_temp         24.897 C
NOTE  chg.die_temp         26.111 C
NOTE  chg.vbus             VBUS present (0x21)
NOTE  chg.status           0x00
PASS  chg.error            none (0x00)
PASS  i2c.bus_a            found 0x1D 0x6B
PASS  accel.id             ADXL367 rev 3 (AD 1D F7)
PASS  accel.status         STATUS=0x41 STATUS2=0x00 (ERR_USER/FUSE/REFRESH clear)
PASS  accel.int1           ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)
PASS  accel.sample         x=-48 y=4 z=1052 mg (~1 g)
NOTE  temp.*               no TMP119 at 0x48 (optional on kits)
NOTE  haptic.*             no DA7280 at 0x4A (optional on kits)
NOTE  kits.mode            Stage 1 Bus-A-only mode (1.8 V): TWIM22 Click skipped (Click required for Stages 0 & 2)
NOTE  flash.id             C2 28 17: DK on-board MX25R64
NOTE  pins.idle            PMIC_INT (P1.04) 0, ACC_INT1 (P0.03) 0
---- 13 pass, 0 fail, 14 notes, 0 skipped
SELFTEST RESULT: PASS
```

### Gravity Orientation #2 — `90°` On-Edge (`-Y`, With `pmic.int` Active)

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Stage 1 Bus-A self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
PASS  pmic.present         nPM1304 answers at 0x6B
NOTE  pmic.revision        nPM1304 revision 1.1
NOTE  pmic.vbus            VBUS present (0x21)
NOTE  pmic.buck1           on (EK VSET1 jumper; pod retires BUCK1 to U11 TPS62821)
PASS  pmic.buck2           off, as strapped
PASS  pmic.ldsw2           +VSTORE: load-switch mode, soft-start on, active-discharge on, off
PASS  pmic.int             PMIC_INT (P1.04) active toggle 0->1->0 (GPIO0)
PASS  chg.config           nPM1304: 4.20 V norm (code 6) / 4.10 V warm (code 4), 64 mA (ISET=128), 125 mA fixed dischg, 10 k NTC
PASS  chg.ntc_window       charge +11..+38 C @ 4.20 V, +38..+42 C @ 4.10 V, stop > +42 C
PASS  chg.ntc_monitor      battery temperature monitor active
PASS  chg.disabled         charger not enabled
NOTE  chg.vbat             1.298 V (outside 2.8 to 4.25 V: no pack, UVP pack, or wrong pack)
NOTE  chg.ntc_temp         24.897 C
NOTE  chg.die_temp         26.904 C
NOTE  chg.vbus             VBUS present (0x21)
NOTE  chg.status           0x00
PASS  chg.error            none (0x00)
PASS  i2c.bus_a            found 0x1D 0x6B
PASS  accel.id             ADXL367 rev 3 (AD 1D F7)
PASS  accel.status         STATUS=0x41 STATUS2=0x00 (ERR_USER/FUSE/REFRESH clear)
PASS  accel.int1           ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)
PASS  accel.sample         x=-29 y=-953 z=41 mg (~1 g)
NOTE  temp.*               no TMP119 at 0x48 (optional on kits)
NOTE  haptic.*             no DA7280 at 0x4A (optional on kits)
NOTE  kits.mode            Stage 1 Bus-A-only mode (1.8 V): TWIM22 Click skipped (Click required for Stages 0 & 2)
NOTE  flash.id             C2 28 17: DK on-board MX25R64
NOTE  pins.idle            PMIC_INT (P1.04) 0, ACC_INT1 (P0.03) 0
---- 14 pass, 0 fail, 14 notes, 0 skipped
SELFTEST RESULT: PASS
```

### Open-NTC Hardware Fail-Safe (`EK P3` Jumper Removed)

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Stage 1 Bus-A self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
PASS  pmic.present         nPM1304 answers at 0x6B
NOTE  pmic.revision        nPM1304 revision 1.1
NOTE  pmic.vbus            VBUS present (0x21)
NOTE  pmic.buck1           on (EK VSET1 jumper; pod retires BUCK1 to U11 TPS62821)
PASS  pmic.buck2           off, as strapped
PASS  pmic.ldsw2           +VSTORE: load-switch mode, soft-start on, active-discharge on, off
PASS  pmic.int             PMIC_INT (P1.04) active toggle 0->1->0 (GPIO0)
PASS  chg.config           nPM1304: 4.20 V norm (code 6) / 4.10 V warm (code 4), 64 mA (ISET=128), 125 mA fixed dischg, 10 k NTC
PASS  chg.ntc_window       charge +11..+38 C @ 4.20 V, +38..+42 C @ 4.10 V, stop > +42 C
PASS  chg.ntc_monitor      battery temperature monitor active
PASS  chg.disabled         charger not enabled
NOTE  chg.vbat             1.298 V (outside 2.8 to 4.25 V: no pack, UVP pack, or wrong pack)
NOTE  chg.ntc_temp         -88.117 C (outside +11 to +42 C, or NTC open/shorted)
NOTE  chg.die_temp         26.904 C
NOTE  chg.vbus             VBUS present (0x21)
NOTE  chg.status           0x00
PASS  chg.error            none (0x00)
PASS  i2c.bus_a            found 0x1D 0x6B
PASS  accel.id             ADXL367 rev 3 (AD 1D F7)
PASS  accel.status         STATUS=0x41 STATUS2=0x00 (ERR_USER/FUSE/REFRESH clear)
PASS  accel.int1           ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)
PASS  accel.sample         x=197 y=-665 z=743 mg (~1 g)
NOTE  temp.*               no TMP119 at 0x48 (optional on kits)
NOTE  haptic.*             no DA7280 at 0x4A (optional on kits)
NOTE  kits.mode            Stage 1 Bus-A-only mode (1.8 V): TWIM22 Click skipped (Click required for Stages 0 & 2)
NOTE  flash.id             C2 28 17: DK on-board MX25R64
NOTE  pins.idle            PMIC_INT (P1.04) 0, ACC_INT1 (P0.03) 0
---- 14 pass, 0 fail, 14 notes, 0 skipped
SELFTEST RESULT: PASS
```
