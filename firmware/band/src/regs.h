/*
 * Register addresses the Band Rev D self-test reads directly, each with its
 * datasheet / SDK source. Everything else goes through a Zephyr driver.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef BAND_REGS_H_
#define BAND_REGS_H_

/* ---- nPM1300 (I2C 0x6B, 16-bit register address = base, offset) ----------
 * Source: Nordic Semiconductor nPM1300 Product Specification and the nPM13xx
 * drivers in nRF Connect SDK (mfd_npm13xx.c, regulator_npm13xx.c,
 * npm13xx_charger.c). Accessed through mfd_npm13xx_reg_read().
 */
#define NPM_MAIN_BASE         0x00U
#define NPM_MAIN_VERSION      0x26U /* 2 bytes: major, minor (low nibble) */

#define NPM_VBUS_BASE         0x02U
#define NPM_VBUS_STATUS       0x07U /* bit 0: VBUS present */
/* Note: base 0x02 offset 0x08 (LDO soft-start) is nPM1304 rev >=1.1 only; do not read on nPM1300. */

#define NPM_CHGR_BASE         0x03U
#define NPM_CHGR_EN_SET       0x04U /* reads back bit 0 = charger enabled */
#define NPM_CHGR_EN_CLR       0x05U /* write 1: charger off */
#define NPM_CHGR_DIS_SET      0x06U /* BCHGDISABLESET: bit 0 recharge disabled, bit 1 DISABLENTC */
#define NPM_CHGR_DIS_CLR      0x07U /* BCHGDISABLECLR: write 1 to clear the same bits */
#define NPM_CHGR_DIS_NTC      0x02U /* DISABLENTC: battery temperature monitoring bypassed when 1 */
#define NPM_CHGR_ISET_MSB     0x08U /* nPM1300: 9-bit ISET[8:1], 4 mA per LSB (range 32..800 mA) */
#define NPM_CHGR_ISET_LSB     0x09U /* nPM1300: 9-bit ISET[0], 2 mA per LSB (0 or 1) */
#define NPM_CHGR_DISCHG_MSB   0x0AU /* BCHGISETDISCHARGEMSB: 42 = 200 mA IBATLIMLOW, 207 = 1 A */
#define NPM_CHGR_DISCHG_LSB   0x0BU /* BCHGISETDISCHARGELSB: 0 = 200 mA IBATLIMLOW, 1 = 1 A */
#define NPM_CHGR_VTERM        0x0CU /* BCHGVTERM (normal temperature termination voltage) */
#define NPM_CHGR_VTERM_R      0x0DU /* BCHGVTERMR (warm temperature termination voltage) */
#define NPM_CHGR_NTC_TEMPS    0x10U /* 8 bytes: cold, cool, warm, hot as {code >> 2, code & 3} */
#define NPM_CHGR_STATUS       0x34U
#define NPM_CHGR_ERR_REASON   0x36U
#define NPM_CHGR_ERR_SENSOR   0x37U /* BCHGERRSENSOR: which sensor raised the error */
#define NPM_CHGR_VBATLOW_CHG  0x50U /* BCHGVBATLOWCHARGE: bit 0 = charge below VBATLOW (0 except guarded UVP recovery) */

#define NPM_BUCK_BASE         0x04U
#define NPM_BUCK_SW_CTRL      0x0FU /* bit 0: BUCK1 voltage from register, not from VSET1 */
#define NPM_BUCK1_VOUT_STAT   0x10U /* index: 1.0 V + 0.1 V * index */
#define NPM_BUCK_CTRL0        0x15U /* bit 2: BUCK1 active discharge */
#define NPM_BUCK_STATUS       0x34U /* 0x04: BUCK1 on, 0x40: BUCK2 on */

#define NPM_ADC_BASE          0x05U
#define NPM_ADC_NTCR_SEL      0x0AU /* 0 none, 1 = 10 k, 2 = 47 k, 3 = 100 k */

#define NPM_GPIO_BASE           0x06U /* GPIO registers (mfd_npm13xx.c / gpio_npm13xx.c) */
#define NPM_GPIO_MODE0          0x00U /* GPIOMODE0: 5=GPOIRQ, 8=GPOLOGIC1, 9=GPOLOGIC0 */
#define NPM_GPIO_MODE_GPOIRQ    5U
#define NPM_GPIO_MODE_GPOLOGIC1 8U
#define NPM_GPIO_MODE_GPOLOGIC0 9U

#define NPM_LDSW_BASE         0x08U
#define NPM_LDSW2_EN_SET      0x02U /* write 1: LDSW2 (+VSTORE) on */
#define NPM_LDSW2_EN_CLR      0x03U /* write 1: LDSW2 (+VSTORE) off */
#define NPM_LDSW_STATUS       0x04U /* LDSWSTATUS */
#define NPM_LDSW2_ST_SWITCH   0x04U /* bit 2: LDSW2 powered up as a load switch (+VSTORE wants this) */
#define NPM_LDSW2_ST_LDO      0x08U /* bit 3: LDSW2 powered up as an LDO (wrong for +VSTORE) */
#define NPM_LDSW2_GPISEL      0x06U /* LDSW2GPISEL: 0 = no GPIO controls switch 2 */
#define NPM_LDSW_CONFIG       0x07U /* LDSWCONFIG: bit 1 = LDSW2SOFTSTARTDISABLE (0 = on), bit 7 = LDSW2ACTIVEDISCHARGE */
#define NPM_LDSW2_ACT_DISCHG  0x80U /* LDSWCONFIG bit 7: LDSW2 active discharge enabled (PS v1.3 p. 83) */
#define NPM_LDSW2_LDOSEL      0x09U /* 0 = load switch, 1 = LDO */

#define NPM_SHIP_BASE         0x0BU /* SHIP registers (PS v1.3 §7.4.2 p. 122) */
#define NPM_SHIP_ENTER        0x02U /* TASKENTERSHIPMODE: write 1 (VBUS must be absent/discharged) */

/* Band Rev D nPM1300 target values (hardware/band/band-d/ARCHITECTURE.md).
 * nPM1300 BCHGVTERM/BCHGVTERMR encoding (Nordic nPM1300 PS v1.3 pp. 42-43):
 *   0=3.50 V, 1=3.55 V, 2=3.60 V, 3=3.65 V, 4=4.00 V, 5=4.05 V,
 *   6=4.10 V, 7=4.15 V, 8=4.20 V, ..., 13=4.45 V.
 * nPM1300 BCHGISET encoding: I_CHG = (MSB * 4 mA) + ((LSB & 1) * 2 mA).
 * nPM1300 Table 15 (p. 33) discharge limit: IBATLIMLOW 200 mA -> MSB=42, LSB=0.
 * EVT0 Renata-qualified profile: 4.20 V normal, 4.10 V warm (+38 C), stop +42 C, 64 mA CC.
 */
#define NPM1300_VTERM_4V10      6U    /* 4.10 V warm termination on nPM1300 */
#define NPM1300_VTERM_4V20      8U    /* 4.20 V normal termination on nPM1300 */
#define NPM1300_ISET_MSB_64MA   16U   /* 16 * 4 mA = 64 mA */
#define NPM1300_ISET_LSB_64MA   0U    /* + 0 * 2 mA */
#define NPM1300_DISCHG_MSB_200  42U   /* Table 15: IBATLIMLOW = 200 mA */
#define NPM1300_DISCHG_LSB_200  0U

/* Bench evaluation kit nPM1304-EK target values (Zephyr npm13xx_charger.c):
 * nPM1304 BCHGVTERM/BCHGVTERMR encoding (Nordic nPM1304 PS, charger chapter):
 *   0=3.60 V, 1=3.65 V, 2=4.00 V, 3=4.05 V, 4=4.10 V, 5=4.15 V, 6=4.20 V,
 *   7=4.25 V, 8=4.30 V, ..., 15=4.65 V.
 *   WARNING: nPM1300 codes 8/6 would mean 4.30 V / 4.20 V (+100 mV!) on nPM1304.
 * nPM1304 BCHGISETMSB encoding (single-byte, 0.5 mA/step, 8..200 -> 4..100 mA):
 *   64 mA -> 128 (0x80). No BCHGISETLSB write; discharge limit is fixed at 125 mA.
 */
#define NPM1304_VTERM_4V10      4U    /* 4.10 V warm termination on nPM1304 */
#define NPM1304_VTERM_4V20      6U    /* 4.20 V normal termination on nPM1304 */
#define NPM1304_ISET_64MA       128U  /* 128 * 0.5 mA = 64 mA (1-byte ISET) */
#define NPM_NTCR_10K            1U

/* Pack voltage and temperature gate before enabling charging.
 * CHG_TEMP_MIN_MC matches hardware NTCCOLD = +11 C (band_d_common.dtsi).
 * CHG_VBATLOW_ARM_MV = 2100 mV (nPM1300 PS v1.3 Table 16 p. 34 VBATLOW);
 * CHG_VBATLOW_CLR_MV = 2200 mV (+100 mV hysteresis; nPM1300 continues trickle
 * up to VTRICKLE_FAST = 2.9 V with BCHGVBATLOWCHARGE = 0).
 */
#define CHG_VBAT_MIN_MV       2800
#define CHG_VBAT_MAX_MV       4250
#define CHG_VBATLOW_ARM_MV    2100
#define CHG_VBATLOW_CLR_MV    2200
#define CHG_TEMP_MIN_MC       11000
#define CHG_TEMP_MAX_MC       42000
/* NTC threshold codes for 10 k, B = 3380: R(T) = 10k * exp(B * (1/T - 1/298.15)),
 * code = 1024 * R / (R + 10k).
 *   +11 C (cold/cool) -> 651 (safely warm of +10 C cell limit)
 *   +38 C (warm step) -> 392 (Zephyr npm13xx_charger.c integer truncation; 393 rounded; +/-1 check)
 *   +42 C (hot stop)  -> 360 (3 C board-to-pouch margin below Renata 45 C limit)
 */
#define NPM_NTC_CODE_COLD     651U
#define NPM_NTC_CODE_WARM     392U
#define NPM_NTC_CODE_HOT      360U

/* ---- ADXL367 (I2C 0x1D, Bus A) -------------------------------------------
 * Source: Analog Devices ADXL367 datasheet Rev 0 (Table 23 p. 34, Table 37 p. 37,
 * Table 75 p. 54).
 */
#define ADXL367_REG_DEVID_AD          0x00U /* 0xAD */
#define ADXL367_REG_DEVID_MST         0x01U /* 0x1D */
#define ADXL367_REG_PARTID            0x02U /* 0xF7 */
#define ADXL367_REG_REVID             0x03U
#define ADXL367_REG_XDATA             0x08U /* Table 20 p. 33: reading clears DATA_READY (<=120 us, p. 27) */
#define ADXL367_REG_STATUS            0x0BU /* bit 7: ERR_USER_REGS, bit 0: DATA_RDY */
#define ADXL367_STATUS_DATA_RDY       0x01U
#define ADXL367_STATUS_ERR_USER_REGS  0x80U
#define ADXL367_REG_SOFT_RESET        0x1FU /* write 0x52 ('R') -> standby + fuse reload */
#define ADXL367_SOFT_RESET_CODE       0x52U
#define ADXL367_REG_INTMAP1_LOWER     0x2AU /* Table 48 pp. 42-43: b7 INT_LOW_INT1 (0=active-high), b0 DATA_RDY_INT1 */
#define ADXL367_INTMAP1_DATA_RDY      0x01U
#define ADXL367_REG_POWER_CTL         0x2DU /* Table 51 pp. 44-45: bits[1:0] MEASURE (0=standby, 2=measure) */
#define ADXL367_POWER_CTL_MEASURE_MSK 0x03U
#define ADXL367_REG_STATUS2           0x45U /* bit 7: ERR_FUSE_REGS, bit 6: FUSE_REFRESH */
#define ADXL367_STATUS2_ERR_FUSE      0x80U
#define ADXL367_STATUS2_FUSE_REFRESH  0x40U

/* ---- TMP119 (I2C 0x48, Bus A) --------------------------------------------
 * Source: Texas Instruments TMP119 datasheet. 16-bit registers, MSB first.
 */
#define TMP119_REG_DEVICE_ID  0x0FU
#define TMP119_DEVICE_ID      0x2117U
#define TMP119_DEVICE_ID_ALT  0x0117U /* TMP117; also printed in one table of TMP119 datasheet */

/* ---- DA7280 (I2C 0x4A, Bus A) --------------------------------------------
 * Source: Renesas DA7280 datasheet CFR0011-120-00 Rev 3.2 (Tables 20, 27-31, 36, 46-47).
 * CHIP_REV (0x00): bits [7:4] minor = 0xB, bits [3:0] major = 0xA -> 0xBA.
 * FRQ_LRA_PER_H/L (0x0A/0x0B): LRA_PER[14:0] = 1 / (f_LRA * 1333.32 ns); default 174 Hz.
 * ACTUATOR1/2 (0x0C/0x0D): NOMMAX / ABSMAX in 23.4 mV steps.
 * ACTUATOR3 (0x0E): IMAX[4:0] = (I_max_mA - 28.6) / 7.2.
 * TOP_CFG1 (0x13): bit5 ACTUATOR_TYPE (0=LRA), bit4 BEMF_SENSE_EN, bit3 FREQ_TRACK_EN,
 *                  bit2 ACCELERATION_EN, bit1 RAPID_STOP_EN, bit0 AMP_PID_EN -> 0x1E LRA default.
 * TOP_CTL1 (0x22): bit3 STANDBY_EN (0=IDLE 0.36 uA typ, 1=STANDBY 0.8-1.0 mA typ —
 *                  keep 0 per DA7280_datasheet.pdf Table 6 p. 12, §5.6.5 p. 29,
 *                  Table 46 pp. 67-68), bits[2:0] OPERATION_MODE (0=inactive, 1=DRO).
 * TOP_CTL2 (0x23): OVERRIDE_VAL (0x00..0x7F unsigned when ACCELERATION_EN=1).
 */
#define DA7280_REG_CHIP_REV       0x00U
#define DA7280_CHIP_REV           0xBAU
#define DA7280_REG_FRQ_LRA_PER_H  0x0AU
#define DA7280_REG_FRQ_LRA_PER_L  0x0BU
#define DA7280_REG_ACTUATOR1      0x0CU
#define DA7280_REG_ACTUATOR2      0x0DU
#define DA7280_REG_ACTUATOR3      0x0EU
#define DA7280_REG_TOP_CFG1       0x13U
#define DA7280_TOP_CFG1_LRA_STD   0x1EU
#define DA7280_REG_TOP_CTL1       0x22U
#define DA7280_TOP_CTL1_IDLE      0x00U /* STANDBY_EN=0, OPERATION_MODE=0 (0.36 uA IDLE) */
#define DA7280_TOP_CTL1_IDLE_MASK 0x0FU /* bit3 STANDBY_EN | bits[2:0] OPERATION_MODE */
#define DA7280_OP_MODE_MASK       0x07U
#define DA7280_OP_MODE_DRO        0x01U
#define DA7280_REG_TOP_CTL2       0x23U

/* ---- AS7058 / AS7058A (Pod: SPIM22 CPOL=1 CPHA=0; Kits Click: I2C 0x55) --
 * Source: ams OSRAM datasheet DS001077 v2-00, §7.9 (FIFO), §7.10.3.1 (I2C 0x55),
 * §7.10.3.5 Figs. 59-60 p. 66 (SPI: Byte 0 = A[7:0] Address, Byte 1 = RW|RSVD[6:0],
 * Byte 2+ = DI/DO), and §8 (Tables 16..219).
 * Optical mapping:
 *   - MIKROE-6851 Click v102 (MIKROE-6851_Life_Metrics_Click_schematic.pdf):
 *       LED1=Green (GL C), LED2=Red (RL C), LED3=IR (IRL C);
 *       SFH 7074 PD1 (green IR-cut) -> AS7058 PD2 (G3, PPG1_PDSEL1=0x02),
 *       SFH 7074 PD2 (green IR-cut) -> AS7058 PD3 (F4, PPG1_PDSEL1=0x04),
 *       SFH 7074 PD3 (broadband)    -> AS7058 PD5 (G2, PPG1_PDSEL1=0x10),
 *       VCSELS=DVDD (1.8 V), VCSELA=open, mikroBUS +5V -> U9 3.3 V VLED LDO,
 *       INT (D5) pulled up via R14 10k -> use INT_CFG int_inv=1 (active-low).
 *   - Band Rev D pod (band-d.kicad_sch): LED1=Green (D301.2), PD1=D301.1 (U3.E4) &
 *     PD2=D301.7 (U3.G3) -> PPG1_PDSEL1=0x03 sums both IR-cut PDs; PD3=D301.5 (U3.F4);
 *     VCSELS=+VLED (4.5 V via U9 TPS612994), VCSELA=NC, INT active-high (int_inv=0).
 */
#define AS7058_I2C_ADDR         0x55U
#define AS7058_SPI_WRITE_CMD    0x00U
#define AS7058_SPI_READ_CMD     0x80U
#define AS7058_PDSEL_CLICK_G    0x02U /* AS7058 PD2 (SFH 7074 PD1 green IR-cut on MIKROE-6851) */
#define AS7058_PDSEL_CLICK_G2   0x04U /* AS7058 PD3 (SFH 7074 PD2 green IR-cut on MIKROE-6851) */
#define AS7058_PDSEL_CLICK_BB   0x10U /* AS7058 PD5 (SFH 7074 PD3 broadband on MIKROE-6851) */
#define AS7058_PDSEL_POD_G      0x03U /* PD1 | PD2 (both SFH 7074 green IR-cut PDs on pod) */
#define AS7058_REG_CLK_CFG      0x18U /* bit2 pll_on, bit1 hf_osc_on, bit0 lf_osc_on */
#define AS7058_REG_REF_CFG1     0x19U /* bits[4:0]: bg, vcm_ppg, vr_led, bias_iref, bias_ppg_idac */
#define AS7058_REG_PWR_ON       0x2DU /* bit2 MOD1, bit1 CTRL, bit0 CONF */
#define AS7058_REG_PWR_ISO      0x2EU /* inverted relative to PWR_ON (bits[4:0]) */
#define AS7058_REG_PWR_STAT     0x2FU /* mirrors active power domains */
#define AS7058_REG_INT_CFG      0x32U /* Table 47 p. 91: bit5 int_inv (0=active-high, 1=active-low) */
#define AS7058_INT_CFG_INV      0x20U /* int_inv=1 (active-low; matches Click R14 10k pull-up & DT) */
#define AS7058_REG_PPGMOD1_CFG1 0x3AU /* Table 54 p. 95: b7 ppgmod1_en, b5 dsm_ampl, b4:0 cint */
#define AS7058_REG_PPGMOD1_CFG2 0x3BU /* Table 55 p. 96: b6:4 ios_fs, b3:0 iref_scale (4=0.625 rec.) */
#define AS7058_REG_PPGMOD1_CFG3 0x3CU /* Table 56 p. 97: b7:0 iref (7=8 uA, ams/Click SFH7074 preset) */
#define AS7058_REG_VCSEL_PASS   0x40U /* write 0x57 to unlock VCSEL_CFG/VCSEL_MODE */
#define AS7058_VCSEL_UNLOCK     0x57U
#define AS7058_REG_VCSEL_CFG    0x41U /* bit7 vcsel_wd_disable, bit6 vcsel_safety_disable */
#define AS7058_REG_VCSEL_MODE   0x42U /* 0x00 = standard LED mode on LED1..LED8 */
#define AS7058_REG_LED1_ICTRL   0x46U /* 8-bit LED1 drive current (Green) */
#define AS7058_REG_LED2_ICTRL   0x47U /* Table 67 p. 104: 8-bit LED2 drive current (Red) */
#define AS7058_REG_LED3_ICTRL   0x48U /* Table 68 p. 104: 8-bit LED3 drive current (IR) */
#define AS7058_REG_LED_IRNG1    0x4EU /* Table 74 p. 106: LED1..4 ranges (0x00 = all 25 mA) */
#define AS7058_REG_LED_SUB1     0x50U /* Table 76 p. 108: bits[2:0] sub1_drv1_sel (1=LED1, 2=LED2, 3=LED3) */
#define AS7058_REG_PDSEL_CFG    0x59U /* bit0 pdref_sel: 0=PPG VCM */
#define AS7058_REG_PPG1_PDSEL1  0x5AU /* Table 86 p. 116: PD bitmask for MOD1 sub1 */
#define AS7058_REG_PPG_SINC_A   0x6FU /* Table 107 p. 130: b5:3 ovs, b2:0 decimation (2=64) */
#define AS7058_REG_PPG_SINC_B   0x70U /* Table 108 p. 131: b1 sel_order (1=5th), b0 filter_mode (1=CIC) */
#define AS7058_REG_IRQ_ENABLE   0x95U /* Table 145 p. 148: bit1 irq_en_fifothreshold, bit0 irq_en_sequencer */
#define AS7058_IRQ_FIFO_THRESH  0x02U /* irq_en_fifothreshold: asserts INT when FIFO_LEVEL > FIFO_THRESHOLD */
#define AS7058_REG_PPG_LED_INIT 0x98U /* N * 1 us LED settling */
#define AS7058_REG_PPG_FREQL    0x99U /* T(SEQ) = (n+1) * 31.25 us; 499 (0x01F3) = 64 Hz */
#define AS7058_REG_PPG_FREQH    0x9AU
#define AS7058_REG_PPG1_SUB_EN  0x9BU /* bit0 = subsample 1 enable */
#define AS7058_REG_PPG_MODE1    0x9DU /* 0x00 = single sampling, no repetition */
#define AS7058_REG_SAMPLE_NUM   0xB1U /* finite sample count (0 = continuous) */
#define AS7058_REG_FIFO_THRESH  0xCAU /* Table 198 p. 180: fifo_threshold[7:0] (0 = IRQ on >=1 sample) */
#define AS7058_REG_FIFO_CTRL    0xCBU /* Table 199 p. 181: bit7 fifo_clear, bit2 sinc_randext_en, bit0 thresh[8] */
#define AS7058_REG_PRODUCT_ID   0xEBU /* bits 5:1 = otp_part_id */
#define AS7058_REG_SILICON_ID   0xECU
#define AS7058_SILICON_ID       0x92U
#define AS7058_REG_CHIP_CTRL    0xEFU /* bit0 chip_reset */
#define AS7058_REG_SEQ_START    0xF0U /* bit0 start_seq: DS001077 Table 16 p. 77 <D0> (Table 204 p. 182 has a 'Bit 1' typo!) */
#define AS7058_SEQ_START_BIT    0x01U
#define AS7058_REG_STATUS_CGB   0xF1U /* bit1 pll_lock, bit0 clk_pll_ok */
#define AS7058_REG_STATUS_SEQ   0xF2U /* bit1 seq_end, bit0 seq_error */
#define AS7058_REG_STATUS_LED   0xF3U /* led_lowvds flags */
#define AS7058_REG_STATUS       0xFAU /* Table 214 p. 187: bit1 irq_fifothreshold, bit0 irq_sequencer */
#define AS7058_REG_FIFO_LEVEL0  0xFBU /* fifo_level[7:0] */
#define AS7058_REG_FIFO_LEVEL1  0xFCU /* bit2 fifo_overflow, bits[1:0] fifo_level[9:8] */
#define AS7058_REG_FIFOL        0xFDU /* 3-byte word: FIFOL, FIFOM (0xFE), FIFOH (0xFF) */
#define AS7058_CLICK_PPG_N      32U   /* 0.5 s burst at 64 Hz on MIKROE-6851 Click */

/* ---- Winbond W25N02JWZEIF / W25N01JWZEIG (SPIM00, power-gated +VSTORE) ---
 * Source: Winbond W25N02JW 1.8 V 2 Gbit (256 MB) & W25N01JW 1 Gbit (128 MB)
 * Serial SLC NAND datasheets (pin-compatible WSON-8 8x6 mm).
 * Read JEDEC ID (9Fh): send 9Fh + 1 dummy byte, then receive 3 ID bytes:
 *   W25N02JWZEIF (EVT0 primary): EFh (Winbond), BFh (1.8 V SPI NAND), 22h (2 Gbit / 256 MB)
 *   W25N01JWZEIG (128 MB alt):   EFh (Winbond), BCh (1.8 V QspiNAND), 21h (1 Gbit / 128 MB)
 * Power-gated via nPM1300 LDSW2 (+VSTORE) so standby draw is 0 uA between bursts.
 */
#define FLASH_CMD_READ_ID     0x9FU
#define W25N_ID_MFR           0xEFU
#define W25N02JW_ID_TYPE      0xBFU
#define W25N02JW_ID_CAP       0x22U
#define W25N01JW_ID_MFR       0xEFU
#define W25N01JW_ID_TYPE      0xBCU
#define W25N01JW_ID_CAP       0x21U

#endif /* BAND_REGS_H_ */
