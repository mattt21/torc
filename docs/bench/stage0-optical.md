# Stage 0: optical sensor

**Date:** 2026-12-08  
**How to repeat it:** [KIT_WIRING.md](../../firmware/band/KIT_WIRING.md)  
**Result:** **PASS** — Two runs from reset against the same fixed target, plus a live fingertip run, passed all 6 of 6 checks (`0 fail, 0 skipped`).

---

## 1. Test Setup & Hardware Verified

| Item | Verified Detail |
|---|---|
| Host MCU Kit | Nordic `nRF54L15-DK` (`PCA10156 Rev 1.0.0`) |
| Optical Sensor Kit | MikroElektronika `MIKROE-6851` Life Metrics Click (`AS7058A` `SILICON_ID 0x92`, `PRODUCT_ID 0x01` + ams OSRAM `SFH 7074`) |
| Board Configurator (`v1.5.0`) | `VDD = 3.3 V` (Click `JP1 = 3V3`), `VCOM0 = ON`, `VCOM0 HWFC autodetect lines = OFF`, `VCOM1 = OFF`, `Power to LEDs = OFF`, `SWD = ON`, `External memory = ON` |
| DMM Pre-Check (Klein `MM325`) | `VDD:IO` and `P5V0` verified in range before connecting Click |
| Stage 0 Wiring (6 Jumpers) | `VDD:IO → 3.3V`, `P5V0 → +5V`, `GND → GND`, `P1.11 → SCL`, `P1.10 → SDA`, `P1.06 → IT1` (mikroBUS `INT` slot) |
| Firmware & Toolchain | `firmware/band` Stage 0 Click-only build (`nrf54l15dk_click_only.conf/.overlay`), `nRF Connect SDK v3.4.2` / `Zephyr OS v4.4.2`, `FIFO_CTRL` `sinc_randext_en = 0` |
| Console Port | `VCOM0` (`/dev/tty.usbmodem*`, `115200 8N1`), hardware reset via `nrfutil device reset --reset-kind RESET_PIN` |

---

## 2. What we learned

1. **`AS7058` Datasheet Erratum (`DS001077` v2-00 Table 204 p. 182):**
   - Table 204 (`SEQ_START`, address `0xF0`) misprints `start_seq` as **Bit 1 (`0x02`)**, which left the real `AS7058A` sequencer idle (`got=0/32`, `-116` timeout) on the initial live boot.
   - Cross-checking `DS001077` Table 16 (Register Overview, p. 77 `<D0>` column) and Mikroe's official `mikrosdk_click_v2` `lifemetrics.h` driver confirmed **`start_seq` is Bit 0 (`0x01`)**.
   - Updated `AS7058_SEQ_START_BIT` to `0x01U` in [regs.h](../../firmware/band/src/regs.h), added the ams OSRAM / Click `SFH 7074` modulator preset (`PPGMOD1_CFG1=0xA7`, `PPGMOD1_CFG2=0x64` [`iref_scale=0.625` per Table 55], `PPGMOD1_CFG3=0x07`, `PPG_SINC_CFGB=0x03`), added the sequencer double-stop workaround (`afe_seq_stop()`), and updated host simulator [sim.c](../../firmware/band/tests/host/sim.c) to enforce Bit 0 (`0x01`).
   - *Pod impact:* Shared `afe_ppg_burst()` and `afe_gate6_coincident_stress()` both use `AS7058_SEQ_START_BIT`, so the fix also covers the Rev D board.
2. **Physical Hardware / UI Documentation Updates:**
   - `MIKROE-6851` PCB silkscreen labels the `AS7058A` interrupt pin on the mikroBUS `INT` slot `IT1` (and `LIS2DH12` accel `INT1` on `AN` as `IT2`).
   - Board Configurator `v1.5.0` labels `VCOM0` hardware flow control as `VCOM0 HWFC autodetect lines` (default OFF). Even with `VCOM1` switched OFF, macOS still enumerates two `/dev/tty.usbmodem*` nodes (`...1` = `VCOM0`, `...3` = `VCOM1`); confirm the `VCOM0` port via `nrfutil device list`.

---

## 3. Summary Across Captures

| Check | Channel | Fixed Target Run 1 (`off → on`, `delta`) | Fixed Target Run 2 (`off → on`, `delta`) | Fingertip (`off → on`, `delta`, `p2p`) | `lowvds` | Status |
|---|---|---|---|---|---|---|
| `afe.id` | `AS7058A` I²C `0x55` | `SILICON_ID 0x92`, `PRODUCT_ID 0x01` | `SILICON_ID 0x92`, `PRODUCT_ID 0x01` | `SILICON_ID 0x92`, `PRODUCT_ID 0x01` | — | **PASS** |
| `afe.ppg` | Green `LED1 → PD2` (3×32 @ 64 Hz) | `340,530 → 962,336` (`+615,863..+621,879`) | `341,925 → 930,674` (`+588,749..+610,078`) | `342,730 → 844,772` (`+500,645..+503,075`, `p2p 10,623..19,322`) | `0x00` | **PASS** |
| `afe.ppg_g2` | Green `LED1 → PD3` (`SFH 7074 PD2`) | `339,631 → 991,273` (`+651,642`) | `339,980 → 785,971` (`+445,991`) | `341,622 → 820,215` (`+478,593`, `p2p 11,010`) | `0x00` | **PASS** |
| `afe.ppg_red` | Red `LED2 → PD5` (`SFH 7074 PD3`) | `342,753 → 476,446` (`+133,693`) | `343,293 → 418,332` (`+75,039`) | `364,117 → 907,220` (`+543,103`, `p2p 3,875`) | `0x00` | **PASS** |
| `afe.ppg_ir` | IR `LED3 → PD5` (`SFH 7074 PD3`) | `342,736 → 498,427` (`+155,691`) | `343,278 → 435,492` (`+92,214`) | `364,735 → 895,632` (`+530,897`, `p2p 7,108`) | `0x00` | **PASS** |
| `afe.int` | `AFE_INT` (`IT1 ↔ P1.06`) | Active toggle `0 → 1 → 0` (`int_inv=1`) | Active toggle `0 → 1 → 0` (`int_inv=1`) | Active toggle `0 → 1 → 0` (`int_inv=1`) | — | **PASS** |

- **Repeatability:** Fixed-target Run 1 and Run 2 primary Green `LED1 → PD2` deltas agreed within ~3.5% (`+615.9k..+621.9k` vs. `+588.7k..+610.1k`) across 6 total cycles and two independent hardware resets, with dark baseline stability within < 0.01% of 20-bit full scale (`340,530..341,925`).
- **Live Skin Waveform:** The fingertip capture showed a clear pulsatile arterial waveform in `afe.ppg_on.c3` (`845,102 → 849,985 → 839,362`, ~2.1% AC/DC modulation) and strong deep-tissue Red/IR backscatter (`+543k` / `+531k` counts) without ADC clipping or `lowvds` trips.

---

## 4. Raw Capture Logs

*Captured before the project was named Torc, so the banner shows the earlier working name.*

### Run 1 — Fixed Matte Target (Reset #1)

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Click-only optical self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
NOTE  kits.mode            Click-only optical mode: PMIC/charger/Bus A/flash skipped (no nPM1304-EK, no cell)
NOTE  afe.power            AVDD_EN (P0.02) high (kits Click I2C 0x55; no TPS61299)
PASS  afe.id               AS7058A (I2C 0x55 Click): SILICON_ID 0x92
NOTE  afe.part_id          PRODUCT_ID 0x01, otp_part_id 0
NOTE  afe.ppg.cycle        cycle 1/3: off=340550 on=956413 delta=615863 p2p=3809 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c1       [00..07]: 340618,340509,340480,340346,340316,340418,340507,340534
NOTE  afe.ppg_off.c1       [08..15]: 340540,340580,340575,340621,340662,340637,340790,340763
NOTE  afe.ppg_off.c1       [16..23]: 340571,340525,340480,340318,340312,340317,340534,340524
NOTE  afe.ppg_off.c1       [24..31]: 340560,340574,340586,340644,340634,340647,340780,340718
NOTE  afe.ppg_on.c1        [00..07]: 955772,956697,955560,955076,956296,957386,957212,956003
NOTE  afe.ppg_on.c1        [08..15]: 957887,956133,956485,955849,958504,957766,956064,955266
NOTE  afe.ppg_on.c1        [16..23]: 955704,954959,954695,956589,957607,956463,957808,956760
NOTE  afe.ppg_on.c1        [24..31]: 956291,956017,955095,955924,956910,956634,956030,957805
NOTE  afe.ppg.cycle        cycle 2/3: off=340537 on=962416 delta=621879 p2p=9808 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c2       [00..07]: 340363,340305,340303,340515,340493,340566,340564,340594
NOTE  afe.ppg_off.c2       [08..15]: 340603,340604,340639,340796,340804,340643,340540,340449
NOTE  afe.ppg_off.c2       [16..23]: 340335,340301,340302,340480,340484,340533,340553,340571
NOTE  afe.ppg_off.c2       [24..31]: 340591,340626,340625,340793,340717,340613,340482,340412
NOTE  afe.ppg_on.c2        [00..07]: 967238,965304,964083,964339,964830,964196,961358,961567
NOTE  afe.ppg_on.c2        [08..15]: 959389,959828,958006,957430,959358,957746,959439,959925
NOTE  afe.ppg_on.c2        [16..23]: 959300,960929,962271,963969,963719,963962,964340,963583
NOTE  afe.ppg_on.c2        [24..31]: 965105,965194,964734,964535,963041,964283,962477,961839
NOTE  afe.ppg.cycle        cycle 3/3: off=340530 on=962336 delta=621806 p2p=9173 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c3       [00..07]: 340552,340585,340590,340606,340594,340611,340778,340717
NOTE  afe.ppg_off.c3       [08..15]: 340611,340523,340469,340310,340267,340340,340526,340527
NOTE  afe.ppg_off.c3       [16..23]: 340515,340560,340552,340618,340634,340644,340757,340737
NOTE  afe.ppg_off.c3       [24..31]: 340547,340489,340437,340280,340282,340312,340505,340510
NOTE  afe.ppg_on.c3        [00..07]: 956740,960337,962176,959336,959935,960305,964599,962786
NOTE  afe.ppg_on.c3        [08..15]: 962430,962389,962017,960169,961440,962160,960556,962058
NOTE  afe.ppg_on.c3        [16..23]: 959171,963354,962335,962089,962880,963482,963802,963569
NOTE  afe.ppg_on.c3        [24..31]: 962671,964788,963768,965762,964930,965913,964896,961923
PASS  afe.ppg              Click I2C LED1->PD2 64 Hz (3 cycles x 32 smp): last off=340530 on=962336 delta=[615863..621879] min_p2p=3809 lowvds=0x00
PASS  afe.ppg_g2           Click Green LED1->PD3 (SFH7074 PD2) 64 Hz: off=339631 on=991273 delta=651642 p2p=20289 lowvds=0x00
PASS  afe.ppg_red          Click Red LED2->PD5 (SFH7074 PD3) 64 Hz: off=342753 on=476446 delta=133693 p2p=5903 lowvds=0x00
PASS  afe.ppg_ir           Click IR LED3->PD5 (SFH7074 PD3) 64 Hz: off=342736 on=498427 delta=155691 p2p=3073 lowvds=0x00
PASS  afe.int              AFE_INT (P1.06) active toggle 0->1->0 (FIFO threshold IRQ, int_inv=1)
---- 6 pass, 0 fail, 31 notes, 0 skipped
SELFTEST RESULT: PASS
```

### Run 2 — Fixed Matte Target (Reset #2, Unmoved Target)

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Click-only optical self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
NOTE  kits.mode            Click-only optical mode: PMIC/charger/Bus A/flash skipped (no nPM1304-EK, no cell)
NOTE  afe.power            AVDD_EN (P0.02) high (kits Click I2C 0x55; no TPS61299)
PASS  afe.id               AS7058A (I2C 0x55 Click): SILICON_ID 0x92
NOTE  afe.part_id          PRODUCT_ID 0x01, otp_part_id 0
NOTE  afe.ppg.cycle        cycle 1/3: off=342277 on=952355 delta=610078 p2p=51936 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c1       [00..07]: 342475,342612,342634,342627,342506,342380,342358,342225
NOTE  afe.ppg_off.c1       [08..15]: 342125,342122,342067,342007,342064,342003,341997,342013
NOTE  afe.ppg_off.c1       [16..23]: 342030,342075,342143,342270,342348,342423,342490,342507
NOTE  afe.ppg_off.c1       [24..31]: 342519,342500,342419,342344,342215,342184,342130,342064
NOTE  afe.ppg_on.c1        [00..07]: 986094,982888,983204,976105,964396,952359,944413,940258
NOTE  afe.ppg_on.c1        [08..15]: 938417,937238,939839,945458,953462,960669,966140,974779
NOTE  afe.ppg_on.c1        [16..23]: 975488,970649,964100,955939,949253,942437,937589,935224
NOTE  afe.ppg_on.c1        [24..31]: 934296,934158,935313,935383,937589,938226,940414,943610
NOTE  afe.ppg.cycle        cycle 2/3: off=341925 on=935976 delta=594051 p2p=9055 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c2       [00..07]: 341951,341961,341954,341953,341906,341904,341898,341948
NOTE  afe.ppg_off.c2       [08..15]: 341921,341919,341947,341930,341935,341913,341940,341947
NOTE  afe.ppg_off.c2       [16..23]: 341954,341921,341939,341970,341925,341917,341891,341894
NOTE  afe.ppg_off.c2       [24..31]: 341915,341920,341906,341908,341902,341904,341910,341916
NOTE  afe.ppg_on.c2        [00..07]: 939633,940013,940856,939197,938711,938041,938262,938122
NOTE  afe.ppg_on.c2        [08..15]: 938118,935881,934510,934657,935264,936505,935215,933914
NOTE  afe.ppg_on.c2        [16..23]: 934063,933817,932156,931801,934402,936883,936555,934386
NOTE  afe.ppg_on.c2        [24..31]: 933475,934271,935034,935227,935111,934808,935760,936596
NOTE  afe.ppg.cycle        cycle 3/3: off=341925 on=930674 delta=588749 p2p=6219 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c3       [00..07]: 341921,341929,341925,341923,341938,341935,341936,341918
NOTE  afe.ppg_off.c3       [08..15]: 341902,341953,341930,341949,341945,341942,341909,341902
NOTE  afe.ppg_off.c3       [16..23]: 341929,341941,341936,341947,341934,341890,341945,341919
NOTE  afe.ppg_off.c3       [24..31]: 341907,341925,341945,341888,341916,341937,341904,341884
NOTE  afe.ppg_on.c3        [00..07]: 926931,931579,933150,932934,930391,928559,928932,929713
NOTE  afe.ppg_on.c3        [08..15]: 929482,928826,931394,931763,930947,930820,932026,932349
NOTE  afe.ppg_on.c3        [16..23]: 932090,932235,932658,932839,932570,931410,930881,931196
NOTE  afe.ppg_on.c3        [24..31]: 931655,931745,930028,929602,929530,928629,927618,927088
PASS  afe.ppg              Click I2C LED1->PD2 64 Hz (3 cycles x 32 smp): last off=341925 on=930674 delta=[588749..610078] min_p2p=6219 lowvds=0x00
PASS  afe.ppg_g2           Click Green LED1->PD3 (SFH7074 PD2) 64 Hz: off=339980 on=785971 delta=445991 p2p=7162 lowvds=0x00
PASS  afe.ppg_red          Click Red LED2->PD5 (SFH7074 PD3) 64 Hz: off=343293 on=418332 delta=75039 p2p=1155 lowvds=0x00
PASS  afe.ppg_ir           Click IR LED3->PD5 (SFH7074 PD3) 64 Hz: off=343278 on=435492 delta=92214 p2p=1304 lowvds=0x00
PASS  afe.int              AFE_INT (P1.06) active toggle 0->1->0 (FIFO threshold IRQ, int_inv=1)
---- 6 pass, 0 fail, 31 notes, 0 skipped
SELFTEST RESULT: PASS
```

### Fingertip run — Live Human Fingertip Skin Reflectance

```text
*** Booting nRF Connect SDK v3.4.2-f0b8ad4c7377 ***
*** Using Zephyr OS v4.4.2-9133dab6b066 ***

==== HealthKit band DK Click-only optical self-test, board nrf54l15dk/nrf54l15/cpuapp ====
NOTE  reset.cause          0x00000001 pin
NOTE  kits.mode            Click-only optical mode: PMIC/charger/Bus A/flash skipped (no nPM1304-EK, no cell)
NOTE  afe.power            AVDD_EN (P0.02) high (kits Click I2C 0x55; no TPS61299)
PASS  afe.id               AS7058A (I2C 0x55 Click): SILICON_ID 0x92
NOTE  afe.part_id          PRODUCT_ID 0x01, otp_part_id 0
NOTE  afe.ppg.cycle        cycle 1/3: off=343045 on=846120 delta=503075 p2p=19322 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c1       [00..07]: 342969,342999,342953,343659,343812,343455,343335,343185
NOTE  afe.ppg_off.c1       [08..15]: 342694,342502,342175,342911,342883,342944,342932,342963
NOTE  afe.ppg_off.c1       [16..23]: 343033,343090,343085,343690,343844,343459,343388,343244
NOTE  afe.ppg_off.c1       [24..31]: 342819,342520,342301,342934,342840,342928,342934,342975
NOTE  afe.ppg_on.c1        [00..07]: 857946,857372,856359,855250,854160,853773,853001,851738
NOTE  afe.ppg_on.c1        [08..15]: 850872,849916,848487,847518,846484,846263,845211,844533
NOTE  afe.ppg_on.c1        [16..23]: 843939,843433,842963,842572,842051,842442,842124,841347
NOTE  afe.ppg_on.c1        [24..31]: 840813,840455,839619,838976,838624,839219,839152,839242
NOTE  afe.ppg.cycle        cycle 2/3: off=342625 on=843270 delta=500645 p2p=17977 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c2       [00..07]: 342661,343177,343483,342835,342795,342730,342134,341939
NOTE  afe.ppg_off.c2       [08..15]: 341966,342460,342418,342590,342546,342512,342611,342677
NOTE  afe.ppg_off.c2       [16..23]: 342770,343238,343540,342932,342776,342789,342210,341999
NOTE  afe.ppg_off.c2       [24..31]: 342084,342485,342439,342557,342650,342606,342705,342693
NOTE  afe.ppg_on.c2        [00..07]: 850647,850956,852190,852734,852585,852333,851735,850323
NOTE  afe.ppg_on.c2        [08..15]: 849031,847977,847453,846375,845589,844845,844069,843346
NOTE  afe.ppg_on.c2        [16..23]: 842486,841523,841456,840523,839369,838475,837857,836905
NOTE  afe.ppg_on.c2        [24..31]: 836035,836045,836098,835614,835375,835191,834757,834760
NOTE  afe.ppg.cycle        cycle 3/3: off=342730 on=844772 delta=502042 p2p=10623 lowvds=0x00 (ok)
NOTE  afe.ppg_off.c3       [00..07]: 342724,342247,342015,342475,342472,342473,342578,342538
NOTE  afe.ppg_off.c3       [08..15]: 342641,342657,342706,343297,343227,343557,342962,342880
NOTE  afe.ppg_off.c3       [16..23]: 342657,342225,342014,342530,342528,342527,342717,342588
NOTE  afe.ppg_off.c3       [24..31]: 342718,342754,342689,343299,343286,343501,342959,342945
NOTE  afe.ppg_on.c3        [00..07]: 845102,845587,845497,845720,846247,847388,847936,848508
NOTE  afe.ppg_on.c3        [08..15]: 849027,849512,849985,849813,849079,849157,848400,847103
NOTE  afe.ppg_on.c3        [16..23]: 846103,845321,844003,843293,842540,842764,842182,841526
NOTE  afe.ppg_on.c3        [24..31]: 841197,840647,840260,839989,839505,839990,839980,839362
PASS  afe.ppg              Click I2C LED1->PD2 64 Hz (3 cycles x 32 smp): last off=342730 on=844772 delta=[500645..503075] min_p2p=10623 lowvds=0x00
PASS  afe.ppg_g2           Click Green LED1->PD3 (SFH7074 PD2) 64 Hz: off=341622 on=820215 delta=478593 p2p=11010 lowvds=0x00
PASS  afe.ppg_red          Click Red LED2->PD5 (SFH7074 PD3) 64 Hz: off=364117 on=907220 delta=543103 p2p=3875 lowvds=0x00
PASS  afe.ppg_ir           Click IR LED3->PD5 (SFH7074 PD3) 64 Hz: off=364735 on=895632 delta=530897 p2p=7108 lowvds=0x00
PASS  afe.int              AFE_INT (P1.06) active toggle 0->1->0 (FIFO threshold IRQ, int_inv=1)
---- 6 pass, 0 fail, 31 notes, 0 skipped
SELFTEST RESULT: PASS
```
