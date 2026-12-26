# Stage 2: all sensors together

**Date:** 2026-12-08  
**How to repeat it:** [KIT_WIRING.md](../../firmware/band/KIT_WIRING.md)  
**Result:** **PASS** — **`19/19` self-test checks PASS on first run** (`0 fail, 0 skipped`) with all three evaluation kits (`nPM1304-EK` + `EVAL-ADXL367Z` + `MIKROE-6851` Click) operating simultaneously under `nRF54L15-DK` on two independent I²C buses (`TWIM21` Bus A + `TWIM22` Click) and all three hardware interrupt lines (`PMIC_INT P1.04`, `ACC_INT1 P0.03`, `AFE_INT P1.06`) actively verified `0 → 1 → 0`.

---

## 1. Test Setup & Hardware Verified

| Item | Verified Detail |
|---|---|
| Host MCU Kit | Nordic `nRF54L15-DK` (`PCA10156 Rev 1.0.0`), `P6 JP1` removed, `VCOM0 = ON` (`HWFC autodetect lines = OFF`), `VCOM1 = OFF`, `Power to LEDs = OFF` |
| PMIC Eval Kit | Nordic `nPM1304-EK` (`PCA10195 Rev 0.9.0`, `nPM1304` rev `1.1`, Bus A `0x6B`), `J5` unplugged, powered via USB-C `J4`, `P13 = VSET1–RSET1 (1.8 V)`, `P14 = VSET2–RSET2 (3.0 V)`, `P18 = VDDIO–VOUT2 (3.0 V)`, `P3 = 2–3 (10 kΩ = 25 °C)`, `P17` LED caps removed, `SW5 = OFF` |
| Accelerometer Kit | Analog Devices `EVAL-ADXL367Z` (`02_069054` Rev B, `ADXL367` rev `3`, Bus A `0x1D`), powered from `EK P5 VOUT2` (3.00 V; rated 1.1–3.6 V per [ADXL367.pdf](../../docs/DATASHEETS.md) p. 1), `J1` bridging `VS–VDDIO`, `SCLK = GND`, `MISO/ASEL = GND`, `INT1 → DK P0.03` |
| Optical Sensor Kit | MikroElektronika `MIKROE-6851` Life Metrics Click (`AS7058A` `SILICON_ID 0x92`, `PRODUCT_ID 0x01`, `TWIM22 0x55` + `SFH 7074`), 3.3V powered from `DK VDD:IO` (3.00 V, buffered from `P6 Pin 2` via `PCA10156` Sheet 6 `U15 TLV271` + `Q4 PBSS4330PA`), +5V powered from `DK P5V0`, `SCL → P1.11`, `SDA → P1.10`, `IT1 → P1.06` |
| DMM Pre-Checks (Klein `MM325`) | Standalone `EK P5 VOUT2 = 3.00 V` (right column toward `U1`; left column toward `J4` = `GND`) verified before wiring; live fingertip optical capture |
| Firmware & Toolchain | `firmware/band` Stage 2 full-kits build (`/tmp/band-build-dk`), `nRF Connect SDK v3.4.2` / `Zephyr OS v4.4.2`, `173/173` host tests passing |
| Console Port | `VCOM0` (`/dev/tty.usbmodem*`, `115200 8N1`), hardware reset via `nrfutil device reset --reset-kind RESET_PIN` |

---

## 2. Verification Summary (`19/19 PASS`)

| Subsystem | Check(s) | Measured Live Result | Status |
|---|---|---|---|
| **PMIC & Rails** (`TWIM21 0x6B`) | `pmic.present`, `pmic.ldsw2`, `pmic.int` | `nPM1304` rev `1.1`, `BUCK1`/`BUCK2` on per Stage 2 straps, `LDSW2` (`+VSTORE`) load-switch mode, soft-start on, active-discharge on, switched off, **`PMIC_INT (P1.04)` active `0 → 1 → 0`** | **3/3 PASS** |
| **Charger & NTC** (`TWIM21 0x6B`) | `chg.config`, `chg.ntc_window`, `chg.ntc_monitor`, `chg.disabled`, `chg.error` | 4.20 V norm (code `6`) / 4.10 V warm (code `4`), 64 mA (`ISET=128`), 125 mA dischg, 10 kΩ NTC (24.897 °C, window +11..+38/+42 °C), charger disabled, `error 0x00` | **5/5 PASS** |
| **Quiet Bus A & Accel** (`TWIM21 0x1D`) | `i2c.bus_a`, `accel.id`, `accel.status`, `accel.int1`, `accel.sample` | `found 0x1D 0x6B`, `ADXL367 rev 3 (AD 1D F7)`, `STATUS=0x41 STATUS2=0x00`, **`ACC_INT1 (P0.03)` active `0 → 1 → 0`**, gravity `x=130 y=-667 z=772 mg` (1.029 g) | **5/5 PASS** |
| **Optical AFE & PPG** (`TWIM22 0x55`, fingertip) | `afe.id`, `afe.ppg`, `afe.ppg_g2`, `afe.ppg_red`, `afe.ppg_ir`, `afe.int` | `AS7058A SILICON_ID 0x92` (`PRODUCT_ID 0x01`); Green `LED1→PD2` 3×32 (`delta +328.2k..+347.2k`, `p2p 15.5k..19.4k`, clear arterial pulse `677.9k → 662.3k → 676.4k` ~2.3% AC/DC); Green `LED1→PD3` (`+423.4k`); Red `LED2→PD5` (`+525.9k`); IR `LED3→PD5` (`+373.1k`); all `lowvds=0x00`; **`AFE_INT (P1.06)` active `0 → 1 → 0`** | **6/6 PASS** |

---

## 3. Raw Capture Log (Stage 2 Full Bench Stack — Live Fingertip)

*Captured before the project was named Torc, so the banner shows the earlier working name.*

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Stage 2 full kits self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
PASS  pmic.present         nPM1304 answers at 0x6B
NOTE  pmic.revision        nPM1304 revision 1.1
NOTE  pmic.vbus            VBUS present (0x21)
NOTE  pmic.buck1           on (EK VSET1 jumper; pod retires BUCK1 to U11 TPS62821)
NOTE  pmic.buck2           on (EK VSET2 jumper; pod grounds VSET2)
PASS  pmic.ldsw2           +VSTORE: load-switch mode, soft-start on, active-discharge on, off
PASS  pmic.int             PMIC_INT (P1.04) active toggle 0->1->0 (GPIO0)
PASS  chg.config           nPM1304: 4.20 V norm (code 6) / 4.10 V warm (code 4), 64 mA (ISET=128), 125 mA fixed dischg, 10 k NTC
PASS  chg.ntc_window       charge +11..+38 C @ 4.20 V, +38..+42 C @ 4.10 V, stop > +42 C
PASS  chg.ntc_monitor      battery temperature monitor active
PASS  chg.disabled         charger not enabled
NOTE  chg.vbat             1.274 V (outside 2.8 to 4.25 V: no pack, UVP pack, or wrong pack)
NOTE  chg.ntc_temp         24.897 C
NOTE  chg.die_temp         26.904 C
NOTE  chg.vbus             VBUS present (0x21)
NOTE  chg.status           0x00
PASS  chg.error            none (0x00)
PASS  i2c.bus_a            found 0x1D 0x6B
PASS  accel.id             ADXL367 rev 3 (AD 1D F7)
PASS  accel.status         STATUS=0x41 STATUS2=0x00 (ERR_USER/FUSE/REFRESH clear)
PASS  accel.int1           ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)
PASS  accel.sample         x=130 y=-667 z=772 mg (~1 g)
NOTE  temp.*               no TMP119 at 0x48 (optional on kits)
NOTE  haptic.*             no DA7280 at 0x4A (optional on kits)
NOTE  afe.power            AVDD_EN (P0.02) high (kits Click I2C 0x55; no TPS61299)
PASS  afe.id               AS7058A (I2C 0x55 Click): SILICON_ID 0x92
NOTE  afe.part_id          PRODUCT_ID 0x01, otp_part_id 0
NOTE  afe.ppg.cycle        cycle 1/3: off=340051 on=668228 delta=328177 p2p=15540 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c1       [00..07]: 340023,340051,340061,340016,340018,340061,340027,340063
NOTE  afe.ppg_off.c1       [08..15]: 340060,340051,340064,340070,340057,340040,340033,340088
NOTE  afe.ppg_off.c1       [16..23]: 340065,340064,340097,340061,340049,340042,340043,340063
NOTE  afe.ppg_off.c1       [24..31]: 340045,340055,340054,340069,340024,340035,340033,340057
NOTE  afe.ppg_on.c1        [00..07]: 677871,674211,670687,667868,665700,664255,663390,662890
NOTE  afe.ppg_on.c1        [08..15]: 662610,662381,662331,662635,663159,663939,664787,665634
NOTE  afe.ppg_on.c1        [16..23]: 666426,667007,667411,667733,668059,668453,668872,669472
NOTE  afe.ppg_on.c1        [24..31]: 670128,670884,671765,672696,673633,674546,675481,676392
NOTE  afe.ppg.cycle        cycle 2/3: off=340054 on=679500 delta=339446 p2p=19438 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c2       [00..07]: 340043,340074,340048,340100,340108,340150,340079,340099
NOTE  afe.ppg_off.c2       [08..15]: 340046,340032,340017,340017,340063,340051,340052,340052
NOTE  afe.ppg_off.c2       [16..23]: 340066,340083,340069,340050,340089,340072,340090,340044
NOTE  afe.ppg_off.c2       [24..31]: 340058,340015,340009,339990,340008,340016,340025,340027
NOTE  afe.ppg_on.c2        [00..07]: 670864,670907,671057,671565,672254,673123,673946,674681
NOTE  afe.ppg_on.c2        [08..15]: 675114,675458,675869,676078,676407,676789,677238,677892
NOTE  afe.ppg_on.c2        [16..23]: 678548,679402,680224,680996,681951,682778,683698,684547
NOTE  afe.ppg_on.c2        [24..31]: 685237,686031,686832,687506,688157,688920,689633,690302
NOTE  afe.ppg.cycle        cycle 3/3: off=340048 on=687273 delta=347225 p2p=19379 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c3       [00..07]: 340084,340104,340048,340086,340046,340063,340072,340062
NOTE  afe.ppg_off.c3       [08..15]: 340081,340046,340069,340073,340034,340030,340044,340053
NOTE  afe.ppg_off.c3       [16..23]: 340026,340068,340034,340015,340055,340012,340028,340029
NOTE  afe.ppg_off.c3       [24..31]: 340023,340030,340032,340027,340021,340032,340053,340061
NOTE  afe.ppg_on.c3        [00..07]: 678217,678471,678675,678944,679206,679551,680049,680675
NOTE  afe.ppg_on.c3        [08..15]: 681424,682188,682979,683805,684649,685481,686256,687106
NOTE  afe.ppg_on.c3        [16..23]: 687875,688720,689371,690047,690723,691263,691907,692522
NOTE  afe.ppg_on.c3        [24..31]: 693158,693725,694291,694957,695574,696295,697048,697596
PASS  afe.ppg              Click I2C LED1->PD2 64 Hz (3 cycles x 32 smp): last off=340048 on=687273 delta=[328177..347225] min_p2p=15540 lowvds=0x00
PASS  afe.ppg_g2           Click Green LED1->PD3 (SFH7074 PD2) 64 Hz: off=339470 on=762858 delta=423388 p2p=13536 lowvds=0x00
PASS  afe.ppg_red          Click Red LED2->PD5 (SFH7074 PD3) 64 Hz: off=346763 on=872646 delta=525883 p2p=13435 lowvds=0x00
PASS  afe.ppg_ir           Click IR LED3->PD5 (SFH7074 PD3) 64 Hz: off=346809 on=719954 delta=373145 p2p=16359 lowvds=0x00
PASS  afe.int              AFE_INT (P1.06) active toggle 0->1->0 (FIFO threshold IRQ, int_inv=1)
NOTE  flash.id             C2 28 17: DK on-board MX25R64
NOTE  pins.idle            PMIC_INT (P1.04) 0, ACC_INT1 (P0.03) 0
---- 19 pass, 0 fail, 43 notes, 0 skipped
SELFTEST RESULT: PASS
```
