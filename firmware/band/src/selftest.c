/*
 * Health Band (Rev D): boot self-test.
 *
 * One line per item on the debug UART (uart30, P0.00/P0.01) and on RTT:
 *   PASS | FAIL | NOTE | SKIP   <item>   <detail>
 * NOTE lines are information, not failures.
 * The last line is "SELFTEST RESULT: PASS" or "... FAIL".
 *
 * Hardware baseline: hardware/band/band-d/ARCHITECTURE.md
 *   - U2 nPM1300 (I2C 0x6B): BUCK1/BUCK2 retired (VSET1/2=GND), LDSW2 = +VSTORE (1.8 V load switch for NAND)
 *   - U11 TI TPS62821DLCR: dedicated +1V8 digital buck (1.830 V PWM nominal, 205k/100k 0.1%)
 *   - U9 TI TPS612994YBHR (VLED_EN = P0.04): +VLED = 4.5 V boost (100 mA input limit), inhibited on VBUS
 *   - U7 TI TPS7A2018P (AVDD_EN = P0.02): +1V8A low-noise LDO for AS7058A
 *   - Quiet I2C Bus A (TWIM21): nPM1300 (0x6B), ADXL367 (0x1D), TMP119 (0x48), DA7280 (0x4A)
 *   - Dedicated AFE SPI (SPIM22): AS7058A (CPOL=1, CPHA=0)
 *   - Dedicated Flash SPI (SPIM00): W25N02JWZEIF (256 MB SLC NAND on +VSTORE)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/i2c.h>
#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
#include <zephyr/drivers/mfd/npm13xx.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/npm13xx_charger.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/pm/device.h>
#endif
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "regs.h"
#include "selftest.h"

#if !IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
#define AFE_NODE     DT_NODELABEL(as7058_click)
#else
#define AFE_NODE     DT_NODELABEL(as7058)
#endif
#endif

#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
#define PMIC_NODE    DT_NODELABEL(npm1300_pmic)
#define LDSW2_NODE   DT_NODELABEL(npm1300_ldsw2)
#define CHARGER_NODE DT_NODELABEL(npm1300_charger)
#define ACCEL_NODE   DT_NODELABEL(accel)
#define TEMP_NODE    DT_NODELABEL(skin_temp)
#define HAPTIC_NODE  DT_NODELABEL(haptic)
#define FLASH_NODE   DT_NODELABEL(flash_probe)

#ifdef BAND_HOST_TEST
#define PMIC_IS_NPM1304 IS_ENABLED(CONFIG_BAND_HOST_NPM1304)
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
_Static_assert(PMIC_IS_NPM1304,
	       "DK kits host target must select nPM1304 (ordered kit is nPM1304-EK)");
#else
_Static_assert(!PMIC_IS_NPM1304,
	       "Band Rev D pod host target must select nPM1300 (pod U2 is nPM1300-QEAA-R7)");
#endif
#else
#define PMIC_IS_NPM1304 DT_NODE_HAS_COMPAT(PMIC_NODE, nordic_npm1304)
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
BUILD_ASSERT(DT_NODE_HAS_COMPAT(PMIC_NODE, nordic_npm1304) &&
	     DT_NODE_HAS_COMPAT(CHARGER_NODE, nordic_npm1304_charger) &&
	     !DT_NODE_HAS_COMPAT(PMIC_NODE, nordic_npm1300) &&
	     !DT_NODE_HAS_COMPAT(CHARGER_NODE, nordic_npm1300_charger),
	     "DK kits build MUST select nordic,npm1304 / nordic,npm1304-charger (ordered kit is nPM1304-EK, not nPM1300)");
#else
BUILD_ASSERT(DT_NODE_HAS_COMPAT(PMIC_NODE, nordic_npm1300) &&
	     DT_NODE_HAS_COMPAT(CHARGER_NODE, nordic_npm1300_charger) &&
	     !DT_NODE_HAS_COMPAT(PMIC_NODE, nordic_npm1304) &&
	     !DT_NODE_HAS_COMPAT(CHARGER_NODE, nordic_npm1304_charger),
	     "Band Rev D pod build MUST select nordic,npm1300 / nordic,npm1300-charger (pod U2 is nPM1300-QEAA-R7)");
#endif
#endif
#define PMIC_NAME (PMIC_IS_NPM1304 ? "nPM1304" : "nPM1300")

/* I2C addresses on quiet Bus A (TWIM21). */
#define ADDR_PMIC   DT_REG_ADDR(PMIC_NODE)   /* 0x6B */
#define ADDR_ACCEL  DT_REG_ADDR(ACCEL_NODE)  /* 0x1D */
#define ADDR_TEMP   DT_REG_ADDR(TEMP_NODE)   /* 0x48 */
#define ADDR_HAPTIC DT_REG_ADDR(HAPTIC_NODE) /* 0x4A */

static const struct device *const pmic = DEVICE_DT_GET(PMIC_NODE);
static const struct device *const ldsw2 = DEVICE_DT_GET(LDSW2_NODE);
static const struct device *const charger = DEVICE_DT_GET(CHARGER_NODE);
static const struct device *const accel = DEVICE_DT_GET(ACCEL_NODE);
static const struct device *const skin_temp = DEVICE_DT_GET(TEMP_NODE);

static const struct device *const bus_a = DEVICE_DT_GET(DT_BUS(PMIC_NODE));

static const struct i2c_dt_spec accel_i2c = I2C_DT_SPEC_GET(ACCEL_NODE);
static const struct i2c_dt_spec temp_i2c = I2C_DT_SPEC_GET(TEMP_NODE);
static const struct i2c_dt_spec haptic_i2c = I2C_DT_SPEC_GET(HAPTIC_NODE);
static const struct spi_dt_spec flash_spi =
	SPI_DT_SPEC_GET(FLASH_NODE, SPI_OP_MODE_MASTER | SPI_WORD_SET(8) | SPI_TRANSFER_MSB);
static const struct gpio_dt_spec flash_cs = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), flash_cs_gpios);
static const struct gpio_dt_spec pmic_int = GPIO_DT_SPEC_GET(PMIC_NODE, host_int_gpios);
static const struct gpio_dt_spec acc_int1 = GPIO_DT_SPEC_GET(ACCEL_NODE, int1_gpios);
#endif /* !CONFIG_BAND_KITS_CLICK_ONLY */

#if !IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
/* MIKROE-6851 Life Metrics Click: AS7058A I2C-only at 0x55 on TWIM22 (P1.11/P1.10). */
static const struct i2c_dt_spec afe_click_i2c = I2C_DT_SPEC_GET(AFE_NODE);
#else
/* Rev D pod: AS7058A SPI CPOL=1, CPHA=0 (DS001077 §7.10.3.5), 8-bit MSB-first. */
static const struct spi_dt_spec afe_spi = SPI_DT_SPEC_GET(
	AFE_NODE, SPI_OP_MODE_MASTER | SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_MODE_CPOL);
#endif
static const struct gpio_dt_spec afe_int = GPIO_DT_SPEC_GET(AFE_NODE, int_gpios);
#endif /* !CONFIG_BAND_KITS_BUS_A_ONLY */

static const struct gpio_dt_spec avdd_en = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), avdd_en_gpios);
static const struct gpio_dt_spec vled_en = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), vled_en_gpios);

/* AS7058A DS001077 §7.11 Fig. 61 & Table 4 power sequencing:
 *   - Power-up: AVDD_EN (P0.02) high -> AFE_VCSELS_DELAY_MS (1 ms = tST_VCSELS typ) -> VLED_EN (P0.04) high.
 *   - Power-down: AVDD_EN low FIRST -> AFE_AVDD_DISCHG_MS (5 ms; U7 TPS7A2018P 150 Ohm active
 *     discharge collapses +1V8A to 0 V in <1 ms while +VLED holds ~4.50 V across R209 510k) -> VLED_EN low.
 */
#define AFE_VCSELS_DELAY_MS 1
#define AFE_AVDD_DISCHG_MS  5

/* ------------------------------------------------------------------ report */

enum result { R_PASS, R_FAIL, R_NOTE, R_SKIP };

static int counts[4];

static void report(enum result r, const char *item, const char *fmt, ...)
{
	static const char *const tag[] = {"PASS", "FAIL", "NOTE", "SKIP"};
	char detail[220];
	va_list ap;

	va_start(ap, fmt);
	vsnprintk(detail, sizeof(detail), fmt, ap);
	va_end(ap);

	counts[r]++;
	printk("%s  %-20s %s\n", tag[r], item, detail);
}

#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
/* Print a milli-unit value as "12.345" without floating-point printf. */
static const char *milli_str(char *buf, size_t len, int64_t milli)
{
	int64_t a = llabs(milli);

	snprintk(buf, len, "%s%d.%03d", (milli < 0) ? "-" : "", (int)(a / 1000), (int)(a % 1000));
	return buf;
}
#endif

/* ---------------------------------------------------------------- helpers */

static bool pmic_ok;      /* nPM1300 answered and its MFD driver initialised */
static bool ldsw2_ok;     /* +VSTORE (LDSW2) verified as load switch, soft-start on, off */
static bool vbus_known;   /* VBUS status successfully read from nPM1300 */
static bool vbus_present; /* VBUS present: hard-inhibits VLED_EN (TPS61299) and LRA buzz */

/* Set when VLED_EN could not be confirmed low. Outlives a pass: while set,
 * AVDD_EN is left untouched and nothing is sequenced, because dropping +1V8A
 * beneath a live +VLED (4.5 V on VCSELS) violates AS7058 sequencing rules.
 */
static bool afe_suspended;
static bool afe_avdd_on;
static bool afe_vled_on;

#ifndef CONFIG_BAND_GATE6_VBUS_HOLD_MS
#define CONFIG_BAND_GATE6_VBUS_HOLD_MS 0
#endif

#ifndef CONFIG_BAND_CLICK_PPG_CYCLES
#define CONFIG_BAND_CLICK_PPG_CYCLES 3
#endif

#ifndef CONFIG_BAND_POD_PPG_CYCLES
#define CONFIG_BAND_POD_PPG_CYCLES 1
#endif

#ifndef CONFIG_BAND_LRA_FREQ_HZ
#define CONFIG_BAND_LRA_FREQ_HZ 250
#endif

#ifndef CONFIG_BAND_LRA_NOMMAX_MV
#define CONFIG_BAND_LRA_NOMMAX_MV 1500
#endif

#ifndef CONFIG_BAND_LRA_ABSMAX_MV
#define CONFIG_BAND_LRA_ABSMAX_MV 1800
#endif

#ifndef CONFIG_BAND_LRA_IMAX_MA
#define CONFIG_BAND_LRA_IMAX_MA 100
#endif

#ifndef CONFIG_BAND_LRA_PULSE_MS
#define CONFIG_BAND_LRA_PULSE_MS 50
#endif

#define AS7058_CLICK_MIN_OPTICAL_DELTA 100U

#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
static uint8_t vstore_status;       /* LDSWSTATUS as last read by vstore_rail_set() */
static uint8_t vstore_start_status; /* LDSWSTATUS captured at last failed start-up */

static int pmic_wr(uint8_t base, uint8_t offset, uint8_t val)
{
	if (!device_is_ready(bus_a)) {
		return -ENODEV;
	}
	return mfd_npm13xx_reg_write(pmic, base, offset, val);
}

static int pmic_rd(uint8_t base, uint8_t offset, uint8_t *val)
{
	if (!device_is_ready(bus_a)) {
		return -ENODEV;
	}
	return mfd_npm13xx_reg_read(pmic, base, offset, val);
}

/* Address probe: a one-byte read. The nRF TWIM cannot do a zero-length write. */
static bool i2c_probe(const struct device *bus, uint16_t addr)
{
	uint8_t dummy;

	return i2c_read(bus, &dummy, 1, addr) == 0;
}

static bool in_list(uint16_t addr, const uint16_t *list, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (list[i] == addr) {
			return true;
		}
	}
	return false;
}

static void scan_bus(const char *item, const struct device *bus, const uint16_t *req,
		     size_t n_req, const uint16_t *allowed, size_t n_allowed)
{
	char found[96];
	char want[48];
	size_t pos = 0;
	size_t wpos = 0;
	uint32_t seen = 0;
	int extra = 0;

	if (!device_is_ready(bus)) {
		report(R_FAIL, item, "I2C controller %s not ready", bus->name);
		return;
	}

	found[0] = '\0';
	want[0] = '\0';
	for (size_t i = 0; i < n_req; i++) {
		wpos += snprintk(&want[wpos], sizeof(want) - wpos, " 0x%02X", req[i]);
	}

	for (uint16_t addr = 0x08; addr <= 0x77; addr++) {
		if (!i2c_probe(bus, addr)) {
			continue;
		}
		for (size_t i = 0; i < n_req; i++) {
			if (req[i] == addr) {
				seen |= BIT(i);
			}
		}
		if (!in_list(addr, req, n_req) && !in_list(addr, allowed, n_allowed)) {
			extra++;
		}
		if (pos < sizeof(found) - 6) {
			pos += snprintk(&found[pos], sizeof(found) - pos, " 0x%02X", addr);
		}
	}

	if (seen == BIT_MASK(n_req) && extra == 0) {
		report(R_PASS, item, "found%s", found);
	} else {
		report(R_FAIL, item, "expected%s, found%s%s", want, (pos > 0) ? found : " nothing",
		       (extra > 0) ? " (unexpected address)" : "");
	}
}

/* Bus A: quiet I2C bus (TWIM21). */
#ifdef CONFIG_BAND_TARGET_KITS
static const uint16_t bus_a_req[] = {ADDR_ACCEL, ADDR_PMIC};
static const uint16_t bus_a_allowed[] = {ADDR_TEMP, ADDR_HAPTIC};
#define BUS_A_N_ALLOWED ARRAY_SIZE(bus_a_allowed)
#else
static const uint16_t bus_a_req[] = {ADDR_ACCEL, ADDR_TEMP, ADDR_HAPTIC, ADDR_PMIC};
static const uint16_t *const bus_a_allowed = NULL;
#define BUS_A_N_ALLOWED 0
#endif
#endif /* !CONFIG_BAND_KITS_CLICK_ONLY */

/* --------------------------------------------------------------- 0. reset */

static void test_reset_cause(void)
{
	uint32_t cause = 0;

	if (hwinfo_get_reset_cause(&cause) != 0) {
		report(R_NOTE, "reset.cause", "not available");
		return;
	}
	(void)hwinfo_clear_reset_cause();

	report(R_NOTE, "reset.cause", "0x%08x%s%s%s%s%s%s%s%s", cause,
	       (cause == 0) ? " power-on or brown-out (no flag)" : "",
	       (cause & RESET_PIN) ? " pin" : "",
	       (cause & RESET_SOFTWARE) ? " software" : "",
	       (cause & RESET_WATCHDOG) ? " watchdog" : "",
	       (cause & RESET_CPU_LOCKUP) ? " CPU-LOCKUP" : "",
	       (cause & RESET_DEBUG) ? " debugger" : "",
	       (cause & RESET_LOW_POWER_WAKE) ? " wake from System OFF" : "",
	       (cause & RESET_CLOCK) ? " clock" : "");
}

#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
/* ----------------------------------------------- +VSTORE (nPM1300 LDSW2) */

/* Switch +VSTORE (nPM1300 LDSW2, feeding W25N02JW NAND) on or off and confirm
 * from LDSWSTATUS. Off requires both SWITCH and LDO status bits clear; on
 * requires SWITCH (bit 2) set and LDO (bit 3) clear.
 */
static int vstore_rail_set(bool on)
{
	uint8_t st = 0;
	int ret;

	ret = pmic_wr(NPM_LDSW_BASE, on ? NPM_LDSW2_EN_SET : NPM_LDSW2_EN_CLR, 1U);
	if (ret != 0) {
		return ret;
	}
	for (int i = 0; i < 10; i++) {
		k_msleep(5);
		ret = pmic_rd(NPM_LDSW_BASE, NPM_LDSW_STATUS, &st);
		vstore_status = (ret == 0) ? st : 0xFF;
		if (ret != 0) {
			return ret;
		}
		if ((st & (NPM_LDSW2_ST_SWITCH | NPM_LDSW2_ST_LDO)) ==
		    (on ? NPM_LDSW2_ST_SWITCH : 0U)) {
			return 0;
		}
		if (on && (st & NPM_LDSW2_ST_LDO) != 0U) {
			break; /* came up as an LDO instead of a load switch */
		}
	}
	st &= (NPM_LDSW2_ST_SWITCH | NPM_LDSW2_ST_LDO);
	return (st == (on ? NPM_LDSW2_ST_SWITCH : 0U)) ? 0 : -EIO;
}

/* Tri-state all SPIM00 pins (P2.01/02/04 via PM suspend -> band_spi00_sleep,
 * and P2.05 MEM_CS_N via GPIO_DISCONNECTED) whenever +VSTORE is off or ramping
 * so no MCU pin can back-power U6 W25N02JW through its ESD clamp diodes.
 */
static void flash_bus_isolate(void)
{
	if (device_is_ready(flash_spi.bus)) {
		(void)pm_device_action_run(flash_spi.bus, PM_DEVICE_ACTION_SUSPEND);
	}
	if (gpio_is_ready_dt(&flash_cs)) {
		(void)gpio_pin_configure_dt(&flash_cs, GPIO_DISCONNECTED);
	}
}

/* Bring SPIM00 out of deferred-init / sleep and arm P2.05 (CSN idle high) ONLY
 * after +VSTORE is confirmed on and settled (tVSL >= 5 ms).
 */
static int flash_bus_activate(void)
{
	int ret;

	if (!device_is_ready(flash_spi.bus)) {
		ret = device_init(flash_spi.bus);
		if ((ret != 0 && ret != -EALREADY) || !device_is_ready(flash_spi.bus)) {
			return (ret != 0) ? ret : -ENODEV;
		}
	}
	ret = pm_device_action_run(flash_spi.bus, PM_DEVICE_ACTION_RESUME);
	if (ret != 0 && ret != -EALREADY && ret != -ENOSYS) {
		return ret;
	}
	if (!gpio_is_ready_dt(&flash_cs)) {
		return -ENODEV;
	}
	return gpio_pin_configure_dt(&flash_cs, GPIO_OUTPUT_INACTIVE);
}

/* Ensure +VSTORE is off at the start of every pass (a warm reset mid-flash
 * access would otherwise leave W25N02JW powered). Isolate SPIM00 pins first so
 * P2.05 never back-powers U6 as +VSTORE discharges.
 */
static void vstore_reconcile(void)
{
	flash_bus_isolate();

	int ret = vstore_rail_set(false);

	if (ret != 0) {
		report(R_FAIL, "vstore.reconcile",
		       "+VSTORE (LDSW2) not confirmed off at entry (%d, status 0x%02X)", ret,
		       vstore_status);
	}
}

/* ----------------------------------------------------------- 1. nPM1300 */

static void test_pmic(void)
{
	uint8_t v[8];
	int ret;

	if (!device_is_ready(pmic)) {
		report(R_FAIL, "pmic.present",
		       "%s driver init failed (no answer at 0x%02X on bus A?)", PMIC_NAME,
		       ADDR_PMIC);
		report(R_SKIP, "pmic.*", "remaining %s checks skipped", PMIC_NAME);
		return;
	}
	report(R_PASS, "pmic.present", "%s answers at 0x%02X", PMIC_NAME, ADDR_PMIC);

	/* Silicon revision (informational on Rev D: LDSW2 is used as a load switch). */
	ret = mfd_npm13xx_reg_read_burst(pmic, NPM_MAIN_BASE, NPM_MAIN_VERSION, v, 2);
	if (ret != 0) {
		report(R_FAIL, "pmic.revision", "read failed (%d)", ret);
	} else {
		report(R_NOTE, "pmic.revision", "%s revision %u.%u", PMIC_NAME, v[0], v[1] & 0x0F);
	}

	/* Read VBUS presence directly from VBUSINSTATUS. If unreadable, vbus_known
	 * stays false and VLED_EN stays fail-safe inhibited.
	 */
	ret = pmic_rd(NPM_VBUS_BASE, NPM_VBUS_STATUS, &v[0]);
	if (ret != 0) {
		report(R_FAIL, "pmic.vbus", "VBUS status read failed (%d): VLED_EN will stay inhibited",
		       ret);
	} else {
		vbus_known = true;
		vbus_present = (v[0] & 0x01) != 0U;
		report(R_NOTE, "pmic.vbus", "VBUS %s (0x%02X)", vbus_present ? "present" : "absent",
		       v[0]);
	}

	/* BUCK1 and BUCK2 are both retired on Rev D pod (VSET1/2 = GND, VOUT1/2 = +VSYS);
	 * +1V8 is hardware-regulated at 1.830 V nominal by dedicated U11 TPS62821DLCR.
	 * On the DK + evaluation kit target, the EK's BUCK1/BUCK2 jumpers may be on.
	 */
	ret = pmic_rd(NPM_BUCK_BASE, NPM_BUCK_STATUS, &v[0]);
	if (ret != 0) {
		report(R_FAIL, "pmic.buck1", "read failed (%d)", ret);
	} else if ((v[0] & 0x04) && IS_ENABLED(CONFIG_BAND_TARGET_KITS)) {
		report(R_NOTE, "pmic.buck1", "on (EK VSET1 jumper; pod retires BUCK1 to U11 TPS62821)");
	} else {
		report((v[0] & 0x04) ? R_FAIL : R_PASS, "pmic.buck1", "%s",
		       (v[0] & 0x04) ? "ON, must be off (VSET1 grounded; U11 supplies +1V8)"
				     : "off, as strapped (U11 TPS62821 supplies +1V8)");
	}
	if (ret == 0 && (v[0] & 0x40) && IS_ENABLED(CONFIG_BAND_TARGET_KITS)) {
		report(R_NOTE, "pmic.buck2", "on (EK VSET2 jumper; pod grounds VSET2)");
	} else if (ret == 0) {
		report((v[0] & 0x40) ? R_FAIL : R_PASS, "pmic.buck2", "%s",
		       (v[0] & 0x40) ? "ON, must be off (VSET2 is grounded)" : "off, as strapped");
	}

	/* LDSW2 = +VSTORE (LSIN2 = +1V8, power-gated 1.8 V load switch for W25N02JW).
	 * Must be in load-switch mode (LDSW2LDOSEL = 0), soft-start enabled
	 * (LDSWCONFIG bit 1 = 0), active discharge enabled on pod (LDSWCONFIG bit 7 = 1,
	 * nPM1300 PS v1.3 p. 83 / band_d_common.dtsi active-discharge), no GPIO control
	 * (GPISEL = 0), and OFF at entry.
	 * Note: base 0x02 offset 0x08 (LDO soft-start) is nPM1304-only and omitted on nPM1300.
	 */
	ret = pmic_rd(NPM_LDSW_BASE, NPM_LDSW2_LDOSEL, &v[0]);
	ret = ret ? ret : pmic_rd(NPM_LDSW_BASE, NPM_LDSW_STATUS, &v[2]);
	ret = ret ? ret : pmic_rd(NPM_LDSW_BASE, NPM_LDSW_CONFIG, &v[3]);
	ret = ret ? ret : pmic_rd(NPM_LDSW_BASE, NPM_LDSW2_GPISEL, &v[4]);
	if (ret != 0 || !device_is_ready(ldsw2)) {
		report(R_FAIL, "pmic.ldsw2", "not readable or driver not ready (%d)", ret);
	} else {
		bool is_switch = (v[0] == 0U) && ((v[3] & BIT(1)) == 0U) && (v[4] == 0U);
		bool act_dischg = ((v[3] & NPM_LDSW2_ACT_DISCHG) != 0U);
		bool is_off = ((v[2] & (NPM_LDSW2_ST_SWITCH | NPM_LDSW2_ST_LDO)) == 0U);

		ldsw2_ok = is_switch && is_off &&
			   (IS_ENABLED(CONFIG_BAND_TARGET_KITS) || act_dischg);
		if (ldsw2_ok) {
			report(R_PASS, "pmic.ldsw2",
			       "+VSTORE: load-switch mode, soft-start on, active-discharge %s, off",
			       act_dischg ? "on" : "off (kits)");
		} else {
			report(IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? R_NOTE : R_FAIL, "pmic.ldsw2",
			       "ldosel %u status 0x%02X config 0x%02X gpisel %u (want 0, 0, bit1=0 & bit7=1, 0)",
			       v[0], v[2], v[3], v[4]);
		}
	}

	/* Active PMIC_INT (P1.04) continuity check (nPM1300/1304 GPIOMODE0 0x06:0x00):
	 * mfd_npm13xx configures GPIO0 as GPOIRQ (5, active-high = idle low). Pause the
	 * host IRQ, drive GPOLOGIC0 (9) -> GPOLOGIC1 (8) -> restore orig_mode (GPOIRQ),
	 * and confirm P1.04 toggles 0->1->0 (proves Wire 5 / PCB trace and VCOM1 OFF).
	 */
	if (gpio_is_ready_dt(&pmic_int)) {
		uint8_t orig_gpio0 = NPM_GPIO_MODE_GPOIRQ;
		int idle_before = -1;
		int active_seen = -1;
		int idle_after = -1;
		int gret = pmic_rd(NPM_GPIO_BASE, NPM_GPIO_MODE0, &orig_gpio0);

		(void)gpio_pin_interrupt_configure_dt(&pmic_int, GPIO_INT_DISABLE);
		if (gret == 0) {
			gret = pmic_wr(NPM_GPIO_BASE, NPM_GPIO_MODE0, NPM_GPIO_MODE_GPOLOGIC0);
		}
		if (gret == 0) {
			k_msleep(1);
			idle_before = gpio_pin_get_dt(&pmic_int);
			gret = pmic_wr(NPM_GPIO_BASE, NPM_GPIO_MODE0, NPM_GPIO_MODE_GPOLOGIC1);
		}
		if (gret == 0) {
			k_msleep(1);
			active_seen = gpio_pin_get_dt(&pmic_int);
		}
		{
			int rret = pmic_wr(NPM_GPIO_BASE, NPM_GPIO_MODE0, orig_gpio0);

			if (rret == 0) {
				k_msleep(1);
				idle_after = gpio_pin_get_dt(&pmic_int);
			}
			if (gret == 0 && rret != 0) {
				gret = rret;
			}
		}
		(void)gpio_pin_interrupt_configure_dt(&pmic_int, GPIO_INT_EDGE_TO_ACTIVE);

		if (gret != 0) {
			report(R_FAIL, "pmic.int", "GPIOMODE0 (0x06:0x00) I2C error (%d)", gret);
		} else if (idle_before == 0 && active_seen == 1 && idle_after == 0) {
			report(R_PASS, "pmic.int", "PMIC_INT (P1.04) active toggle 0->1->0 (GPIO0)");
		} else {
			report(R_FAIL, "pmic.int",
			       "PMIC_INT (P1.04) toggle failed (idle=%d active=%d clear=%d; check Wire 5 / VCOM1 OFF)",
			       idle_before, active_seen, idle_after);
		}
	}

	pmic_ok = true;
}

/* Charger off, written directly to nPM1300 and read back. */
static int charger_force_off(void)
{
	uint8_t en = 0xFF;
	int ret;

	ret = pmic_wr(NPM_CHGR_BASE, NPM_CHGR_EN_CLR, 1U);
	if (ret != 0) {
		return ret;
	}
	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_EN_SET, &en);
	if (ret != 0) {
		return ret;
	}
	return ((en & 0x01) == 0U) ? 0 : -EIO;
}

static void charger_off_report(const char *why)
{
	int ret = charger_force_off();

	if (ret == 0) {
		report(R_NOTE, "chg.forced_off", "%s: switched off, confirmed by %s", why,
		       PMIC_NAME);
	} else {
		report(R_FAIL, "chg.forced_off",
		       "%s: charger could NOT be confirmed off (%d), state unknown: remove VBUS", why,
		       ret);
	}
}

/* Write BCHGVBATLOWCHARGE (0x03:0x50) and confirm read-back. */
static int charger_vbatlow_set(bool enable)
{
	uint8_t v = 0xFF;
	uint8_t want = enable ? 1U : 0U;
	int ret;

	ret = pmic_wr(NPM_CHGR_BASE, NPM_CHGR_VBATLOW_CHG, want);
	if (ret != 0) {
		return ret;
	}
	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_VBATLOW_CHG, &v);
	if (ret != 0) {
		return ret;
	}
	return ((v & 0x01U) == want) ? 0 : -EIO;
}

/* Verify no latched charger error and (unless guarded UVP recovery is explicitly
 * permitted on this pass) BCHGVBATLOWCHARGE is disabled.
 */
static int charger_state_blocks(bool allow_vbatlow_set)
{
	uint8_t v = 0xFF;
	int ret;

	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_ERR_REASON, &v);
	if (ret != 0) {
		return ret;
	}
	if (v != 0U) {
		return -EFAULT;
	}
	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_ERR_SENSOR, &v);
	if (ret != 0) {
		return ret;
	}
	if (v != 0U) {
		return -EFAULT;
	}
	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_VBATLOW_CHG, &v);
	if (ret != 0) {
		return ret;
	}
	if ((v & 0x01U) != 0U && !allow_vbatlow_set) {
		return -EPERM;
	}
	return 0;
}

/* Direct BCHGENABLESET write (never writes TASKRELEASEERR). */
static int charger_enable_confirmed(bool allow_vbatlow_set)
{
	uint8_t v = 0xFF;
	int ret = charger_state_blocks(allow_vbatlow_set);

	if (ret != 0) {
		return ret;
	}
	ret = pmic_wr(NPM_CHGR_BASE, NPM_CHGR_EN_SET, 1U);
	if (ret != 0) {
		return ret;
	}
	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_EN_SET, &v);
	if (ret != 0) {
		return ret;
	}
	return ((v & 0x01) != 0U) ? 0 : -EIO;
}

static bool charger_ntc_monitor_active(void)
{
	uint8_t v = 0xFF;
	int ret;

	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_DIS_SET, &v);
	if (ret != 0) {
		report(R_FAIL, "chg.ntc_monitor", "read failed (%d): temperature monitor state unknown",
		       ret);
		return false;
	}
	if ((v & NPM_CHGR_DIS_NTC) == 0U) {
		report(R_PASS, "chg.ntc_monitor", "battery temperature monitor active");
		return true;
	}
	ret = pmic_wr(NPM_CHGR_BASE, NPM_CHGR_DIS_CLR, NPM_CHGR_DIS_NTC);
	ret = ret ? ret : pmic_rd(NPM_CHGR_BASE, NPM_CHGR_DIS_SET, &v);
	if (ret != 0 || (v & NPM_CHGR_DIS_NTC) != 0U) {
		report(R_FAIL, "chg.ntc_monitor",
		       "battery temperature monitor was BYPASSED and could not be restored (%d)",
		       ret);
		return false;
	}
	report(R_NOTE, "chg.ntc_monitor",
	       "battery temperature monitor was bypassed: restored, confirmed active");
	return true;
}

/* Rule 1: nPM1300 charger settings verified, charger off unless Kconfig enables it. */
static void test_charger(void)
{
	uint8_t v[8];
	struct sensor_value sv;
	char buf[16];
	bool cfg_ok = false;
	bool en_known = false;
	bool en_set = false;
	bool vbat_known = false;
	bool vbat_ok = false;
	int64_t vbat_mv = 0;
	bool temp_ok = false;
	bool err_ok = false;
	bool mon_ok = false;
	int ret;

	if (!pmic_ok) {
		if (charger_force_off() == 0) {
			report(R_NOTE, "chg.forced_off",
			       "%s driver not available: charger switched off by direct write, confirmed",
			       PMIC_NAME);
		} else {
			report(R_FAIL, "chg.forced_off",
			       "%s not answering: charger state UNKNOWN and nothing could be switched off. Remove VBUS",
			       PMIC_NAME);
		}
		report(R_SKIP, "chg.*", "remaining charger checks skipped: %s driver not available",
		       PMIC_NAME);
		return;
	}

	/* Ensure charger is OFF before deferred charger driver writes BCHGISETMSB/LSB. */
	if (!device_is_ready(charger)) {
		uint8_t en = 0xFF;
		bool was_on = (pmic_rd(NPM_CHGR_BASE, NPM_CHGR_EN_SET, &en) != 0) ||
			      ((en & 0x01) != 0U);

		if (was_on) {
			if (charger_force_off() != 0) {
				report(R_FAIL, "chg.config",
				       "charger on or unknown at boot and NOT confirmed off: driver not started, remove VBUS");
				return;
			}
			report(IS_ENABLED(CONFIG_BAND_SELFTEST_ENABLE_CHARGING) ? R_NOTE : R_FAIL,
			       "chg.at_boot",
			       "charger was on (or unreadable) at boot: switched off, confirmed, before settings written");
		}
		ret = device_init(charger);
		if ((ret != 0 && ret != -EALREADY) || !device_is_ready(charger)) {
			report(R_FAIL, "chg.config", "charger driver init failed (%d)%s", ret,
			       (ret == -EALREADY)
				       ? ": failed earlier in this boot; reset board to retry"
				       : "");
			charger_off_report("charger driver did not start");
			return;
		}
	}

	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_VTERM, &v[0]);
	ret = ret ? ret : pmic_rd(NPM_CHGR_BASE, NPM_CHGR_VTERM_R, &v[1]);
	ret = ret ? ret : pmic_rd(NPM_CHGR_BASE, NPM_CHGR_ISET_MSB, &v[2]);
	ret = ret ? ret : pmic_rd(NPM_ADC_BASE, NPM_ADC_NTCR_SEL, &v[4]);
	if (!PMIC_IS_NPM1304) {
		ret = ret ? ret : pmic_rd(NPM_CHGR_BASE, NPM_CHGR_ISET_LSB, &v[3]);
		ret = ret ? ret : pmic_rd(NPM_CHGR_BASE, NPM_CHGR_DISCHG_MSB, &v[5]);
		ret = ret ? ret : pmic_rd(NPM_CHGR_BASE, NPM_CHGR_DISCHG_LSB, &v[6]);
	}
	if (ret != 0) {
		report(R_FAIL, "chg.config", "read failed (%d)", ret);
	} else if (PMIC_IS_NPM1304) {
		/* nPM1304-EK (nordic,npm1304-charger): VTERM code 6 = 4.20 V, warm code 4 = 4.10 V,
		 * single-byte ISET 128 = 64 mA (0.5 mA/step), fixed 125 mA discharge limit.
		 */
		if (v[0] == NPM1304_VTERM_4V20 && v[1] == NPM1304_VTERM_4V10 &&
		    v[2] == NPM1304_ISET_64MA && v[4] == NPM_NTCR_10K) {
			report(R_PASS, "chg.config",
			       "nPM1304: 4.20 V norm (code %u) / 4.10 V warm (code %u), 64 mA (ISET=%u), 125 mA fixed dischg, 10 k NTC",
			       v[0], v[1], v[2]);
			cfg_ok = true;
		} else {
			report(R_FAIL, "chg.config",
			       "nPM1304 vterm %u warm %u iset %u ntc %u (want %u %u %u %u)",
			       v[0], v[1], v[2], v[4], NPM1304_VTERM_4V20, NPM1304_VTERM_4V10,
			       NPM1304_ISET_64MA, NPM_NTCR_10K);
		}
	} else if (v[0] == NPM1300_VTERM_4V20 && v[1] == NPM1300_VTERM_4V10 &&
		   v[2] == NPM1300_ISET_MSB_64MA && (v[3] & 0x01U) == NPM1300_ISET_LSB_64MA &&
		   v[4] == NPM_NTCR_10K && v[5] == NPM1300_DISCHG_MSB_200 &&
		   (v[6] & 0x01U) == NPM1300_DISCHG_LSB_200) {
		report(R_PASS, "chg.config",
		       "nPM1300: 4.20 V norm / 4.10 V warm, 64 mA (MSB=%u LSB=%u), 200 mA dischg, 10 k NTC",
		       v[2], v[3] & 0x01U);
		cfg_ok = true;
	} else {
		report(R_FAIL, "chg.config",
		       "nPM1300 vterm %u warm %u iset %u/%u dischg %u/%u ntc %u (want %u %u %u/%u %u/%u %u)",
		       v[0], v[1], v[2], v[3] & 0x01U, v[5], v[6] & 0x01U, v[4], NPM1300_VTERM_4V20,
		       NPM1300_VTERM_4V10, NPM1300_ISET_MSB_64MA, NPM1300_ISET_LSB_64MA,
		       NPM1300_DISCHG_MSB_200, NPM1300_DISCHG_LSB_200, NPM_NTCR_10K);
	}

	/* Temperature window: cold = cool = +11 C, warm = +38 C (4.10 V), hot = +42 C (stop). */
	ret = mfd_npm13xx_reg_read_burst(pmic, NPM_CHGR_BASE, NPM_CHGR_NTC_TEMPS, v, 8);
	if (ret != 0) {
		report(R_FAIL, "chg.ntc_window", "read failed (%d)", ret);
		cfg_ok = false;
	} else {
		static const uint16_t want[4] = {
			NPM_NTC_CODE_COLD, NPM_NTC_CODE_COLD, NPM_NTC_CODE_WARM, NPM_NTC_CODE_HOT
		};
		uint16_t code[4];
		bool ok = true;

		for (int i = 0; i < 4; i++) {
			code[i] = ((uint16_t)v[2 * i] << 2) | (v[2 * i + 1] & 0x03);
			if (abs((int)code[i] - (int)want[i]) > 1) {
				ok = false;
			}
		}
		if (ok) {
			report(R_PASS, "chg.ntc_window",
			       "charge +11..+38 C @ 4.20 V, +38..+42 C @ 4.10 V, stop > +42 C");
		} else {
			report(R_FAIL, "chg.ntc_window",
			       "codes %u %u %u %u (want %u %u %u %u)", code[0], code[1], code[2],
			       code[3], want[0], want[1], want[2], want[3]);
			cfg_ok = false;
		}
	}

	mon_ok = charger_ntc_monitor_active();

	ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_EN_SET, &v[0]);
	en_known = (ret == 0);
	en_set = en_known && ((v[0] & 0x01) != 0U);
	if (ret != 0) {
		report(R_FAIL, "chg.disabled", "read failed (%d): charger state unknown", ret);
	} else if ((v[0] & 0x01) && IS_ENABLED(CONFIG_BAND_SELFTEST_ENABLE_CHARGING)) {
		report(R_NOTE, "chg.disabled",
		       "charger already enabled (earlier pass or warm reset of charging build)");
	} else {
		report((v[0] & 0x01) ? R_FAIL : R_PASS, "chg.disabled", "%s",
		       (v[0] & 0x01) ? "charger is ENABLED at boot" : "charger not enabled");
	}

	if (sensor_sample_fetch(charger) == 0) {
		if (sensor_channel_get(charger, SENSOR_CHAN_GAUGE_VOLTAGE, &sv) == 0) {
			vbat_mv = sensor_value_to_milli(&sv);
			vbat_known = true;
			vbat_ok = (vbat_mv >= CHG_VBAT_MIN_MV && vbat_mv <= CHG_VBAT_MAX_MV);
			report(R_NOTE, "chg.vbat", "%s V%s", milli_str(buf, sizeof(buf), vbat_mv),
			       vbat_ok ? "" : " (outside 2.8 to 4.25 V: no pack, UVP pack, or wrong pack)");
		} else {
			report(R_FAIL, "chg.vbat", "read failed");
		}
		if (sensor_channel_get(charger, SENSOR_CHAN_GAUGE_TEMP, &sv) == 0) {
			int64_t mc = sensor_value_to_milli(&sv);

			temp_ok = (mc >= CHG_TEMP_MIN_MC && mc <= CHG_TEMP_MAX_MC);
			report(R_NOTE, "chg.ntc_temp", "%s C%s", milli_str(buf, sizeof(buf), mc),
			       temp_ok ? "" : " (outside +11 to +42 C, or NTC open/shorted)");
		} else {
			report(R_FAIL, "chg.ntc_temp", "read failed");
		}
		if (sensor_channel_get(charger, SENSOR_CHAN_DIE_TEMP, &sv) == 0) {
			report(R_NOTE, "chg.die_temp", "%s C",
			       milli_str(buf, sizeof(buf), sensor_value_to_milli(&sv)));
		}
		if (sensor_channel_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_VBUS_STATUS, &sv) ==
		    0) {
			if (sv.val1 != 0) {
				vbus_present = true;
			}
			report(R_NOTE, "chg.vbus", "VBUS %s (0x%x)",
			       sv.val1 ? "present" : "absent", sv.val1);
		}
		if (sensor_channel_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_STATUS, &sv) == 0) {
			report(R_NOTE, "chg.status", "0x%02x", sv.val1);
		}
		if (sensor_channel_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_ERROR, &sv) == 0) {
			err_ok = (sv.val1 == 0);
			report(err_ok ? R_PASS : R_FAIL, "chg.error", "%s (0x%02x)",
			       err_ok ? "none" : "LATCHED CHARGER ERROR", sv.val1);
		} else {
			report(R_FAIL, "chg.error", "read failed");
		}
	} else {
		report(R_FAIL, "chg.measure", "sensor_sample_fetch failed");
	}

	/* guarded UVP pack recovery (opt-in Kconfig only).
	 * Requires vbat_known (failed voltage read can never arm recovery), VBUS
	 * present, valid charger config, NTC monitor active, +11..+42 C, no errors.
	 * Arms BCHGVBATLOWCHARGE (0x03:0x50=1) ONLY below 2.10 V (VBATLOW), keeps it
	 * on repeat passes while < 2.20 V (+100 mV hyst), and auto-clears it to 0
	 * once >= 2.20 V (continuing trickle across 2.20..2.79 V) or if any gate drops.
	 */
	bool uvp_gates_ok = IS_ENABLED(CONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY) && cfg_ok &&
			    mon_ok && temp_ok && err_ok && en_known && vbus_known && vbus_present &&
			    vbat_known;
	bool uvp_active = uvp_gates_ok && (vbat_mv < CHG_VBAT_MIN_MV);
	bool uvp_need_bit = uvp_gates_ok && (vbat_mv < CHG_VBATLOW_ARM_MV);
	bool uvp_keep_bit = uvp_gates_ok && (vbat_mv < CHG_VBATLOW_CLR_MV);

	uint8_t vbatlow_reg = 0xFF;
	int vb_ret = pmic_rd(NPM_CHGR_BASE, NPM_CHGR_VBATLOW_CHG, &vbatlow_reg);
	bool vbatlow_is_set = (vb_ret == 0) && ((vbatlow_reg & 0x01U) != 0U);

	if (IS_ENABLED(CONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY) && vbatlow_is_set &&
	    !uvp_keep_bit) {
		int clr_ret = charger_vbatlow_set(false);

		if (clr_ret != 0) {
			err_ok = false;
			uvp_active = false;
			uvp_need_bit = false;
			report(R_FAIL, "chg.vbatlow",
			       "failed to auto-clear BCHGVBATLOWCHARGE (%d)", clr_ret);
		} else {
			vbatlow_is_set = false;
			if (uvp_gates_ok && vbat_mv >= CHG_VBATLOW_CLR_MV) {
				report(R_PASS, "chg.vbatlow",
				       "cleared BCHGVBATLOWCHARGE=0 at >=2.20 V (confirmed)");
			} else {
				report(R_NOTE, "chg.vbatlow",
				       "cleared BCHGVBATLOWCHARGE=0: UVP recovery gate dropped");
			}
		}
	}

	int blk = charger_state_blocks(uvp_keep_bit);

	if (blk != 0) {
		err_ok = false;
		uvp_active = false;
		uvp_need_bit = false;
		if (IS_ENABLED(CONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY) && vbatlow_is_set) {
			(void)charger_vbatlow_set(false);
		}
		report(R_FAIL, "chg.state", "%s (%d)",
		       (blk == -EPERM) ? "BCHGVBATLOWCHARGE is set"
				       : "charger error or sensor fault register set",
		       blk);
	}

	bool allow_charging = IS_ENABLED(CONFIG_BAND_SELFTEST_ENABLE_CHARGING) && cfg_ok &&
			      mon_ok && temp_ok && err_ok && en_known && (vbat_ok || uvp_active);

	if (!allow_charging) {
		if (!en_known || en_set) {
			charger_off_report(
				IS_ENABLED(CONFIG_BAND_SELFTEST_ENABLE_CHARGING)
					? "charging conditions not met while charger on or unknown"
					: "default build does not permit charging");
		}
		if (IS_ENABLED(CONFIG_BAND_SELFTEST_ENABLE_CHARGING)) {
			report(R_SKIP, "chg.enable",
			       "not enabled (need valid config, NTC monitor, VBAT 2.8-4.25 V%s, temp 11-42 C, no error)",
			       IS_ENABLED(CONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY)
				       ? " or UVP recovery on VBUS"
				       : "");
		}
		return;
	}

	if (uvp_need_bit && !vbatlow_is_set) {
		ret = charger_vbatlow_set(true);
		if (ret != 0) {
			report(R_FAIL, "chg.vbatlow",
			       "failed to arm BCHGVBATLOWCHARGE=1 (%d): charging aborted", ret);
			charger_off_report("BCHGVBATLOWCHARGE arm failed");
			return;
		}
		vbatlow_is_set = true;
		report(R_NOTE, "chg.vbatlow",
		       "armed BCHGVBATLOWCHARGE=1 for guarded UVP trickle (6.4 mA, 10 min tOUTTRICKLE)");
	}

	if (en_set) {
		report(R_NOTE, "chg.enable", "already enabled and all checks still pass");
		return;
	}

	ret = charger_enable_confirmed(uvp_keep_bit);
	if (ret != 0) {
		if (vbatlow_is_set) {
			(void)charger_vbatlow_set(false);
		}
		report(R_FAIL, "chg.enable", "enable failed or not confirmed (%d)", ret);
		charger_off_report("enable not confirmed");
	} else if (uvp_active) {
		report(R_PASS, "chg.enable",
		       "enabled in guarded UVP trickle (6.4 mA -> 64 mA CC, 4.20 V / 4.10 V warm), confirmed by %s",
		       PMIC_NAME);
	} else {
		report(R_PASS, "chg.enable", "enabled (64 mA, 4.20 V / 4.10 V warm), confirmed by %s",
		       PMIC_NAME);
	}
}

/* ------------------------------------------------------------ 2. ADXL367 */

static void test_accel(void)
{
	uint8_t id[4];
	uint8_t st = 0;
	uint8_t st2 = 0;
	struct sensor_value xyz[3];
	int32_t mg[3];
	int64_t norm2;
	int ret;

	/* U11 TPS62821 EN=VIN=+VSYS disables active discharge
	 * (~35 s passive decay vs ADXL367 <50 mV >=300 ms POR). Issue an explicit
	 * SOFT_RESET (0x1F = 0x52) ONLY when the driver is not yet initialized so
	 * Pass 2+ never drops ADXL367 into STANDBY behind device_init()'s -EALREADY.
	 */
	if (!device_is_ready(accel)) {
		ret = i2c_reg_write_byte_dt(&accel_i2c, ADXL367_REG_SOFT_RESET,
					    ADXL367_SOFT_RESET_CODE);
		if (ret != 0) {
			report(R_FAIL, "accel.reset", "SOFT_RESET (0x1F=0x52) failed (%d)", ret);
		} else {
			k_msleep(10); /* >8 ms soft-reset + NVM fuse reload settle */
		}
	}

	ret = i2c_burst_read_dt(&accel_i2c, ADXL367_REG_DEVID_AD, id, sizeof(id));
	if (ret != 0) {
		report(R_FAIL, "accel.id", "no answer at 0x%02X (%d)", ADDR_ACCEL, ret);
	} else if (id[0] == 0xAD && id[1] == 0x1D && id[2] == 0xF7) {
		report(R_PASS, "accel.id", "ADXL367 rev %u (AD 1D F7)", id[3]);
	} else {
		report(R_FAIL, "accel.id", "got %02X %02X %02X (want AD 1D F7)", id[0], id[1],
		       id[2]);
	}

	ret = device_init(accel);
	if ((ret != 0 && ret != -EALREADY) || !device_is_ready(accel)) {
		report(R_FAIL, "accel.sample", "driver init failed (%d)%s", ret,
		       (ret == -EALREADY) ? ": failed earlier in this boot; reset board to retry"
					  : "");
		return;
	}
	bool got_status = false;

	for (int i = 0; i < 20; i++) {
		if (i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_STATUS, &st) == 0) {
			got_status = true;
			if ((st & ADXL367_STATUS_DATA_RDY) != 0U) {
				break;
			}
		}
		k_msleep(10);
	}
	/* Post-init check: STATUS (0x0B) b7 ERR_USER_REGS and STATUS2 (0x45) b7:6
	 * ERR_FUSE_REGS | FUSE_REFRESH must all be clear (ADXL367 Rev 0 Tables 23 & 75).
	 */
	ret = i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_STATUS2, &st2);
	if (!got_status || ret != 0) {
		report(R_FAIL, "accel.status", "STATUS/STATUS2 read failed (got_st=%d st2=%d)",
		       got_status ? 1 : 0, ret);
	} else if ((st & ADXL367_STATUS_ERR_USER_REGS) != 0U ||
		   (st2 & (ADXL367_STATUS2_ERR_FUSE | ADXL367_STATUS2_FUSE_REFRESH)) != 0U) {
		report(R_FAIL, "accel.status",
		       "fault bits set: STATUS=0x%02X (ERR_USER=%u) STATUS2=0x%02X (ERR_FUSE=%u FUSE_REF=%u)",
		       st, (st & ADXL367_STATUS_ERR_USER_REGS) ? 1U : 0U, st2,
		       (st2 & ADXL367_STATUS2_ERR_FUSE) ? 1U : 0U,
		       (st2 & ADXL367_STATUS2_FUSE_REFRESH) ? 1U : 0U);
	} else {
		report(R_PASS, "accel.status",
		       "STATUS=0x%02X STATUS2=0x%02X (ERR_USER/FUSE/REFRESH clear)", st, st2);
	}

	/* Active ACC_INT1 (P0.03) continuity check (ADXL367 Rev 0 pp. 27, 31, 42-45, 60):
	 *   - p. 31: changes to registers 0x00..0x2C (including INTMAP1_LOWER 0x2A) MUST be
	 *     made in STANDBY (POWER_CTL[1:0] = 0); writing 0x2A in MEASURE mode may apply
	 *     for only part of a measurement and miss polling at Zephyr's 12.5 Hz ODR.
	 *   - p. 60: unmapped INT1 is Hi-Z with a bus keeper (state latched/undefined);
	 *     mapping DATA_RDY (0x01) in STANDBY with DATA_READY cleared actively push-pull
	 *     drives INT1 LOW (idle=0), entering MEASURE drives INT1 HIGH (active=1) on the
	 *     first valid sample (~145 ms at 12.5 Hz ODR), and reading XDATA (0x08) while
	 *     INTMAP1=0x01 clears DATA_READY (<=120 us, p. 27) and drives INT1 LOW (clear=0)
	 *     before restoring INTMAP1 in STANDBY (leaving the bus keeper cleanly at 0).
	 */
	{
		uint8_t orig_pwr = 0;
		uint8_t orig_map = 0;
		uint8_t dummy = 0;
		bool got_orig = false;
		int idle_before = -1;
		int active_seen = 0;
		int idle_after = -1;
		int mret = i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_POWER_CTL, &orig_pwr);

		if (mret == 0) {
			mret = i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_INTMAP1_LOWER,
						    &orig_map);
		}
		if (mret == 0) {
			got_orig = true;
			mret = i2c_reg_write_byte_dt(&accel_i2c, ADXL367_REG_POWER_CTL,
						     orig_pwr & ~ADXL367_POWER_CTL_MEASURE_MSK);
		}
		if (mret == 0) {
			k_msleep(2);
			mret = i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_XDATA, &dummy);
		}
		if (mret == 0) {
			mret = i2c_reg_write_byte_dt(&accel_i2c, ADXL367_REG_INTMAP1_LOWER,
						     ADXL367_INTMAP1_DATA_RDY);
		}
		if (mret == 0) {
			k_msleep(2);
			idle_before = gpio_pin_get_dt(&acc_int1);
			mret = i2c_reg_write_byte_dt(&accel_i2c, ADXL367_REG_POWER_CTL, orig_pwr);
		}
		if (mret == 0) {
			for (int i = 0; i < 250; i++) {
				if (gpio_pin_get_dt(&acc_int1) == 1) {
					active_seen = 1;
					break;
				}
				k_msleep(1);
			}
			mret = i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_XDATA, &dummy);
			if (mret == 0) {
				k_msleep(2);
				idle_after = gpio_pin_get_dt(&acc_int1);
			}
		}
		if (got_orig) {
			int rret = i2c_reg_write_byte_dt(
				&accel_i2c, ADXL367_REG_POWER_CTL,
				orig_pwr & ~ADXL367_POWER_CTL_MEASURE_MSK);

			if (rret == 0) {
				k_msleep(2);
				rret = i2c_reg_write_byte_dt(&accel_i2c, ADXL367_REG_INTMAP1_LOWER,
							     orig_map);
			}
			if (rret == 0) {
				k_msleep(2);
				rret = i2c_reg_write_byte_dt(&accel_i2c, ADXL367_REG_POWER_CTL,
							     orig_pwr);
			}
			if (mret == 0 && rret != 0) {
				mret = rret;
			}
		}
		if (mret == 0) {
			for (int i = 0; i < 25; i++) {
				uint8_t s_now = 0;

				if (i2c_reg_read_byte_dt(&accel_i2c, ADXL367_REG_STATUS, &s_now) ==
					    0 &&
				    (s_now & ADXL367_STATUS_DATA_RDY) != 0U) {
					break;
				}
				k_msleep(10);
			}
		}
		if (mret != 0) {
			report(R_FAIL, "accel.int1", "INTMAP1_LOWER (0x2A) I2C error (%d)", mret);
		} else if (idle_before == 0 && active_seen == 1 && idle_after == 0) {
			report(R_PASS, "accel.int1",
			       "ACC_INT1 (P0.03) active toggle 0->1->0 (DATA_RDY)");
		} else {
			report(R_FAIL, "accel.int1",
			       "ACC_INT1 (P0.03) toggle failed (idle=%d active=%d clear=%d; check Wire 13 / VCOM0 HWFC OFF)",
			       idle_before, active_seen, idle_after);
		}
	}

	ret = sensor_sample_fetch(accel);
	ret = ret ? ret : sensor_channel_get(accel, SENSOR_CHAN_ACCEL_XYZ, xyz);
	if (ret != 0) {
		report(R_FAIL, "accel.sample", "read failed (%d)", ret);
		return;
	}
	for (int i = 0; i < 3; i++) {
		mg[i] = sensor_ms2_to_mg(&xyz[i]);
	}
	norm2 = (int64_t)mg[0] * mg[0] + (int64_t)mg[1] * mg[1] + (int64_t)mg[2] * mg[2];
	if (norm2 >= 700LL * 700LL && norm2 <= 1300LL * 1300LL) {
		report(R_PASS, "accel.sample", "x=%d y=%d z=%d mg (~1 g)", mg[0], mg[1], mg[2]);
	} else {
		report(R_FAIL, "accel.sample", "x=%d y=%d z=%d mg (magnitude outside 0.7-1.3 g)",
		       mg[0], mg[1], mg[2]);
	}
}

/* ----------------------------------------------------- 3. TMP119 (Bus A) */

static void test_temp(void)
{
	uint8_t raw[2];
	struct sensor_value sv;
	char buf[16];
	int64_t mc;
	int ret;

	ret = i2c_burst_read_dt(&temp_i2c, TMP119_REG_DEVICE_ID, raw, sizeof(raw));
	if (ret != 0 && IS_ENABLED(CONFIG_BAND_TARGET_KITS)) {
		report(R_NOTE, "temp.*", "no TMP119 at 0x%02X (optional on kits)", ADDR_TEMP);
		return;
	}
	if (ret != 0) {
		report(R_FAIL, "temp.id", "no answer at 0x%02X (%d)", ADDR_TEMP, ret);
	} else if (sys_get_be16(raw) == TMP119_DEVICE_ID) {
		report(R_PASS, "temp.id", "TMP119: device ID 0x%04X", sys_get_be16(raw));
	} else if (sys_get_be16(raw) == TMP119_DEVICE_ID_ALT) {
		report(R_PASS, "temp.id", "device ID 0x%04X (TMP117 value; TMP119 expected 0x%04X)",
		       sys_get_be16(raw), TMP119_DEVICE_ID);
	} else {
		report(R_FAIL, "temp.id", "device ID 0x%04X, want 0x%04X", sys_get_be16(raw),
		       TMP119_DEVICE_ID);
	}

	ret = device_init(skin_temp);
	if ((ret != 0 && ret != -EALREADY) || !device_is_ready(skin_temp)) {
		report(R_FAIL, "temp.sample", "driver init failed (%d)%s", ret,
		       (ret == -EALREADY) ? ": failed earlier in this boot; reset board to retry"
					  : "");
		return;
	}
	for (int i = 0; i < 60; i++) {
		ret = sensor_sample_fetch(skin_temp);
		if (ret != -EBUSY) {
			break;
		}
		k_msleep(50);
	}
	ret = ret ? ret : sensor_channel_get(skin_temp, SENSOR_CHAN_AMBIENT_TEMP, &sv);
	if (ret != 0) {
		report(R_FAIL, "temp.sample", "read failed (%d)", ret);
		return;
	}
	mc = sensor_value_to_milli(&sv);
	report((mc > 5000 && mc < 50000) ? R_PASS : R_FAIL, "temp.sample", "%s C%s",
	       milli_str(buf, sizeof(buf), mc),
	       (mc > 5000 && mc < 50000) ? "" : " (outside 5 to 50 C)");
}

/* ----------------------------------------------------- 4. DA7280 (Bus A) */

static void test_haptic(void)
{
	uint8_t rev = 0;
	uint8_t ctl = 0;
	int ret;

	ret = i2c_reg_read_byte_dt(&haptic_i2c, DA7280_REG_CHIP_REV, &rev);
	if (ret != 0 && IS_ENABLED(CONFIG_BAND_TARGET_KITS)) {
		report(R_NOTE, "haptic.*", "no DA7280 at 0x%02X (optional on kits)", ADDR_HAPTIC);
		return;
	}
	if (ret != 0) {
		report(R_FAIL, "haptic.id", "no answer at 0x%02X (%d)", ADDR_HAPTIC, ret);
		return;
	}
	if (rev == DA7280_CHIP_REV) {
		report(R_PASS, "haptic.id", "DA7280: CHIP_REV 0x%02X", rev);
	} else {
		report(R_FAIL, "haptic.id", "CHIP_REV 0x%02X, want 0x%02X", rev, DA7280_CHIP_REV);
	}

	ret = i2c_reg_read_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL1, &ctl);
	if (ret != 0) {
		report(R_FAIL, "haptic.mode", "TOP_CTL1 read failed (%d)", ret);
	} else if ((ctl & DA7280_TOP_CTL1_IDLE_MASK) == DA7280_TOP_CTL1_IDLE) {
		report(R_PASS, "haptic.mode", "IDLE (TOP_CTL1 0x%02X, 0.36 uA)%s", ctl,
		       vbus_present ? "; buzz inhibited on VBUS" : "");
	} else if ((ctl & DA7280_OP_MODE_MASK) != 0U) {
		report(R_FAIL, "haptic.mode", "OPERATION_MODE %u != 0 (motor active at boot!)",
		       ctl & DA7280_OP_MODE_MASK);
	} else {
		report(R_FAIL, "haptic.mode",
		       "STANDBY_EN set (TOP_CTL1 0x%02X burns 0.8-1.0 mA; want 0x00 IDLE)", ctl);
	}
}
#endif /* !CONFIG_BAND_KITS_CLICK_ONLY */

/* -------------------------- 5. sensor supplies (P0.02/P0.04) + AS7058A SPI */

/* Reconcile sensor supplies at start of every pass per AS7058A DS001077 Table 4
 * ("VCSELS must not be below VAVDD"): drive AVDD_EN (P0.02) low FIRST, wait
 * AFE_AVDD_DISCHG_MS (5 ms for U7 TPS7A2018P 150 Ohm active output discharge to
 * pull +1V8A to 0 V), and only then drive VLED_EN (P0.04) low. If AVDD_EN cannot
 * be guaranteed low, leave VLED_EN untouched and suspend sequencing so VCSELS
 * never drops below a live AVDD rail.
 */
static void afe_reconcile(void)
{
	if (!gpio_is_ready_dt(&avdd_en) ||
	    gpio_pin_configure_dt(&avdd_en, GPIO_OUTPUT_INACTIVE) != 0) {
		afe_suspended = true;
		report(R_FAIL, "gpio.avdd_en",
		       "cannot drive P0.02 (AVDD_EN) low: VLED left as it is, sensor sequencing suspended");
		return;
	}
	afe_avdd_on = false;
	k_msleep(AFE_AVDD_DISCHG_MS);

	if (!gpio_is_ready_dt(&vled_en) ||
	    gpio_pin_configure_dt(&vled_en, GPIO_OUTPUT_INACTIVE) != 0) {
		afe_suspended = true;
		report(R_FAIL, "gpio.vled_en",
		       "cannot drive P0.04 (VLED_EN) low: AVDD confirmed off, sensor sequencing suspended");
		return;
	}
	afe_vled_on = false;
	if (afe_suspended) {
		report(R_NOTE, "afe.reconcile",
		       "AVDD_EN and VLED_EN confirmed off: sensor sequencing resumed");
	}
	afe_suspended = false;
}

#if !IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
/* AS7058A DS001077 sequencing:
 *   - Power-up: AVDD_EN (P0.02) high -> AFE_VCSELS_DELAY_MS (1 ms = tST_VCSELS typ)
 *     -> VBUS re-read immediately before VLED_EN -> VLED_EN high -> 5 ms settle.
 *   - Power-down: AVDD_EN low FIRST -> AFE_AVDD_DISCHG_MS (5 ms active discharge)
 *     -> VLED_EN low (keeps V_VCSELS >= V_AVDD throughout power-down).
 * VLED_EN is NEVER driven high when vbus_present or !vbus_known.
 */
static int afe_power(bool on, bool enable_vled)
{
	int ret;

	if (afe_suspended) {
		return -EBUSY;
	}

	if (on) {
		ret = gpio_pin_set_dt(&avdd_en, 1);
		if (ret != 0) {
			return ret;
		}
		afe_avdd_on = true;
		k_msleep(AFE_VCSELS_DELAY_MS);
		if (!enable_vled) {
			k_msleep(4);
			return 0;
		}
#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS)
		/* re-read VBUSINSTATUS between AVDD_EN+1 ms and
		 * VLED_EN so a charger clip landing during tST_VCSELS never asserts VLED_EN.
		 */
		{
			uint8_t vbus_now = 0;
			int vret = pmic_rd(NPM_VBUS_BASE, NPM_VBUS_STATUS, &vbus_now);

			if (vret != 0) {
				vbus_known = false;
				if (gpio_pin_set_dt(&avdd_en, 0) != 0) {
					afe_suspended = true;
				} else {
					afe_avdd_on = false;
				}
				report(R_FAIL, "afe.vbus",
				       "VBUS unreadable (%d) between AVDD_EN and VLED_EN: AVDD dropped, VLED never asserted",
				       vret);
				report(R_SKIP, "afe.*",
				       "AS7058A checks skipped: VBUS status unknown before VLED_EN");
				return -EIO;
			}
			if ((vbus_now & 0x01U) != 0U) {
				vbus_known = true;
				vbus_present = true;
				if (gpio_pin_set_dt(&avdd_en, 0) != 0) {
					afe_suspended = true;
					report(R_FAIL, "afe.vbus_abort",
					       "VBUS inserted before VLED_EN and AVDD_EN drop FAILED: sequencing suspended");
					return -EIO;
				}
				afe_avdd_on = false;
				report(R_NOTE, "afe.vbus_abort",
				       "VBUS inserted during 1 ms tST_VCSELS window before VLED_EN: AVDD_EN dropped, VLED_EN never asserted");
				report(R_SKIP, "afe.*",
				       "AS7058A checks aborted on VBUS insertion before VLED_EN");
				return -ECANCELED;
			}
		}
#endif
		ret = gpio_pin_set_dt(&vled_en, 1);
		if (ret == 0) {
			afe_vled_on = true;
			k_msleep(5);
			return 0;
		}
		/* VLED_EN write failed: drop AVDD immediately so AVDD is not held above 0 V VCSELS. */
	} else {
		ret = 0;
	}

	if (gpio_pin_set_dt(&avdd_en, 0) != 0) {
		afe_suspended = true; /* VLED stays up above an unconfirmed AVDD_EN */
		return -EIO;
	}
	afe_avdd_on = false;
	k_msleep(AFE_AVDD_DISCHG_MS);

	if (gpio_pin_set_dt(&vled_en, 0) != 0) {
		afe_suspended = true;
		return -EIO;
	}
	afe_vled_on = false;
	return ret;
}
#endif /* !CONFIG_BAND_KITS_BUS_A_ONLY */

/* Runtime Gate 6 safety guard: called while +VLED (TPS612994 4.5 V boost) is
 * active. Re-reads nPM1300 VBUSINSTATUS; if a charger is attached (or VBUS
 * status cannot be read), immediately executes the DS001077 Table 4 emergency
 * shutdown (AVDD_EN=0 -> >=5 ms active discharge -> VLED_EN=0) so +VSYS never
 * overdrives the active boost and VCSELS never drops beneath AVDD.
 */
int band_afe_vbus_guard(void)
{
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
	return 0;
#else
	uint8_t vbus_now = 0;
	int rd_ret;
	int off_ret;

	if (!afe_vled_on) {
		return 0;
	}

	rd_ret = pmic_rd(NPM_VBUS_BASE, NPM_VBUS_STATUS, &vbus_now);
	if (rd_ret != 0) {
		vbus_known = false;
		off_ret = afe_power(false, true);
		report(R_FAIL, "afe.vbus_abort",
		       "VBUS unreadable (%d) while +VLED active: emergency AVDD->5ms->VLED shutdown %s (%d)",
		       rd_ret, (off_ret == 0) ? "OK" : "FAILED", off_ret);
		return -EIO;
	}

	if ((vbus_now & 0x01U) == 0U) {
		return 0;
	}

	vbus_known = true;
	vbus_present = true;
	off_ret = afe_power(false, true);
	if (off_ret != 0) {
		report(R_FAIL, "afe.vbus_abort",
		       "VBUS inserted while +VLED active: emergency shutdown FAILED (%d), sequencing suspended",
		       off_ret);
		return -EIO;
	}
	report(R_NOTE, "afe.vbus_abort",
	       "VBUS inserted while +VLED active: AVDD_EN=0 -> %d ms -> VLED_EN=0 completed safely",
	       AFE_AVDD_DISCHG_MS);
	/* never allow a VBUS-aborted run to report PASS. */
	report(R_SKIP, "afe.*",
	       "AS7058A test aborted on live VBUS insertion (see afe.vbus_abort)");
	return -ECANCELED;
#endif
}

/* runtime LRA/VLED interlock + Gate 6.2 DRO pulse helper.
 * Always hard-blocked when VBUS is present or unknown (-EACCES).
 * Normal runtime (allow_during_vled == false) blocks DA7280 whenever +VLED is active
 * (-EBUSY) so U9 (80-120 mA) + DA7280 cannot exceed nPM1300 200 mA IBATLIMLOW.
 */
int band_haptic_dro_pulse(uint8_t override_val, uint32_t duration_ms, bool allow_during_vled)
{
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS) || IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	(void)override_val;
	(void)duration_ms;
	(void)allow_during_vled;
	return -ENOTSUP;
#else
	uint32_t per;
	uint8_t nommax;
	uint8_t absmax;
	int imax_code;
	uint8_t ctl = 0xFF;
	int ret = 0;

	if (!vbus_known || vbus_present) {
		return -EACCES;
	}
	if (afe_vled_on && !allow_during_vled) {
		return -EBUSY;
	}
	if (!device_is_ready(bus_a) || override_val == 0U || override_val > 0x7FU ||
	    duration_ms == 0U) {
		return -EINVAL;
	}

	/* DA7280 CFR0011-120-00 Tables 27-31, 36, 46-47:
	 *   LRA_PER[14:0] = 1 / (f_LRA * 1333.32 ns) = 750008 / f_LRA
	 *   NOMMAX/ABSMAX = V_mV * 10 / 234 (23.4 mV/step)
	 *   IMAX[4:0]     = (I_mA - 28.6) / 7.2
	 */
	per = 750008U / (uint32_t)CONFIG_BAND_LRA_FREQ_HZ;
	nommax = (uint8_t)(((uint32_t)CONFIG_BAND_LRA_NOMMAX_MV * 10U) / 234U);
	absmax = (uint8_t)(((uint32_t)CONFIG_BAND_LRA_ABSMAX_MV * 10U) / 234U);
	imax_code = ((CONFIG_BAND_LRA_IMAX_MA * 10) - 286) / 72;
	if (imax_code < 0) {
		imax_code = 0;
	} else if (imax_code > 31) {
		imax_code = 31;
	}

	/* Keep STANDBY_EN=0 (0x00 IDLE = 0.36 uA, never 0x08 STANDBY = 0.8-1.0 mA;
	 * DA7280 CFR0011-120-00 Table 6 p. 12, §5.6.5 p. 29, Table 46 pp. 67-68).
	 */
	ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL1, DA7280_TOP_CTL1_IDLE);
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_FRQ_LRA_PER_H, (uint8_t)(per >> 7));
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_FRQ_LRA_PER_L, (uint8_t)(per & 0x7FU));
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_ACTUATOR1, nommax);
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_ACTUATOR2, absmax);
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_ACTUATOR3, (uint8_t)imax_code);
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_TOP_CFG1, DA7280_TOP_CFG1_LRA_STD);
	/* Update OVERRIDE_VAL before entering DRO mode (DA7280 §5.2.4 p. 30). */
	if (ret == 0) ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL2, override_val);
	if (ret == 0) {
		ret = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL1, DA7280_OP_MODE_DRO);
	}

	for (uint32_t ms = 0; ret == 0 && ms < duration_ms; ms++) {
		if (afe_vled_on) {
			int gret = band_afe_vbus_guard();

			if (gret != 0) {
				ret = gret;
				break;
			}
		}
		k_msleep(1);
	}

	/* Unconditionally stop DRO and confirm DA7280 returned to 0.36 uA IDLE
	 * (STANDBY_EN == 0 and OPERATION_MODE == 0 -> TOP_CTL1[3:0] == 0x00).
	 */
	{
		int r1 = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL2, 0x00U);
		int r2 = i2c_reg_write_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL1,
					       DA7280_TOP_CTL1_IDLE);
		int r3 = i2c_reg_read_byte_dt(&haptic_i2c, DA7280_REG_TOP_CTL1, &ctl);

		if (r1 != 0 || r2 != 0 || r3 != 0 ||
		    (ctl & DA7280_TOP_CTL1_IDLE_MASK) != DA7280_TOP_CTL1_IDLE) {
			return -EIO;
		}
	}

	return ret;
#endif
}

#if !IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
static int afe_reg_rd(uint8_t reg, uint8_t *val)
{
	return i2c_reg_read_byte_dt(&afe_click_i2c, reg, val);
}

static int afe_reg_wr(uint8_t reg, uint8_t val)
{
	return i2c_reg_write_byte_dt(&afe_click_i2c, reg, val);
}

static int afe_fifo_rd3(uint8_t raw[3])
{
	return i2c_burst_read_dt(&afe_click_i2c, AS7058_REG_FIFOL, raw, 3);
}
#else
/* AS7058_DS001077.pdf v2-00 p. 66 Figs. 59-60 SPI framing:
 *   - Single Read:  Byte 0 = A[7:0], Byte 1 = 0x80 (RW=1 | RSVD), Byte 2 = dummy -> rx[2]
 *   - Single Write: Byte 0 = A[7:0], Byte 1 = 0x00 (RW=0 | RSVD), Byte 2 = DI[7:0]
 *   - Burst Read:   Byte 0 = A[7:0], Byte 1 = 0x80 (RW=1 | RSVD), Byte 2..4 = dummy -> rx[2..4]
 */
static int afe_reg_rd(uint8_t reg, uint8_t *val)
{
	uint8_t tx[3] = {reg, AS7058_SPI_READ_CMD, 0x00U};
	uint8_t rx[3] = {0};
	const struct spi_buf txb = {.buf = tx, .len = sizeof(tx)};
	const struct spi_buf rxb = {.buf = rx, .len = sizeof(rx)};
	const struct spi_buf_set txs = {.buffers = &txb, .count = 1};
	const struct spi_buf_set rxs = {.buffers = &rxb, .count = 1};
	int ret;

	ret = spi_transceive_dt(&afe_spi, &txs, &rxs);
	if (ret == 0) {
		*val = rx[2];
	}
	return ret;
}

static int afe_reg_wr(uint8_t reg, uint8_t val)
{
	uint8_t tx[3] = {reg, AS7058_SPI_WRITE_CMD, val};
	const struct spi_buf txb = {.buf = tx, .len = sizeof(tx)};
	const struct spi_buf_set txs = {.buffers = &txb, .count = 1};

	return spi_transceive_dt(&afe_spi, &txs, NULL);
}

static int afe_fifo_rd3(uint8_t raw[3])
{
	uint8_t tx[5] = {AS7058_REG_FIFOL, AS7058_SPI_READ_CMD, 0x00U, 0x00U, 0x00U};
	uint8_t rx[5] = {0};
	const struct spi_buf txb = {.buf = tx, .len = sizeof(tx)};
	const struct spi_buf rxb = {.buf = rx, .len = sizeof(rx)};
	const struct spi_buf_set txs = {.buffers = &txb, .count = 1};
	const struct spi_buf_set rxs = {.buffers = &rxb, .count = 1};
	int ret;

	ret = spi_transceive_dt(&afe_spi, &txs, &rxs);
	if (ret == 0) {
		raw[0] = rx[2];
		raw[1] = rx[3];
		raw[2] = rx[4];
	}
	return ret;
}

/* Read-only diagnostic probe for DS001077 p. 66 prose byte order {0x80, 0xEC, 0x00}:
 * called ONLY when Figs. 59-60 read of SILICON_ID failed. Never triggers any writes.
 */
static void afe_spi_diag_prose_probe(void)
{
	uint8_t tx[3] = {AS7058_SPI_READ_CMD, AS7058_REG_SILICON_ID, 0x00U};
	uint8_t rx[3] = {0};
	const struct spi_buf txb = {.buf = tx, .len = sizeof(tx)};
	const struct spi_buf rxb = {.buf = rx, .len = sizeof(rx)};
	const struct spi_buf_set txs = {.buffers = &txb, .count = 1};
	const struct spi_buf_set rxs = {.buffers = &rxb, .count = 1};
	int ret;

	ret = spi_transceive_dt(&afe_spi, &txs, &rxs);
	report(R_NOTE, "afe.spi_diag",
	       "read-only prose-order probe {80 EC 00} -> ret=%d rx=[%02X %02X %02X] (DS001077 p.66 check; writes stay blocked)",
	       ret, rx[0], rx[1], rx[2]);
}
#endif

struct afe_ppg_phase {
	uint32_t samples[AS7058_CLICK_PPG_N];
	uint32_t got;
	uint32_t smin;
	uint32_t smean;
	uint32_t smax;
	uint8_t st_led;
	uint8_t st_seq;
	bool overflow;
	bool bad_marker;
	bool irq_checked;
	int irq_idle_before;
	int irq_active_seen;
	int irq_idle_after;
	int stop_ret;
	int st_led_ret;
	int st_seq_ret;
};

/* Stop AS7058A sequencer reliably: write 0, wait until start_seq (bit 0) clears,
 * then issue a second stop write (ams OSRAM / MIKROE-6851 lifemetrics.c silicon quirk).
 */
static int afe_seq_stop(void)
{
	uint8_t st = 0;
	int ret = afe_reg_wr(AS7058_REG_SEQ_START, 0x00U);

	if (ret != 0) {
		return ret;
	}
	for (int i = 0; i < 50; i++) {
		ret = afe_reg_rd(AS7058_REG_SEQ_START, &st);
		if (ret != 0) {
			return ret;
		}
		if ((st & AS7058_SEQ_START_BIT) == 0U) {
			break;
		}
		k_msleep(1);
	}
	return afe_reg_wr(AS7058_REG_SEQ_START, 0x00U);
}

static int afe_ppg_capture_phase(uint8_t led_sel, uint8_t ictrl_reg, uint8_t ictrl_val,
				 bool guard_vbus, bool check_irq, struct afe_ppg_phase *p)
{
	int ret;
	uint8_t clr = 0;

	memset(p, 0, sizeof(*p));
	p->st_led = 0xFFU; /* Never default to 0: failed status read cannot masquerade as OK */
	p->st_seq = 0xFFU;
	p->irq_idle_before = -1;
	p->irq_idle_after = -1;

	if (guard_vbus) {
		ret = band_afe_vbus_guard();
		if (ret != 0) {
			return ret;
		}
	}

	/* LED_SUB1 (0x50): 0x00 = dark/ambient baseline, 1=LED1 (Green), 2=LED2 (Red), 3=LED3 (IR). */
	ret = afe_reg_wr(ictrl_reg, ictrl_val);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_LED_SUB1, led_sel);
	/* Clear FIFO with sinc_randext_en=0 (DS001077 Table 199, bit 2 = 0 -> deterministic
	 * zero extension rather than randomized LSBs, so p2p > 0 reflects real ADC variation)
	 * and fifo_threshold[8] = 0. Also clear stale latched STATUS_SEQ / STATUS_LED / STATUS.
	 */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_FIFO_CTRL, 0x80U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_FIFO_CTRL, 0x00U);
	if (ret == 0) ret = afe_reg_rd(AS7058_REG_STATUS_SEQ, &clr);
	if (ret == 0) ret = afe_reg_rd(AS7058_REG_STATUS_LED, &clr);
	if (ret == 0) ret = afe_reg_rd(AS7058_REG_STATUS, &clr);
	if (ret == 0 && check_irq) {
		p->irq_checked = true;
		p->irq_idle_before = gpio_pin_get_dt(&afe_int);
	}
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_SEQ_START, AS7058_SEQ_START_BIT);
	if (ret != 0) {
		return ret;
	}

	for (int poll = 0; poll < 200 && p->got < AS7058_CLICK_PPG_N; poll++) {
		uint8_t lvl0 = 0, lvl1 = 0;

		if (guard_vbus) {
			ret = band_afe_vbus_guard();
			if (ret != 0) {
				return ret; /* Rails already cut cleanly by vbus_guard */
			}
		}

		ret = afe_reg_rd(AS7058_REG_FIFO_LEVEL0, &lvl0);
		if (ret == 0) {
			ret = afe_reg_rd(AS7058_REG_FIFO_LEVEL1, &lvl1);
		}
		if (ret != 0) {
			p->stop_ret = afe_seq_stop();
			return ret;
		}
		if ((lvl1 & 0x04U) != 0U) {
			p->overflow = true;
		}
		uint16_t avail = (uint16_t)(((uint16_t)(lvl1 & 0x03U) << 8) | lvl0);

		if (check_irq && avail > 0U && p->irq_active_seen == 0 &&
		    gpio_pin_get_dt(&afe_int) == 1) {
			p->irq_active_seen = 1;
		}

		while (avail > 0U && p->got < AS7058_CLICK_PPG_N) {
			uint8_t raw[3] = {0};

			ret = afe_fifo_rd3(raw);
			if (ret != 0) {
				p->stop_ret = afe_seq_stop();
				return ret;
			}
			uint8_t marker = raw[0] & 0x07U;

			if (marker > 1U) { /* DS001077 Table 12: 000/001 = MOD1 (PPG1) */
				p->bad_marker = true;
			}
			p->samples[p->got++] = ((uint32_t)raw[2] << 12) |
					       ((uint32_t)raw[1] << 4) |
					       ((uint32_t)raw[0] >> 4);
			avail--;
		}
		if (p->got < AS7058_CLICK_PPG_N) {
			k_msleep(10);
		}
	}

	if (guard_vbus) {
		ret = band_afe_vbus_guard();
		if (ret != 0) {
			return ret;
		}
	}

	/* Propagate sequencer-stop and status-read errors (never discard return values). */
	p->stop_ret = afe_seq_stop();
	p->st_led_ret = afe_reg_rd(AS7058_REG_STATUS_LED, &p->st_led);
	p->st_seq_ret = afe_reg_rd(AS7058_REG_STATUS_SEQ, &p->st_seq);
	if (check_irq && p->stop_ret == 0) {
		/* DS001077 p. 187: irq_fifothreshold clears only when FIFO level drops to 0. */
		(void)afe_reg_wr(AS7058_REG_FIFO_CTRL, 0x80U);
		(void)afe_reg_wr(AS7058_REG_FIFO_CTRL, 0x00U);
		k_msleep(1);
		p->irq_idle_after = gpio_pin_get_dt(&afe_int);
	}

	if (p->got > 0U) {
		uint64_t sum = 0;

		p->smin = p->samples[0];
		p->smax = p->samples[0];
		for (uint32_t i = 0; i < p->got; i++) {
			if (p->samples[i] < p->smin) p->smin = p->samples[i];
			if (p->samples[i] > p->smax) p->smax = p->samples[i];
			sum += p->samples[i];
		}
		p->smean = (uint32_t)(sum / p->got);
	}

	if (p->stop_ret != 0) {
		return p->stop_ret;
	}
	if (p->st_led_ret != 0) {
		return p->st_led_ret;
	}
	if (p->st_seq_ret != 0) {
		return p->st_seq_ret;
	}
	return (p->got == AS7058_CLICK_PPG_N) ? 0 : -ETIMEDOUT;
}

static void afe_ppg_log_samples(const char *tag, const uint32_t *samples, uint32_t n)
{
	for (uint32_t base = 0; base < n; base += 8U) {
		report(R_NOTE, tag, "[%02u..%02u]: %u,%u,%u,%u,%u,%u,%u,%u",
		       base, base + 7U,
		       samples[base + 0U], samples[base + 1U],
		       samples[base + 2U], samples[base + 3U],
		       samples[base + 4U], samples[base + 5U],
		       samples[base + 6U], samples[base + 7U]);
	}
}

/* Unified I2C/SPI two-phase PPG FIFO optical self-test:
 *   - Kits (MIKROE-6851 Click v102, TWIM22 I2C 0x55): PPG1_PDSEL1 = 0x02 (PD2),
 *     3 cycles x 32 samples @ 64 Hz, delta strictly required; optionally followed
 *     by 1-cycle checks of Green LED1->PD3 (SFH 7074 PD2), Red LED2->PD5, and
 *     IR LED3->PD5 (SFH 7074 PD3 broadband) when CONFIG_BAND_CLICK_MULTI_LED=y.
 *   - Pod (Rev D EVT0, SPIM22 Figs. 59-60, +VLED 4.5 V): PPG1_PDSEL1 = 0x03 (PD1|PD2),
 *     CONFIG_BAND_POD_PPG_CYCLES (default 1) x 32 samples @ 64 Hz, polls
 *     band_afe_vbus_guard() throughout every wait/phase, checks STATUS_LED (led_lowvds)
 *     and STATUS_SEQ, enforces optical delta when CONFIG_BAND_POD_PPG_REQUIRE_DELTA=y.
 * Also verifies active AFE_INT (P1.06) toggle via FIFO threshold IRQ on cycle 1.
 * Returns 0 on normal completion (pass or fail already reported), or non-zero if
 * band_afe_vbus_guard() aborted and already cut +1V8A/+VLED.
 */
static int afe_ppg_burst(bool guard_vbus, bool *irq_reported_out)
{
	struct afe_ppg_phase off_p, on_p;
	uint8_t v = 0;
	int ret;
	int shut_ret = 0;
	bool need_shutdown = false;
	bool vbus_aborted = false;
	bool all_cycles_ok = true;
	int64_t min_delta = 0;
	int64_t max_delta = 0;
	uint32_t min_p2p = 0;
	uint8_t worst_lowvds = 0;
	bool any_overflow = false;
	bool any_bad_marker = false;
	bool any_flatline = false;
	bool any_no_delta = false;
	uint32_t last_off_mean = 0;
	uint32_t last_on_mean = 0;
	int cycles_done = 0;
	bool irq_checked = false;
	int irq_idle_before = -1;
	int irq_active_seen = 0;
	int irq_idle_after = -1;
#if IS_ENABLED(CONFIG_BAND_TARGET_KITS) && IS_ENABLED(CONFIG_BAND_CLICK_MULTI_LED)
	struct {
		const char *item;
		const char *desc;
		bool ran;
		bool ok;
		uint32_t off_mean;
		uint32_t on_mean;
		int64_t delta;
		uint32_t p2p;
		uint8_t st_led;
		bool overflow;
		bool bad_marker;
		bool flatline;
		bool no_delta;
	} multi_res[3];

	memset(multi_res, 0, sizeof(multi_res));
#endif
	const uint8_t pdsel = IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? AS7058_PDSEL_CLICK_G
								  : AS7058_PDSEL_POD_G;
	const uint8_t int_cfg = IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? AS7058_INT_CFG_INV : 0x00U;
	const int n_cycles = IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? CONFIG_BAND_CLICK_PPG_CYCLES
								 : CONFIG_BAND_POD_PPG_CYCLES;
	const bool require_delta =
		IS_ENABLED(CONFIG_BAND_TARGET_KITS) || IS_ENABLED(CONFIG_BAND_POD_PPG_REQUIRE_DELTA);

	if (irq_reported_out != NULL) {
		*irq_reported_out = false;
	}

	if (guard_vbus) {
		ret = band_afe_vbus_guard();
		if (ret != 0) {
			return ret;
		}
	}

	/* Soft reset + power up CONF | CTRL | MOD1 (0x07), release inverted isolation (0x18). */
	ret = afe_reg_wr(AS7058_REG_CHIP_CTRL, 0x01U);
	if (ret != 0) {
		report(R_FAIL, "afe.ppg", "CHIP_CTRL reset failed (%d)", ret);
		return 0;
	}
	k_msleep(5);

	if (guard_vbus) {
		ret = band_afe_vbus_guard();
		if (ret != 0) {
			return ret;
		}
	}

	ret = afe_reg_wr(AS7058_REG_PWR_ON, 0x07U);
	if (ret != 0) {
		report(R_FAIL, "afe.ppg", "PWR_ON write failed (%d)", ret);
		return 0;
	}
	need_shutdown = true;

	bool pwr_ready = false;

	for (int i = 0; i < 20; i++) {
		if (guard_vbus) {
			ret = band_afe_vbus_guard();
			if (ret != 0) {
				vbus_aborted = true;
				goto shutdown;
			}
		}
		if (afe_reg_rd(AS7058_REG_PWR_STAT, &v) == 0 && (v & 0x07U) == 0x07U) {
			pwr_ready = true;
			break;
		}
		k_msleep(1);
	}
	if (!pwr_ready) {
		ret = -ETIMEDOUT;
		report(R_FAIL, "afe.ppg", "PWR_STAT timeout (0x%02X, want 0x07)", v);
		goto shutdown;
	}
	ret = afe_reg_wr(AS7058_REG_PWR_ISO, 0x18U);
	if (ret != 0) {
		report(R_FAIL, "afe.ppg", "PWR_ISO release failed (%d)", ret);
		goto shutdown;
	}

	/* Clocks (PLL + 2 MHz HF_OSC + 32 kHz LF_OSC) and analog/LED references. */
	ret = afe_reg_wr(AS7058_REG_CLK_CFG, 0x07U);
	if (ret != 0) {
		report(R_FAIL, "afe.ppg", "CLK_CFG write failed (%d)", ret);
		goto shutdown;
	}
	bool pll_ready = false;

	for (int i = 0; i < 20; i++) {
		if (guard_vbus) {
			ret = band_afe_vbus_guard();
			if (ret != 0) {
				vbus_aborted = true;
				goto shutdown;
			}
		}
		if (afe_reg_rd(AS7058_REG_STATUS_CGB, &v) == 0 && (v & 0x03U) == 0x03U) {
			pll_ready = true;
			break;
		}
		k_msleep(1);
	}
	if (!pll_ready) {
		ret = -ETIMEDOUT;
		report(R_FAIL, "afe.ppg", "PLL lock timeout (STATUS_CGB=0x%02X)", v);
		goto shutdown;
	}

	/* Disable VCSEL safety block: both Click and pod drive standard SFH 7074 LEDs (VCSELA open).
	 * Modulator 1 preset matches ams OSRAM / MIKROE-6851 SFH 7074 config (DS001077 Tables 54-56):
	 *   PPGMOD1_CFG1 = 0xA7 (en=1, dsm_ampl=1, cint=8 pF)
	 *   PPGMOD1_CFG2 = 0x64 (ios_fs=64 uA, iref_scale=0.625 per Table 55 recommendation)
	 *   PPGMOD1_CFG3 = 0x07 (iref=8 uA)
	 */
	ret = afe_reg_wr(AS7058_REG_REF_CFG1, 0x1FU);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_INT_CFG, int_cfg); /* Click: int_inv=1; Pod: 0 */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_VCSEL_PASS, AS7058_VCSEL_UNLOCK);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_VCSEL_CFG, 0xC0U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_VCSEL_MODE, 0x00U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPGMOD1_CFG1, 0xA7U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPGMOD1_CFG2, 0x64U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPGMOD1_CFG3, 0x07U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_LED_IRNG1, 0x00U);  /* 25 mA range (LED1..LED4) */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PDSEL_CFG, 0x00U);  /* PDREF = PPG VCM */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG1_PDSEL1, pdsel);/* PD2 (Click) or PD1|PD2 (pod) */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_SINC_A, 0x02U); /* decimation 64 */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_SINC_B, 0x03U); /* 5th-order CIC filter */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_LED_INIT, 20U); /* 20 us LED settle */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_FREQL, 0xF3U);  /* 499 -> 64 Hz */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_FREQH, 0x01U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG1_SUB_EN, 0x01U);/* sub1 on MOD1 */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_MODE1, 0x00U);  /* single sample */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_SAMPLE_NUM, (uint8_t)AS7058_CLICK_PPG_N);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_FIFO_THRESH, 0x00U);/* IRQ on >= 1 sample */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_IRQ_ENABLE, 0x00U); /* armed only on cyc 1 LED-ON */
	if (ret != 0) {
		report(R_FAIL, "afe.ppg", "PPG register config failed (%d)", ret);
		goto shutdown;
	}

	for (int cyc = 1; cyc <= n_cycles; cyc++) {
		char off_tag[24];
		char on_tag[24];

		/* Phase 1: LED OFF baseline (same target, LED_SUB1=0x00). */
		ret = afe_ppg_capture_phase(0x00U, AS7058_REG_LED1_ICTRL, 0x00U, guard_vbus,
					    false, &off_p);
		if (ret != 0) {
			if (guard_vbus && (!afe_vled_on || ret == -ECANCELED)) {
				vbus_aborted = true;
				goto shutdown;
			}
			report(R_FAIL, "afe.ppg",
			       "cycle %d/%d LED-OFF capture failed (%d): got=%u/%u stop=%d st_led=0x%02X(rd=%d) st_seq=0x%02X(rd=%d)",
			       cyc, n_cycles, ret, off_p.got, AS7058_CLICK_PPG_N,
			       off_p.stop_ret, off_p.st_led, off_p.st_led_ret,
			       off_p.st_seq, off_p.st_seq_ret);
			goto shutdown;
		}

		/* Phase 2: LED ON (Green LED1 ~9.8 mA, LED_SUB1=0x01).
		 * Arm FIFO threshold IRQ on Cycle 1 to verify active AFE_INT (P1.06) toggle.
		 */
		bool do_irq = (cyc == 1);

		if (do_irq) {
			ret = afe_reg_wr(AS7058_REG_IRQ_ENABLE, AS7058_IRQ_FIFO_THRESH);
			if (ret != 0) {
				report(R_FAIL, "afe.ppg", "IRQ_ENABLE write failed (%d)", ret);
				goto shutdown;
			}
		}
		ret = afe_ppg_capture_phase(0x01U, AS7058_REG_LED1_ICTRL, 0x64U, guard_vbus,
					    do_irq, &on_p);
		if (do_irq && ret == 0) {
			irq_checked = on_p.irq_checked;
			irq_idle_before = on_p.irq_idle_before;
			irq_active_seen = on_p.irq_active_seen;
			irq_idle_after = on_p.irq_idle_after;
			ret = afe_reg_wr(AS7058_REG_IRQ_ENABLE, 0x00U);
		}
		if (ret != 0) {
			if (guard_vbus && (!afe_vled_on || ret == -ECANCELED)) {
				vbus_aborted = true;
				goto shutdown;
			}
			report(R_FAIL, "afe.ppg",
			       "cycle %d/%d LED-ON capture failed (%d): got=%u/%u stop=%d st_led=0x%02X(rd=%d) st_seq=0x%02X(rd=%d)",
			       cyc, n_cycles, ret, on_p.got, AS7058_CLICK_PPG_N,
			       on_p.stop_ret, on_p.st_led, on_p.st_led_ret,
			       on_p.st_seq, on_p.st_seq_ret);
			goto shutdown;
		}

		uint32_t on_p2p = on_p.smax - on_p.smin;
		int64_t opt_delta = (int64_t)on_p.smean - (int64_t)off_p.smean;
		bool range_ok = (on_p.smin > 0U) && (on_p.smax < 0xFFFFFU) &&
				(off_p.smax < 0xFFFFFU);
		bool non_flat = (on_p2p > 0U);
		bool delta_ok = !require_delta ||
				(opt_delta >= (int64_t)AS7058_CLICK_MIN_OPTICAL_DELTA);
		bool status_ok = !off_p.overflow && !on_p.overflow &&
				 !off_p.bad_marker && !on_p.bad_marker &&
				 (on_p.st_led == 0U) &&
				 ((off_p.st_seq & 0x01U) == 0U) &&
				 ((on_p.st_seq & 0x01U) == 0U);
		bool cyc_ok = status_ok && range_ok && non_flat && delta_ok;

		if (cycles_done == 0) {
			min_delta = opt_delta;
			max_delta = opt_delta;
			min_p2p = on_p2p;
		} else {
			if (opt_delta < min_delta) min_delta = opt_delta;
			if (opt_delta > max_delta) max_delta = opt_delta;
			if (on_p2p < min_p2p) min_p2p = on_p2p;
		}
		worst_lowvds |= on_p.st_led;
		any_overflow = any_overflow || off_p.overflow || on_p.overflow;
		any_bad_marker = any_bad_marker || off_p.bad_marker || on_p.bad_marker;
		any_flatline = any_flatline || !non_flat;
		any_no_delta = any_no_delta || !delta_ok;
		last_off_mean = off_p.smean;
		last_on_mean = on_p.smean;
		all_cycles_ok = all_cycles_ok && cyc_ok;
		cycles_done++;

		report(R_NOTE, "afe.ppg.cycle",
		       "cycle %d/%d: off=%u on=%u delta=%d p2p=%u lowvds=0x%02X (%s)",
		       cyc, n_cycles, off_p.smean, on_p.smean, (int)opt_delta, on_p2p,
		       on_p.st_led, cyc_ok ? "ok" : "FAIL");
		snprintk(off_tag, sizeof(off_tag), "afe.ppg_off.c%d", cyc);
		snprintk(on_tag, sizeof(on_tag), "afe.ppg_on.c%d", cyc);
		afe_ppg_log_samples(off_tag, off_p.samples, off_p.got);
		afe_ppg_log_samples(on_tag, on_p.samples, on_p.got);
	}

#if IS_ENABLED(CONFIG_BAND_TARGET_KITS) && IS_ENABLED(CONFIG_BAND_CLICK_MULTI_LED)
	/* Multi-wavelength SFH 7074 verification on MIKROE-6851 Click v102:
	 *   - Green LED1 (0x46, SUB1=1) -> AS7058 PD3 (0x04 = SFH 7074 PD2 green IR-cut)
	 *   - Red   LED2 (0x47, SUB1=2) -> AS7058 PD5 (0x10 = SFH 7074 PD3 broadband)
	 *   - IR    LED3 (0x48, SUB1=3) -> AS7058 PD5 (0x10 = SFH 7074 PD3 broadband)
	 */
	{
		static const struct {
			const char *item;
			const char *desc;
			uint8_t led_sel;
			uint8_t ictrl_reg;
			uint8_t pdsel;
		} multi_ch[3] = {
			{"afe.ppg_g2", "Click Green LED1->PD3 (SFH7074 PD2)", 0x01U,
			 AS7058_REG_LED1_ICTRL, AS7058_PDSEL_CLICK_G2},
			{"afe.ppg_red", "Click Red LED2->PD5 (SFH7074 PD3)", 0x02U,
			 AS7058_REG_LED2_ICTRL, AS7058_PDSEL_CLICK_BB},
			{"afe.ppg_ir", "Click IR LED3->PD5 (SFH7074 PD3)", 0x03U,
			 AS7058_REG_LED3_ICTRL, AS7058_PDSEL_CLICK_BB},
		};

		/* Clear Green LED1 current before switching channels. */
		(void)afe_reg_wr(AS7058_REG_LED1_ICTRL, 0x00U);

		for (size_t m = 0; m < ARRAY_SIZE(multi_ch); m++) {
			ret = afe_reg_wr(AS7058_REG_PPG1_PDSEL1, multi_ch[m].pdsel);
			if (ret == 0) {
				ret = afe_ppg_capture_phase(0x00U, multi_ch[m].ictrl_reg, 0x00U,
							    guard_vbus, false, &off_p);
			}
			if (ret == 0) {
				ret = afe_ppg_capture_phase(multi_ch[m].led_sel,
							    multi_ch[m].ictrl_reg, 0x64U,
							    guard_vbus, false, &on_p);
			}
			(void)afe_reg_wr(multi_ch[m].ictrl_reg, 0x00U);
			if (ret != 0) {
				report(R_FAIL, multi_ch[m].item,
				       "%s capture failed (%d)", multi_ch[m].desc, ret);
				goto shutdown;
			}
			uint32_t on_p2p = on_p.smax - on_p.smin;
			int64_t opt_delta = (int64_t)on_p.smean - (int64_t)off_p.smean;
			bool range_ok = (on_p.smin > 0U) && (on_p.smax < 0xFFFFFU) &&
					(off_p.smax < 0xFFFFFU);
			bool non_flat = (on_p2p > 0U);
			bool delta_ok = (opt_delta >= (int64_t)AS7058_CLICK_MIN_OPTICAL_DELTA);
			bool status_ok = !off_p.overflow && !on_p.overflow &&
					 !off_p.bad_marker && !on_p.bad_marker &&
					 (on_p.st_led == 0U) &&
					 ((off_p.st_seq & 0x01U) == 0U) &&
					 ((on_p.st_seq & 0x01U) == 0U);

			multi_res[m].item = multi_ch[m].item;
			multi_res[m].desc = multi_ch[m].desc;
			multi_res[m].ran = true;
			multi_res[m].ok = status_ok && range_ok && non_flat && delta_ok;
			multi_res[m].off_mean = off_p.smean;
			multi_res[m].on_mean = on_p.smean;
			multi_res[m].delta = opt_delta;
			multi_res[m].p2p = on_p2p;
			multi_res[m].st_led = on_p.st_led;
			multi_res[m].overflow = off_p.overflow || on_p.overflow;
			multi_res[m].bad_marker = off_p.bad_marker || on_p.bad_marker;
			multi_res[m].flatline = !non_flat;
			multi_res[m].no_delta = !delta_ok;
		}
	}
#endif

	/* Always shut down cleanly and check return values BEFORE declaring PASS! */
shutdown:
	if (vbus_aborted) {
		return ret; /* band_afe_vbus_guard() already cut +1V8A/+VLED and reported */
	}

	if (need_shutdown) {
		int r1 = afe_seq_stop();
		int r2 = afe_reg_wr(AS7058_REG_PWR_ISO, 0x1EU);
		int r3 = afe_reg_wr(AS7058_REG_PWR_ON, 0x01U);

		if (r1 != 0) {
			shut_ret = r1;
		} else if (r2 != 0) {
			shut_ret = r2;
		} else if (r3 != 0) {
			shut_ret = r3;
		}
	}

	if (ret != 0) {
		if (shut_ret != 0) {
			report(R_FAIL, "afe.ppg_shutdown", "AS7058A shutdown write failed (%d)",
			       shut_ret);
		}
		return 0;
	}

	if (shut_ret != 0) {
		report(R_FAIL, "afe.ppg", "AS7058A shutdown write failed (%d) after capture",
		       shut_ret);
		return 0;
	}

	report(all_cycles_ok ? R_PASS : R_FAIL, "afe.ppg",
	       "%s 64 Hz (%d cycles x 32 smp): last off=%u on=%u delta=[%d..%d] min_p2p=%u lowvds=0x%02X%s%s%s%s",
	       IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? "Click I2C LED1->PD2" : "Pod SPI LED1->PD1+PD2",
	       cycles_done, last_off_mean, last_on_mean, (int)min_delta, (int)max_delta, min_p2p,
	       worst_lowvds, any_overflow ? " OVERFLOW" : "", any_bad_marker ? " BAD_MARKER" : "",
	       any_flatline ? " FLATLINE" : "", any_no_delta ? " NO_OPTICAL_DELTA" : "");

#if IS_ENABLED(CONFIG_BAND_TARGET_KITS) && IS_ENABLED(CONFIG_BAND_CLICK_MULTI_LED)
	for (size_t m = 0; m < ARRAY_SIZE(multi_res); m++) {
		if (!multi_res[m].ran) {
			continue;
		}
		report(multi_res[m].ok ? R_PASS : R_FAIL, multi_res[m].item,
		       "%s 64 Hz: off=%u on=%u delta=%d p2p=%u lowvds=0x%02X%s%s%s%s",
		       multi_res[m].desc, multi_res[m].off_mean, multi_res[m].on_mean,
		       (int)multi_res[m].delta, multi_res[m].p2p, multi_res[m].st_led,
		       multi_res[m].overflow ? " OVERFLOW" : "",
		       multi_res[m].bad_marker ? " BAD_MARKER" : "",
		       multi_res[m].flatline ? " FLATLINE" : "",
		       multi_res[m].no_delta ? " NO_OPTICAL_DELTA" : "");
	}
#endif

	if (irq_checked) {
		bool irq_ok = (irq_idle_before == 0 && irq_active_seen == 1 &&
			       irq_idle_after == 0);

		if (irq_ok) {
			report(R_PASS, "afe.int",
			       "AFE_INT (P1.06) active toggle 0->1->0 (FIFO threshold IRQ, int_inv=%u)",
			       IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? 1U : 0U);
		} else if (IS_ENABLED(CONFIG_BAND_TARGET_KITS)) {
			report(R_NOTE, "afe.int",
			       "AFE_INT (P1.06) no toggle (idle=%d active=%d clear=%d; wire Click INT <-> DK P1.06 to verify IRQ)",
			       irq_idle_before, irq_active_seen, irq_idle_after);
		} else {
			report(R_FAIL, "afe.int",
			       "AFE_INT (P1.06) toggle failed (idle=%d active=%d clear=%d)",
			       irq_idle_before, irq_active_seen, irq_idle_after);
		}
		if (irq_reported_out != NULL) {
			*irq_reported_out = true;
		}
	}
	return 0;
}

#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && IS_ENABLED(CONFIG_BAND_GATE6_STRESS_TEST)
/* opt-in Gate 6.2 coincident LED1 + DA7280 LRA DRO
 * stress pulse while +VLED is active on battery, polling band_afe_vbus_guard().
 */
static int afe_gate6_coincident_stress(void)
{
	uint8_t v = 0;
	uint8_t st_led = 0xFF;
	int ret;
	int hret;

	ret = band_afe_vbus_guard();
	if (ret != 0) {
		return ret;
	}

	ret = afe_reg_wr(AS7058_REG_PWR_ON, 0x07U);
	for (int i = 0; ret == 0 && i < 20; i++) {
		int gret = band_afe_vbus_guard();

		if (gret != 0) {
			return gret;
		}
		if (afe_reg_rd(AS7058_REG_PWR_STAT, &v) == 0 && (v & 0x07U) == 0x07U) {
			break;
		}
		k_msleep(1);
	}
	if (ret == 0 && (v & 0x07U) != 0x07U) {
		ret = -ETIMEDOUT;
	}
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PWR_ISO, 0x18U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_CLK_CFG, 0x07U);
	v = 0;
	for (int i = 0; ret == 0 && i < 20; i++) {
		int gret = band_afe_vbus_guard();

		if (gret != 0) {
			return gret;
		}
		if (afe_reg_rd(AS7058_REG_STATUS_CGB, &v) == 0 && (v & 0x03U) == 0x03U) {
			break;
		}
		k_msleep(1);
	}
	if (ret == 0 && (v & 0x03U) != 0x03U) {
		ret = -ETIMEDOUT;
	}
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_REF_CFG1, 0x1FU);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_VCSEL_PASS, AS7058_VCSEL_UNLOCK);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_VCSEL_CFG, 0xC0U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_VCSEL_MODE, 0x00U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPGMOD1_CFG1, 0xA7U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPGMOD1_CFG2, 0x64U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPGMOD1_CFG3, 0x07U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_LED_IRNG1, 0x00U); /* 25 mA range */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_LED1_ICTRL, 0xFFU);/* 25 mA peak pulse */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_LED_SUB1, 0x01U);  /* LED1 Green */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG1_PDSEL1, AS7058_PDSEL_POD_G);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_FREQL, 0xF3U); /* 64 Hz */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG_FREQH, 0x01U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_PPG1_SUB_EN, 0x01U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_SAMPLE_NUM, 0x00U);/* continuous during pulse */
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_FIFO_CTRL, 0x80U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_FIFO_CTRL, 0x00U);
	if (ret == 0) ret = afe_reg_wr(AS7058_REG_SEQ_START, AS7058_SEQ_START_BIT);
	if (ret != 0) {
		(void)afe_seq_stop();
		(void)afe_reg_wr(AS7058_REG_PWR_ISO, 0x1EU);
		(void)afe_reg_wr(AS7058_REG_PWR_ON, 0x01U);
		report(R_FAIL, "gate6.stress", "AS7058A stress setup failed (%d)", ret);
		return 0;
	}

	/* Concurrent DA7280 LRA DRO pulse while LED1 runs on +VLED (explicitly bypasses interlock). */
	hret = band_haptic_dro_pulse(0x60U, CONFIG_BAND_LRA_PULSE_MS, true);
	if (!afe_vled_on || hret == -ECANCELED) {
		return hret; /* VBUS guard cut rails during pulse; DA7280 already stopped */
	}

	{
		int r1 = afe_seq_stop();
		int r2 = afe_reg_rd(AS7058_REG_STATUS_LED, &st_led);
		int r3 = afe_reg_wr(AS7058_REG_PWR_ISO, 0x1EU);
		int r4 = afe_reg_wr(AS7058_REG_PWR_ON, 0x01U);

		if (hret != 0 || r1 != 0 || r2 != 0 || r3 != 0 || r4 != 0 || st_led != 0U) {
			report(R_FAIL, "gate6.stress",
			       "coincident LED1+LRA failed (hret=%d stop=%d st_led=0x%02X shut=%d/%d)",
			       hret, r1, st_led, r3, r4);
		} else {
			report(R_PASS, "gate6.stress",
			       "coincident LED1 (25 mA) + DA7280 DRO (%d Hz, %d mV, %d mA, %d ms) OK, IDLE (0x00) confirmed",
			       CONFIG_BAND_LRA_FREQ_HZ, CONFIG_BAND_LRA_NOMMAX_MV,
			       CONFIG_BAND_LRA_IMAX_MA, CONFIG_BAND_LRA_PULSE_MS);
		}
	}
	return 0;
}
#endif

static void test_afe(void)
{
	uint8_t v = 0;
	int ret = -EIO;
	bool want_vled;

	if (afe_suspended) {
		report(R_SKIP, "afe.*",
		       "sensor sequencing suspended (see gpio.vled_en/avdd_en): nothing switched");
		return;
	}

#if IS_ENABLED(CONFIG_BAND_TARGET_KITS)
	if (!i2c_is_ready_dt(&afe_click_i2c)) {
		report(R_FAIL, "afe.i2c", "TWIM22 controller not ready (MIKROE-6851 Click)");
		return;
	}
#else
	if (!spi_is_ready_dt(&afe_spi)) {
		report(R_FAIL, "afe.spi", "SPIM22 controller not ready");
		return;
	}
#endif

#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	/* Hard VBUS safety inhibit for TPS61299 4.5 V boost: re-read VBUSINSTATUS
	 * immediately before asserting VLED_EN so a charger plugged in after
	 * test_pmic() cannot cause VSYS > 4.5 V while the boost is active.
	 */
	if (pmic_ok && vbus_known && !vbus_present) {
		uint8_t vbus_now = 0;
		int vret = pmic_rd(NPM_VBUS_BASE, NPM_VBUS_STATUS, &vbus_now);

		if (vret != 0) {
			vbus_known = false;
			report(R_FAIL, "afe.vbus",
			       "VBUS re-read failed (%d) before AFE power-up: VLED_EN inhibited",
			       vret);
		} else if ((vbus_now & 0x01) != 0U) {
			vbus_present = true;
		}
	}
#endif
	want_vled = !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && vbus_known && !vbus_present;
	if (!IS_ENABLED(CONFIG_BAND_TARGET_KITS) && !want_vled) {
		/* DS001077 Table 4 forbids V_VCSELS < V_AVDD: when VBUS inhibits the
		 * TPS61299 (+VLED = 0 V), keep AVDD_EN off too and defer AS7058A test to battery.
		 * emit R_SKIP so VBUS-inhibited runs never false-pass.
		 */
		report(R_NOTE, "afe.vled_inhibit",
		       "AVDD_EN & VLED_EN held low: VBUS %s (TPS61299 inhibited on USB; DS001077 requires VCSELS >= VAVDD)",
		       vbus_known ? "present" : "status unknown");
		report(R_SKIP, "afe.*",
		       "AS7058A checks skipped on %s (run on battery to verify optical AFE)",
		       vbus_known ? "VBUS present" : "VBUS status unknown");
		return;
	}

	ret = afe_power(true, want_vled);
	if (ret != 0) {
		/* if VBUS appeared or became unreadable during the 1 ms AVDD->VLED
		 * window, afe_power() already dropped AVDD and reported afe.vbus[_abort]+SKIP.
		 */
		if (ret == -ECANCELED || (want_vled && !vbus_known)) {
			return;
		}
		report(R_FAIL, "afe.power", "power-up failed (%d)%s", ret,
		       afe_suspended ? ": rail shutdown unconfirmed, sequencing suspended"
				     : ": both rails off");
		report(R_SKIP, "afe.*", "AS7058A checks skipped: supplies not up");
		return;
	}
	if (want_vled) {
		report(R_PASS, "afe.power",
		       "AVDD_EN (P0.02) high, +1 ms (tST_VCSELS), VBUS re-checked, then VLED_EN (P0.04) high");
	} else {
		report(R_NOTE, "afe.power", "AVDD_EN (P0.02) high (kits Click I2C 0x55; no TPS61299)");
	}

	bool afe_id_ok = false;
	bool afe_irq_reported = false;

	/* Gate 6 runtime VBUS-insertion guard: check VBUS while +VLED is already running. */
	if (want_vled && band_afe_vbus_guard() != 0) {
		return;
	}

	for (int i = 0; i < 10; i++) {
		if (want_vled && band_afe_vbus_guard() != 0) {
			return;
		}
		ret = afe_reg_rd(AS7058_REG_SILICON_ID, &v);
		if (ret == 0 && v == AS7058_SILICON_ID) {
			break;
		}
		k_msleep(10);
	}
	if (ret != 0) {
		report(R_FAIL, "afe.id", "AS7058A %s transfer failed (%d)",
		       IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? "I2C" : "SPI", ret);
	} else if (v == AS7058_SILICON_ID) {
		afe_id_ok = true;
		report(R_PASS, "afe.id", "AS7058A (%s): SILICON_ID 0x%02X",
		       IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? "I2C 0x55 Click" : "SPIM22 Figs.59-60",
		       v);
	} else {
		report(R_FAIL, "afe.id", "SILICON_ID 0x%02X, want 0x%02X", v, AS7058_SILICON_ID);
	}

#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS)
	/* if Figs. 59-60 read failed, run ONE read-only prose-order
	 * diagnostic probe and keep all SPI writes strictly blocked.
	 */
	if (!afe_id_ok) {
		if (want_vled && band_afe_vbus_guard() != 0) {
			return;
		}
		afe_spi_diag_prose_probe();
	}
#endif

	if (afe_id_ok) {
		if (want_vled && band_afe_vbus_guard() != 0) {
			return;
		}
		if (afe_reg_rd(AS7058_REG_PRODUCT_ID, &v) == 0) {
			report(R_NOTE, "afe.part_id", "PRODUCT_ID 0x%02X, otp_part_id %u", v,
			       (v >> 1) & 0x1F);
		}
		if (afe_ppg_burst(want_vled, &afe_irq_reported) != 0) {
			return; /* VBUS guard already executed DS001077 shutdown + R_SKIP */
		}
#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && IS_ENABLED(CONFIG_BAND_GATE6_STRESS_TEST)
		if (want_vled && afe_gate6_coincident_stress() != 0) {
			return;
		}
#endif
	}

#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS)
	/* Optional Gate 6 bench hold window: keep +VLED active while polling VBUS every 1 ms. */
	for (int elapsed = 0; want_vled && elapsed < CONFIG_BAND_GATE6_VBUS_HOLD_MS; elapsed++) {
		if (band_afe_vbus_guard() != 0) {
			return;
		}
		k_msleep(1);
	}
#endif
	if (!afe_irq_reported) {
		report(R_NOTE, "afe.int", "AFE_INT (P1.06) reads %d with AS7058A idle",
		       gpio_pin_get_dt(&afe_int));
	}

	ret = afe_power(false, want_vled);
	if (ret != 0) {
		report(R_FAIL, "afe.power_off", "power-down failed (%d): %s", ret,
		       afe_suspended ? "VLED_EN NOT confirmed off, AVDD left on, suspended"
				     : "VLED_EN off, AVDD_EN did not take write");
	}
}
#endif /* !CONFIG_BAND_KITS_BUS_A_ONLY */

#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
/* ---------------------------------- 6. W25N02JWZEIF (+VSTORE, SPIM00) */

static int flash_xfer(uint8_t *tx, uint8_t *rx, size_t len)
{
	const struct spi_buf txb = {.buf = tx, .len = len};
	const struct spi_buf rxb = {.buf = rx, .len = len};
	const struct spi_buf_set txs = {.buffers = &txb, .count = 1};
	const struct spi_buf_set rxs = {.buffers = &rxb, .count = 1};

	return spi_transceive_dt(&flash_spi, &txs, (rx != NULL) ? &rxs : NULL);
}

/* Power-gate +VSTORE (nPM1300 LDSW2) ON, verify W25N02JW JEDEC ID (9Fh + 1
 * dummy byte -> EF BF 22; rejects half-capacity W25N01JW EF BC 21 on pod), then
 * power-gate +VSTORE back OFF and confirm off.
 */
static void test_flash(void)
{
	uint8_t tx[5] = {FLASH_CMD_READ_ID, 0, 0, 0, 0};
	uint8_t rx[5] = {0};
	bool gated = !IS_ENABLED(CONFIG_BAND_TARGET_KITS);
	int ret;

	if (gated) {
		if (!ldsw2_ok) {
			flash_bus_isolate();
			report(R_SKIP, "flash.*",
			       "+VSTORE (LDSW2) not verified as off load switch: skipped");
			return;
		}
		/* Keep P2.05 (CSN) and SPIM00 pins isolated while +VSTORE ramps up. */
		flash_bus_isolate();
		ret = vstore_rail_set(true);
		vstore_start_status = vstore_status;
		if (ret != 0) {
			(void)vstore_rail_set(false);
			report(R_FAIL, "flash.power",
			       "+VSTORE start failed (%d): status 0x%02X (want 0x04 switch; 0x08 LDO); roll-back 0x%02X",
			       ret, vstore_start_status, vstore_status);
			report(R_SKIP, "flash.id", "W25N02JW probe skipped: +VSTORE not up");
			return;
		}
		report(R_PASS, "flash.power", "+VSTORE (LDSW2) on as load switch, confirmed");
		k_msleep(5); /* W25N02JW tVSL power-on settle with SPI pins still Hi-Z */
	}

	ret = flash_bus_activate();
	if (ret != 0 || !spi_is_ready_dt(&flash_spi)) {
		if (gated) {
			flash_bus_isolate();
			(void)vstore_rail_set(false);
		}
		report(R_FAIL, "flash.id", "SPIM00 controller activation failed (%d)", ret);
		return;
	}

	ret = flash_xfer(tx, rx, sizeof(tx));
	if (ret != 0) {
		report(R_FAIL, "flash.id", "SPI transfer failed (%d)", ret);
	} else if (rx[2] == W25N_ID_MFR && rx[3] == W25N02JW_ID_TYPE &&
		   rx[4] == W25N02JW_ID_CAP) {
		report(IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? R_NOTE : R_PASS, "flash.id",
		       "W25N02JW: EF BF 22 (256 MB 1.8 V SLC NAND)");
	} else if (rx[2] == W25N01JW_ID_MFR && rx[3] == W25N01JW_ID_TYPE &&
		   rx[4] == W25N01JW_ID_CAP) {
		report(IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? R_NOTE : R_FAIL, "flash.id",
		       "EF BC 21 is W25N01JW (128 MB half-capacity): wrong density, want W25N02JW (EF BF 22)");
	} else if (rx[1] == 0xEF && (rx[2] == 0x60 || rx[2] == 0x80) && rx[3] == 0x19) {
		report(R_FAIL, "flash.id", "EF %02X 19 is W25Q256JW (NOR): wrong part, want W25N02JW",
		       rx[2]);
	} else if (rx[2] == 0xEF && rx[3] == 0xBE && rx[4] == 0x21) {
		report(R_FAIL, "flash.id", "EF BE 21 is W25N01KW: wrong part, want W25N02JW (EF BF 22)");
	} else if (rx[1] == 0xC2 && rx[2] == 0x28 && rx[3] == 0x17) {
		report(IS_ENABLED(CONFIG_BAND_TARGET_KITS) ? R_NOTE : R_FAIL, "flash.id", "%s",
		       IS_ENABLED(CONFIG_BAND_TARGET_KITS)
			       ? "C2 28 17: DK on-board MX25R64"
			       : "C2 28 17 is MX25R64: wrong part, want W25N02JW");
	} else if ((rx[1] | rx[2] | rx[3] | rx[4]) == 0x00 ||
		   (rx[1] & rx[2] & rx[3] & rx[4]) == 0xFF) {
		report(IS_ENABLED(CONFIG_BAND_FLASH_FITTED) ? R_FAIL : R_NOTE, "flash.id",
		       "%s (reads %02X %02X %02X %02X)",
		       IS_ENABLED(CONFIG_BAND_FLASH_FITTED)
			       ? "no answer from U6 (W25N02JW), which this build expects"
			       : "not fitted",
		       rx[1], rx[2], rx[3], rx[4]);
	} else {
		report(R_FAIL, "flash.id", "unknown ID %02X %02X %02X %02X (want xx EF BF 22)",
		       rx[1], rx[2], rx[3], rx[4]);
	}

	if (gated) {
		/* Isolate P2.05 (CSN) & SPIM00 BEFORE removing +VSTORE (zero back-powering). */
		flash_bus_isolate();
		ret = vstore_rail_set(false);
		if (ret != 0) {
			report(R_FAIL, "flash.power_off",
			       "+VSTORE (LDSW2) NOT confirmed off (%d, status 0x%02X)", ret,
			       vstore_status);
		} else {
			report(R_PASS, "flash.power_off", "+VSTORE (LDSW2) confirmed off (0 uA idle)");
		}
	}
}
#endif /* !CONFIG_BAND_KITS_CLICK_ONLY */

#ifdef BAND_HOST_TEST
void band_selftest_host_reset(void)
{
	afe_suspended = false;
	afe_avdd_on = false;
	afe_vled_on = false;
#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	vstore_status = 0U;
	vstore_start_status = 0U;
#endif
}

void band_selftest_host_counts(int *pass, int *fail, int *note, int *skip)
{
	if (pass) *pass = counts[R_PASS];
	if (fail) *fail = counts[R_FAIL];
	if (note) *note = counts[R_NOTE];
	if (skip) *skip = counts[R_SKIP];
}

void band_selftest_host_set_interlock(bool vbus_k, bool vbus_p, bool vled_on)
{
	vbus_known = vbus_k;
	vbus_present = vbus_p;
	afe_vled_on = vled_on;
}
#endif

#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY) &&             \
	IS_ENABLED(CONFIG_BAND_GATE5_ENTER_SHIP_MODE)
/* Gate 5.4: check VBUS-absent & rails-off preconditions before triggering
 * nPM1300 SHIP TASKENTERSHIPMODE (0x0B:0x02 = 1, PS v1.3 pp. 121-123).
 */
static bool ship_mode_prepare(void)
{
	uint8_t vbus_now = 0;
	int ret;

	if (!pmic_ok || afe_avdd_on || afe_vled_on || (vstore_status != 0U)) {
		report(R_FAIL, "pmic.ship_mode",
		       "precondition failed (pmic_ok=%d avdd=%d vled=%d vstore=0x%02X): ship mode aborted",
		       pmic_ok ? 1 : 0, afe_avdd_on ? 1 : 0, afe_vled_on ? 1 : 0, vstore_status);
		return false;
	}
	ret = pmic_rd(NPM_VBUS_BASE, NPM_VBUS_STATUS, &vbus_now);
	if (ret != 0) {
		report(R_FAIL, "pmic.ship_mode",
		       "VBUS status unreadable (%d): ship mode aborted", ret);
		return false;
	}
	if ((vbus_now & 0x01U) != 0U) {
		report(R_SKIP, "pmic.ship_mode",
		       "VBUS present: disconnect USB before entering Ship Mode (PS v1.3 p. 121)");
		return false;
	}
	report(R_PASS, "pmic.ship_mode",
	       "VBUS absent & rails off: entering nPM1300 Ship Mode (0x0B:0x02=1; pulse J502.3 SHPHLD or attach VBUS to wake)");
	return true;
}
#endif

/* ------------------------------------------------------------------- run */

int band_selftest_run(void)
{
#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY) &&             \
	IS_ENABLED(CONFIG_BAND_GATE5_ENTER_SHIP_MODE)
	bool enter_ship = false;
#endif
	memset(counts, 0, sizeof(counts));
	pmic_ok = false;
	ldsw2_ok = false;
	vbus_known = false;
	vbus_present = false;
#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	vstore_start_status = 0U;
#endif

	printk("\n==== Health Band %s self-test, board %s ====\n",
	       IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
		       ? "DK Click-only optical"
		       : (IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
				  ? "DK Stage 1 Bus-A"
				  : (IS_ENABLED(CONFIG_BAND_TARGET_KITS)
					     ? "DK Stage 2 full kits"
					     : "pod (Rev D)")),
	       CONFIG_BOARD_TARGET);

	/* Reconcile gated rails first: VLED_EN low -> AVDD_EN low; +VSTORE off. */
	afe_reconcile();
#if !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	if (!IS_ENABLED(CONFIG_BAND_TARGET_KITS)) {
		vstore_reconcile();
	}
	(void)gpio_pin_configure_dt(&acc_int1, GPIO_INPUT);
#endif
#if !IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
	(void)gpio_pin_configure_dt(&afe_int, GPIO_INPUT);
#endif

	test_reset_cause();

#if IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	report(R_NOTE, "kits.mode",
	       "Click-only optical mode: PMIC/charger/Bus A/flash skipped (no nPM1304-EK, no cell)");
	test_afe();
#else
	test_pmic();
	test_charger();

	scan_bus("i2c.bus_a", bus_a, bus_a_req, ARRAY_SIZE(bus_a_req), bus_a_allowed,
		 BUS_A_N_ALLOWED);
	test_accel();
	test_temp();
	test_haptic();

#if IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
	report(R_NOTE, "kits.mode",
	       "Stage 1 Bus-A-only mode (1.8 V): TWIM22 Click skipped (Click required for Stages 0 & 2)");
#else
	test_afe();
#endif
	test_flash();

	report(R_NOTE, "pins.idle", "PMIC_INT (P1.04) %d, ACC_INT1 (P0.03) %d",
	       gpio_pin_get_dt(&pmic_int), gpio_pin_get_dt(&acc_int1));
#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && IS_ENABLED(CONFIG_BAND_GATE5_ENTER_SHIP_MODE)
	enter_ship = ship_mode_prepare();
#endif
#endif

	printk("---- %d pass, %d fail, %d notes, %d skipped\n", counts[R_PASS], counts[R_FAIL],
	       counts[R_NOTE], counts[R_SKIP]);
	printk("SELFTEST RESULT: %s\n", (counts[R_FAIL] == 0 && counts[R_SKIP] == 0) ? "PASS" : "FAIL");

#if !IS_ENABLED(CONFIG_BAND_TARGET_KITS) && !IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY) &&             \
	IS_ENABLED(CONFIG_BAND_GATE5_ENTER_SHIP_MODE)
	if (enter_ship) {
		k_msleep(50); /* Allow UART/RTT logs to flush before +VSYS drops */
		if (pmic_wr(NPM_SHIP_BASE, NPM_SHIP_ENTER, 1U) != 0) {
			report(R_FAIL, "pmic.ship_mode_wr",
			       "TASKENTERSHIPMODE (0x0B:0x02=1) write failed");
		}
	}
#endif

	return counts[R_FAIL] + counts[R_SKIP];
}
