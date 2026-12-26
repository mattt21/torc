/* Host test for Band Rev D src/selftest.c: simulated nPM1300 (BUCK1/2 retired),
 * TPS612994 (+VLED), TPS7A20 (+1V8A), ADXL367, TMP119, DA7280, AS7058A (SPI),
 * and power-gated W25N02JWZEIF (+VSTORE via LDSW2).
 * Built twice by run.sh: default (no charging) and CHARGING, plus kits compile check.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zephyr_stub.h"
#include "selftest.h"

void band_selftest_host_reset(void);
void band_selftest_host_counts(int *pass, int *fail, int *note, int *skip);
void band_selftest_host_set_interlock(bool vbus_k, bool vbus_p, bool vled_on);

const struct device dev_pmic = {"pmic"}, dev_ldsw2 = {"ldsw2"},
		    dev_charger = {"charger"}, dev_accel = {"accel"}, dev_temp = {"temp"},
		    dev_bus = {"bus"}, dev_bus_a = {"bus A"}, dev_bus_click = {"i2c22"},
		    dev_spi_afe = {"spi22"}, dev_spi_flash = {"spi00"};

static struct {
	/* hardware state */
	bool chg_en, vstore_on, vbus_present;
	bool avdd, avdd_is_output, avdd_latch;
	bool vled, vled_is_output, vled_latch;
	bool flash_spi_inited, flash_spi_suspended, flash_cs_driven;
	int temp_mc, vbat_mv, chg_err;
	uint8_t chg_err_sensor;
	bool vbatlow_chg;
	int vbatlow_arm_cmds, vbatlow_clr_cmds;
	bool f_vbatlow_wr, f_vbatlow_sticky;
	bool ship_mode_entered, ship_entered_with_vbus, f_ship_wr;
	uint8_t buck_status, vterm_reg, vterm_warm_reg, iset_msb, dischg_msb, dischg_lsb;
	uint8_t flash_id[3]; /* 3 bytes after 1 dummy byte for W25N02JW */
	uint8_t haptic_rev, haptic_ctl1, haptic_regs[64];
	int haptic_writes, haptic_dro_starts, haptic_dro_on_vbus, haptic_standby_en_writes;
	bool f_haptic_stop_wr;
	uint8_t accel_status, accel_status2, accel_intmap1, accel_pwr_ctl;
	int accel_soft_resets, accel_intmap1_measure_writes, accel_int1_latch;
	bool accel_in_standby, f_accel_reset_wr, f_accel_st2_rd;
	bool f_acc_int1_stuck_low, f_acc_int1_stuck_high;
	bool f_pmic_int_stuck_low, f_pmic_int_stuck_high;
	uint8_t pmic_gpio0_mode;
	bool f_afe_int_unwired, f_afe_int_stuck_high;
	uint8_t afe_id;
	/* AS7058A register/FIFO simulator (shared between Click I2C and Pod SPI Figs. 59-60) */
	uint8_t click_regs[256];
	bool click_vcsel_unlocked, click_vcsel_disabled, click_seq_started;
	bool click_fifo_timeout, click_fifo_overflow;
	bool click_flatline, click_no_optical_delta;
	int click_drop_delta_phase;
	uint8_t click_no_delta_led_mask, click_multi_seen_mask;
	bool f_click_st_led_rd, f_click_st_seq_rd, f_click_seq_stop_wr;
	bool f_click_shut_iso_wr, f_click_shut_pwr_wr;
	uint8_t click_status_led, click_fifo_marker;
	int click_fifo_avail, click_fifo_read_idx, click_phase_starts;
	int click_i2c_reads, click_i2c_writes;
	int afe_spi_writes, afe_spi_bad_frame_writes, afe_spi_prose_diag_reads;
	int afe_spi_fifo_reads;
	uint8_t afe_spi_prose_id;
	/* telemetry / rule violation counters */
	int pmic_reg_ops;
	int chg_enable_cmds, chg_disable_cmds, err_releases, iset_written_while_enabled;
	int afe_reads, flash_reads;
	int vled_asserts, vled_on_while_avdd_off, vled_dropped_while_avdd_on, vled_on_while_vbus;
	int avdd_dischg_ms, vled_drop_before_avdd_dischg, avdd_without_vled_ms, avdd_held_without_vled;
	bool avdd_needs_dischg;
	int npm1304_only_reg_reads;
	int vstore_starts, flash_read_while_vstore_off, flash_backpower_violations;
	bool saw_remove_vbus, saw_vbus_abort, saw_spi_diag;
	bool saw_stage2_banner, saw_afe_int_pass, saw_afe_int_note, saw_acc_int1_pass, saw_pmic_int_pass;
	int total_sleep_ms;
	/* fault injection */
	int f_en_rd, f_en_rd_n;
	int f_ntc_rd, f_dis_rd, f_vbus_rd, f_vbus_rd_at, f_vbus_hotplug_read;
	int vbus_rd_count;
	int f_fetch, f_vbat_ch, f_temp_ch, f_err_ch;
	int f_vstore_clr_wr, f_vstore_clr_sticky, f_vstore_st_rd, f_vstore_st_n;
	int f_avdd_cfg, f_avdd_set, f_vled_cfg, f_vled_set, f_vled_clr;
	bool charger_drv_dead, charger_drv_up, pmic_dead, pmic_bus_dead;
	bool ntc_bypassed, ntc_bypass_sticky;
	bool vstore_cfg_ldo, vstore_status_ldo, softstart_disabled, active_dischg_disabled;
	uint8_t gpisel;
	int vstore_delay_ms, vstore_ms;
	int late_fault, err_ch_reads;
	int accel_state, f_accel_init;
	bool quiet;
} S;

static void sim_reset(void)
{
	memset(&S, 0, sizeof(S));
	S.temp_mc = 25000;
	S.vbat_mv = 3800;
	S.buck_status = 0x00;    /* BUCK1 & BUCK2 both off (U11 TPS62821 supplies +1V8) */
#if IS_ENABLED(CONFIG_BAND_HOST_NPM1304)
	S.vterm_reg = 6;         /* 4.20 V normal on nPM1304 (code 8 would be 4.30 V!) */
	S.vterm_warm_reg = 4;    /* 4.10 V warm on nPM1304 (code 6 would be 4.20 V!) */
	S.iset_msb = 128;        /* 128 * 0.5 mA = 64 mA (1-byte ISET on nPM1304) */
#else
	S.vterm_reg = 8;         /* 4.20 V normal on nPM1300 */
	S.vterm_warm_reg = 6;    /* 4.10 V warm on nPM1300 */
	S.iset_msb = 16;         /* 16 * 4 mA = 64 mA on nPM1300 */
#endif
	S.dischg_msb = 42;       /* 200 mA IBATLIMLOW */
	S.dischg_lsb = 0;
	S.flash_id[0] = 0xEF; S.flash_id[1] = 0xBF; S.flash_id[2] = 0x22;
	S.haptic_rev = 0xBA;
	S.haptic_ctl1 = 0x00;
	S.haptic_regs[0x0A] = 0x21; /* 174 Hz reset default */
	S.haptic_regs[0x0B] = 0x4F;
	S.accel_status = 0x01;   /* DATA_RDY, ERR_USER_REGS clear */
	S.accel_status2 = 0x00;  /* ERR_FUSE_REGS / FUSE_REFRESH clear */
	S.accel_intmap1 = 0x00;  /* INTMAP1_LOWER reset default */
	S.accel_pwr_ctl = 0x00;  /* POWER_CTL reset default (STANDBY) */
	S.accel_int1_latch = 1;  /* Hi-Z bus keeper may float high after reset (ADXL367 p. 60) */
	S.pmic_gpio0_mode = 5U;  /* mfd_npm13xx_init configures GPIO0 = GPOIRQ (5) */
	S.afe_id = 0x92;
	S.click_regs[0xCA] = 64U;   /* AS7058 DS001077 Table 198 reset default: fifo_threshold=64 */
	S.click_regs[0xCB] = 0x04U; /* AS7058 DS001077 Table 199 reset default: sinc_randext_en=1 */
	S.vstore_delay_ms = 4;
	S.flash_spi_suspended = true;
	S.quiet = true;
	band_selftest_host_reset();
}

static void sim_mcu_reset(void)
{
	S.avdd_is_output = false; S.avdd_latch = false; S.avdd = false;
	S.vled_is_output = false; S.vled_latch = false; S.vled = false;
	S.flash_spi_inited = false; S.flash_spi_suspended = true; S.flash_cs_driven = false;
	S.charger_drv_up = false;
	S.accel_state = 0;
	S.accel_in_standby = false;
	S.vstore_on = false; /* regulator-boot-off */
	band_selftest_host_reset();
}

static void flash_pins_check(void)
{
	bool spi_active = S.flash_spi_inited && !S.flash_spi_suspended;
	bool rail_ready = S.vstore_on && (S.vstore_ms >= S.vstore_delay_ms);

	if (!rail_ready && (S.flash_cs_driven || spi_active)) {
		S.flash_backpower_violations++;
	}
}

/* ---- printing */
int printk(const char *fmt, ...)
{
	char line[400];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (strstr(line, "Remove VBUS") || strstr(line, "remove VBUS")) {
		S.saw_remove_vbus = true;
	}
	if (strstr(line, "afe.vbus_abort")) {
		S.saw_vbus_abort = true;
	}
	if (strstr(line, "afe.spi_diag")) {
		S.saw_spi_diag = true;
	}
	if (strstr(line, "DK Stage 2 full kits")) {
		S.saw_stage2_banner = true;
	}
	if (strstr(line, "PASS  afe.int")) {
		S.saw_afe_int_pass = true;
	}
	if (strstr(line, "NOTE  afe.int")) {
		S.saw_afe_int_note = true;
	}
	if (strstr(line, "PASS  accel.int1")) {
		S.saw_acc_int1_pass = true;
	}
	if (strstr(line, "PASS  pmic.int")) {
		S.saw_pmic_int_pass = true;
	}
	if (!S.quiet) {
		fputs(line, stdout);
	}
	return n;
}
int vsnprintk(char *b, size_t n, const char *fmt, va_list ap) { return vsnprintf(b, n, fmt, ap); }
int snprintk(char *b, size_t n, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = vsnprintf(b, n, fmt, ap);
	va_end(ap);
	return r;
}

/* ---- nPM13xx registers */
int mfd_npm13xx_reg_read(const struct device *d, uint8_t base, uint8_t off, uint8_t *v)
{
	(void)d;
	S.pmic_reg_ops++;
	if (S.pmic_bus_dead) return -EIO;
	if (base == 0x02 && off == 0x07) {
		S.vbus_rd_count++;
		if (S.f_vbus_rd || (S.f_vbus_rd_at && S.vbus_rd_count == S.f_vbus_rd_at)) return -EIO;
		if (S.f_vbus_hotplug_read && S.vbus_rd_count >= S.f_vbus_hotplug_read) {
			S.vbus_present = true;
		}
		*v = S.vbus_present ? 0x01 : 0x00;
		return 0;
	}
	if (base == 0x02 && off == 0x08) { S.npm1304_only_reg_reads++; *v = 0xFF; return 0; }
	if (base == 0x08 && off == 0x09) { *v = S.vstore_cfg_ldo ? 0x01 : 0x00; return 0; }
	if (base == 0x08 && off == 0x07) {
		*v = (uint8_t)((S.softstart_disabled ? 0x02U : 0x00U) |
			       (S.active_dischg_disabled ? 0x00U : 0x80U));
		return 0;
	}
	if (base == 0x08 && off == 0x06) { *v = S.gpisel; return 0; }
	if (base == 0x08 && off == 0x04) {
		S.f_vstore_st_n++;
		if (S.f_vstore_st_rd && S.f_vstore_st_n == S.f_vstore_st_rd) return -EIO;
		if (!S.vstore_on) { *v = 0x00; return 0; }
		if (S.vstore_cfg_ldo || S.vstore_status_ldo) { *v = 0x08; return 0; }
		*v = (S.vstore_ms >= S.vstore_delay_ms) ? 0x04 : 0x00;
		return 0;
	}
	/* charger reset values before driver init */
	if (base == 0x03 && (off == 0x0C || off == 0x0D || off == 0x08 || off == 0x09) && !S.charger_drv_up) {
		*v = (off == 0x08) ? 8 : (off == 0x09) ? 0 : 2;
		return 0;
	}
	if (base == 0x03 && off == 0x04) {
		S.f_en_rd_n++;
		if (S.f_en_rd && S.f_en_rd_n == S.f_en_rd) return -EIO;
		*v = S.chg_en ? 1 : 0;
		return 0;
	}
	if (base == 0x03 && off == 0x06) { if (S.f_dis_rd) return -EIO; *v = S.ntc_bypassed ? 0x02 : 0x00; return 0; }
	if (base == 0x03 && off == 0x36) { *v = (uint8_t)S.chg_err; return 0; }
	if (base == 0x03 && off == 0x37) { *v = S.chg_err_sensor; return 0; }
	if (base == 0x03 && off == 0x50) { *v = S.vbatlow_chg ? 1 : 0; return 0; }
	if (base == 0x03 && off == 0x0C) { *v = S.vterm_reg; return 0; }         /* 4.20 V normal */
	if (base == 0x03 && off == 0x0D) { *v = S.vterm_warm_reg; return 0; }    /* 4.10 V warm */
	if (base == 0x03 && off == 0x08) { *v = S.iset_msb; return 0; }          /* 64 mA (16 on 1300, 128 on 1304) */
	if (base == 0x03 && off == 0x09) { *v = 0; return 0; }
	if (base == 0x03 && off == 0x0A) { *v = S.dischg_msb; return 0; }        /* 42 = 200 mA */
	if (base == 0x03 && off == 0x0B) { *v = S.dischg_lsb; return 0; }        /* 0  = 200 mA */
	if (base == 0x04 && off == 0x34) { *v = S.buck_status; return 0; }       /* BUCK1 & BUCK2 off */
	if (base == 0x04 && off == 0x0F) { *v = 0x00; return 0; }
	if (base == 0x04 && off == 0x10) { *v = 0; return 0; }
	if (base == 0x04 && off == 0x15) { *v = 0x00; return 0; }
	if (base == 0x05 && off == 0x0A) { *v = 1; return 0; }                   /* 10 k NTC */
	if (base == 0x06 && off == 0x00) { *v = S.pmic_gpio0_mode; return 0; }   /* GPIOMODE0 */
	*v = 0;
	return 0;
}

int mfd_npm13xx_reg_read_burst(const struct device *d, uint8_t base, uint8_t off, uint8_t *v, size_t n)
{
	(void)d;
	S.pmic_reg_ops++;
	memset(v, 0, n);
	if (S.pmic_bus_dead) return -EIO;
	if (base == 0x00 && off == 0x26) { v[0] = 1; v[1] = 2; return 0; }
	if (base == 0x03 && off == 0x10) {
		static const uint16_t code[4] = {651, 651, 392, 360}; /* +11, +11, +38, +42 C */
		if (S.f_ntc_rd) return -EIO;
		if (!S.charger_drv_up) return 0;
		for (int i = 0; i < 4; i++) { v[2 * i] = code[i] >> 2; v[2 * i + 1] = code[i] & 3; }
	}
	return 0;
}

int mfd_npm13xx_reg_write(const struct device *d, uint8_t base, uint8_t off, uint8_t v)
{
	(void)d;
	S.pmic_reg_ops++;
	if (S.pmic_bus_dead) return -EIO;
	if (base == 0x03 && off == 0x05) { S.chg_disable_cmds++; S.chg_en = false; return 0; }
	if (base == 0x03 && off == 0x04) { S.chg_enable_cmds++; S.chg_en = true; return 0; }
	if (base == 0x03 && off == 0x00) { S.err_releases++; return 0; }
	if (base == 0x03 && off == 0x07) { if ((v & 0x02) && !S.ntc_bypass_sticky) S.ntc_bypassed = false; return 0; }
	if (base == 0x03 && off == 0x50) {
		if (S.f_vbatlow_wr) return -EIO;
		if ((v & 0x01U) != 0U) {
			S.vbatlow_arm_cmds++;
			S.vbatlow_chg = true;
		} else {
			S.vbatlow_clr_cmds++;
			if (!S.f_vbatlow_sticky) {
				S.vbatlow_chg = false;
			}
		}
		return 0;
	}
	if (base == 0x0B && off == 0x02 && (v & 0x01U)) {
		if (S.f_ship_wr) return -EIO;
		S.ship_mode_entered = true;
		if (S.vbus_present) {
			S.ship_entered_with_vbus = true;
		}
		return 0;
	}
	if (base == 0x06 && off == 0x00) { S.pmic_gpio0_mode = v; return 0; }
	if (base == 0x08 && off == 0x02) { S.vstore_starts++; S.vstore_ms = 0; S.vstore_on = true; flash_pins_check(); return 0; }
	if (base == 0x08 && off == 0x03) {
		if (S.f_vstore_clr_sticky) return -EIO;
		if (S.f_vstore_clr_wr && --S.f_vstore_clr_wr == 0) return -EIO;
		S.vstore_on = false;
		flash_pins_check();
		return 0;
	}
	return 0;
}

/* ---- drivers */
bool device_is_ready(const struct device *d)
{
	if (d == &dev_pmic) return !S.pmic_dead;
	if (d == &dev_accel) return S.accel_state == 1;
	if (d == &dev_spi_flash) return S.flash_spi_inited;
	return d != &dev_charger || S.charger_drv_up;
}

int device_init(const struct device *d)
{
	if (d == &dev_spi_flash) {
		if (S.flash_spi_inited) return -EALREADY;
		S.flash_spi_inited = true;
		S.flash_spi_suspended = false;
		flash_pins_check();
		return 0;
	}
	if (d == &dev_accel) {
		if (S.accel_state != 0) return -EALREADY;
		if (S.f_accel_init) { S.accel_state = 2; return -EIO; }
		S.accel_state = 1;
		S.accel_pwr_ctl = 0x02U;
		S.accel_in_standby = false; /* adxl367_probe enters MEASURE mode */
		return 0;
	}
	if (d != &dev_charger) return 0;
	if (S.charger_drv_up) return -EALREADY;
	if (S.charger_drv_dead) return -EIO;
	if (S.chg_en) S.iset_written_while_enabled++;
	S.charger_drv_up = true;
	return 0;
}

int hwinfo_get_reset_cause(uint32_t *c) { *c = 0; return 0; }
int hwinfo_clear_reset_cause(void) { return 0; }
int regulator_get_voltage(const struct device *d, int32_t *uv) { (void)d; *uv = 1800000; return 0; }
int sensor_sample_fetch(const struct device *d)
{
	if (d == &dev_charger && S.f_fetch) return -EIO;
	if (d == &dev_accel && S.accel_in_standby) return -EIO;
	return 0;
}

int sensor_channel_get(const struct device *d, enum sensor_channel c, struct sensor_value *v)
{
	v->val2 = 0;
	if (d == &dev_charger) {
		switch (c) {
		case SENSOR_CHAN_GAUGE_VOLTAGE: if (S.f_vbat_ch) return -EIO; v->val1 = S.vbat_mv; return 0;
		case SENSOR_CHAN_GAUGE_TEMP: if (S.f_temp_ch) return -EIO; v->val1 = S.temp_mc; return 0;
		case SENSOR_CHAN_DIE_TEMP: v->val1 = 30000; return 0;
		case SENSOR_CHAN_NPM13XX_CHARGER_VBUS_STATUS: v->val1 = S.vbus_present ? 1 : 0; return 0;
		case SENSOR_CHAN_NPM13XX_CHARGER_STATUS: v->val1 = 0; return 0;
		case SENSOR_CHAN_NPM13XX_CHARGER_ERROR:
			if (S.f_err_ch) return -EIO;
			v->val1 = S.chg_err;
			if (S.late_fault && ++S.err_ch_reads == S.late_fault) S.chg_err = 0x04;
			return 0;
		default: return -ENOTSUP;
		}
	}
	if (d == &dev_temp) { v->val1 = 25000; return 0; }
	v[0].val1 = 0; v[1].val1 = 0; v[1].val2 = 0; v[2].val1 = 1000; v[2].val2 = 0;
	return 0;
}
int64_t sensor_value_to_milli(const struct sensor_value *v) { return v->val1; }
int32_t sensor_ms2_to_mg(const struct sensor_value *v) { return v->val1; }
int sensor_attr_set(const struct device *d, enum sensor_channel c, enum sensor_attribute a, const struct sensor_value *v)
{
	(void)d; (void)c; (void)a;
	if (v->val1) { S.err_releases++; S.chg_enable_cmds++; S.chg_en = true; }
	else { S.chg_disable_cmds++; S.chg_en = false; }
	return 0;
}

/* ---- buses */
bool i2c_is_ready_dt(const struct i2c_dt_spec *s) { return device_is_ready(s->bus); }

int i2c_read(const struct device *bus, uint8_t *b, uint32_t n, uint16_t addr)
{
	(void)bus;
	memset(b, 0, n);
	if (addr == 0x6B) return S.pmic_bus_dead ? -EIO : 0;
	return (addr == 0x1D || addr == 0x48 || addr == 0x4A) ? 0 : -EIO;
}

/* Shared AS7058A register/FIFO simulator helpers (used by Click I2C 0x55 & Pod SPI Figs. 59-60). */
static void afe_sim_fill_fifo_word(uint8_t b[3], bool is_click)
{
	uint8_t led_sel = S.click_regs[0x50] & 0x07U;
	uint8_t pdsel = S.click_regs[0x5A];
	uint8_t ictrl = 0;
	bool pair_ok = false;

	if (led_sel == 1U) {
		ictrl = S.click_regs[0x46];
		pair_ok = is_click ? (pdsel == 0x02U || pdsel == 0x04U) : (pdsel == 0x03U);
	} else if (led_sel == 2U && is_click) {
		ictrl = S.click_regs[0x47];
		pair_ok = (pdsel == 0x10U);
	} else if (led_sel == 3U && is_click) {
		ictrl = S.click_regs[0x48];
		pair_ok = (pdsel == 0x10U);
	}

	bool led_active = (led_sel != 0U) && (ictrl != 0U) && pair_ok;

	if (is_click && led_active) {
		if (led_sel == 1U && pdsel == 0x02U) S.click_multi_seen_mask |= 0x01U;
		if (led_sel == 1U && pdsel == 0x04U) S.click_multi_seen_mask |= 0x02U;
		if (led_sel == 2U && pdsel == 0x10U) S.click_multi_seen_mask |= 0x04U;
		if (led_sel == 3U && pdsel == 0x10U) S.click_multi_seen_mask |= 0x08U;
	}

	bool dropped_phase = (S.click_drop_delta_phase > 0 &&
			      S.click_phase_starts == S.click_drop_delta_phase);
	bool led_masked = (led_sel != 0U) && ((S.click_no_delta_led_mask & (1U << led_sel)) != 0U);
	bool opt_sig = led_active && !S.click_no_optical_delta && !dropped_phase && !led_masked;
	uint32_t base = opt_sig ? 120000U : 12000U;
	uint32_t ripple = S.click_flatline ? 0U : (uint32_t)((S.click_fifo_read_idx % 8) * (opt_sig ? 1500U : 15U));
	uint32_t adc = base + ripple;

	b[0] = (uint8_t)(((adc & 0x0FU) << 4) | (S.click_fifo_marker & 0x07U));
	b[1] = (uint8_t)((adc >> 4) & 0xFFU);
	b[2] = (uint8_t)((adc >> 12) & 0xFFU);
	if (S.click_fifo_avail > 0) {
		S.click_fifo_avail--;
	}
	S.click_fifo_read_idx++;
}

static int afe_sim_reg_read(uint8_t reg, uint8_t *v)
{
	if (reg == 0x2F) { *v = S.click_regs[0x2D]; return 0; }
	if (reg == 0xEB) { *v = 0x02; return 0; }
	if (reg == 0xEC) { *v = S.afe_id; return 0; }
	if (reg == 0xF1) { *v = ((S.click_regs[0x18] & 0x07U) == 0x07U) ? 0x03 : 0x00; return 0; }
	if (reg == 0xF2) {
		if (S.f_click_st_seq_rd) return -EIO;
		*v = 0x02; /* STATUS_SEQ (seq_end, no seq_error) */
		return 0;
	}
	if (reg == 0xF3) {
		if (S.f_click_st_led_rd) return -EIO;
		*v = S.click_status_led;
		return 0;
	}
	if (reg == 0xFB) { *v = (uint8_t)(S.click_fifo_avail & 0xFF); return 0; }
	if (reg == 0xFC) {
		*v = (uint8_t)(((S.click_fifo_avail >> 8) & 0x03) |
			       (S.click_fifo_overflow ? 0x04 : 0));
		return 0;
	}
	*v = S.click_regs[reg];
	return 0;
}

static int afe_sim_reg_write(uint8_t reg, uint8_t v)
{
	if (reg == 0xF0 && v == 0x00 && S.f_click_seq_stop_wr) {
		return -EIO;
	}
	if (reg == 0x2E && v == 0x1E && S.f_click_shut_iso_wr) {
		return -EIO;
	}
	if (reg == 0x2D && v == 0x01 && S.f_click_shut_pwr_wr) {
		return -EIO;
	}
	S.click_regs[reg] = v;
	if (reg == 0xEF && (v & 0x01U)) {
		S.click_regs[0x32] = 0x00U;
		S.click_regs[0x95] = 0x00U;
		S.click_regs[0xCA] = 64U;
		S.click_regs[0xCB] = 0x04U;
		S.click_fifo_avail = 0;
	}
	if (reg == 0xCB && (v & 0x80U)) {
		S.click_fifo_avail = 0;
	}
	if (reg == 0x40 && v == 0x57) {
		S.click_vcsel_unlocked = true;
	}
	if (reg == 0x42 && v == 0x00 && S.click_vcsel_unlocked &&
	    S.click_regs[0x41] == 0xC0) {
		S.click_vcsel_disabled = true;
	}
	if (reg == 0xF0 && (v & 0x01U)) {
		S.click_seq_started = true;
		S.click_phase_starts++;
		S.click_fifo_read_idx = 0;
		S.click_fifo_avail = S.click_fifo_timeout
					     ? 0
					     : (S.click_regs[0xB1] ? S.click_regs[0xB1] : 32);
	}
	return 0;
}

int i2c_burst_read_dt(const struct i2c_dt_spec *s, uint8_t reg, uint8_t *b, uint32_t n)
{
	memset(b, 0, n);
	if (s->addr == 0x1D && reg == 0x00) { b[0] = 0xAD; b[1] = 0x1D; b[2] = 0xF7; b[3] = 3; }
	if (s->addr == 0x48 && reg == 0x0F) { b[0] = 0x21; b[1] = 0x17; }
	if (s->addr == 0x55 && reg == 0xFD && n == 3) {
		afe_sim_fill_fifo_word(b, true); /* Click SFH 7074 optical pairs (PD2/PD3/PD5) */
	}
	return 0;
}

int i2c_reg_read_byte_dt(const struct i2c_dt_spec *s, uint8_t reg, uint8_t *v)
{
	if (s->addr == 0x4A) {
		if (reg == 0x00) { *v = S.haptic_rev; return 0; }
		if (reg == 0x22) { *v = S.haptic_ctl1; return 0; }
		*v = (reg < sizeof(S.haptic_regs)) ? S.haptic_regs[reg] : 0;
		return 0;
	}
	if (s->addr == 0x55) {
		S.click_i2c_reads++;
		return afe_sim_reg_read(reg, v);
	}
	if (s->addr == 0x1D) {
		if (reg == 0x08) {
			S.accel_status &= (uint8_t)~0x01U; /* ADXL367 p. 27/61: XDATA read clears DATA_READY */
			*v = 0x00U;
			return 0;
		}
		if (reg == 0x2A) {
			*v = S.accel_intmap1;
			return 0;
		}
		if (reg == 0x2D) {
			*v = S.accel_pwr_ctl;
			return 0;
		}
		if (reg == 0x45) {
			if (S.f_accel_st2_rd) return -EIO;
			*v = S.accel_status2;
			return 0;
		}
		*v = S.accel_status; /* 0x0B STATUS (default 0x01 DATA_RDY) */
		return 0;
	}
	*v = 0x01;
	return 0;
}

int i2c_reg_write_byte_dt(const struct i2c_dt_spec *s, uint8_t reg, uint8_t v)
{
	if (s->addr == 0x1D) {
		if (reg == 0x1F && v == 0x52) {
			if (S.f_accel_reset_wr) return -EIO;
			S.accel_soft_resets++;
			S.accel_pwr_ctl = 0x00U;
			S.accel_in_standby = true; /* ADXL367 Table 37: SOFT_RESET enters STANDBY */
			S.accel_intmap1 = 0x00U;
		} else if (reg == 0x2A) {
			if (!S.accel_in_standby) {
				S.accel_intmap1_measure_writes++; /* ADXL367 p. 31 violation */
			}
			S.accel_intmap1 = v;
		} else if (reg == 0x2D) {
			bool was_standby = S.accel_in_standby;

			S.accel_pwr_ctl = v;
			S.accel_in_standby = ((v & 0x03U) == 0U);
			if (was_standby && !S.accel_in_standby) {
				S.accel_status |= 0x01U; /* fresh DATA_READY in MEASURE mode */
			}
		}
		return 0;
	}
	if (s->addr == 0x4A) {
		S.haptic_writes++;
		if (reg < sizeof(S.haptic_regs)) {
			S.haptic_regs[reg] = v;
		}
		if (reg == 0x22) {
			if ((v & 0x08U) != 0U) {
				S.haptic_standby_en_writes++;
			}
			if ((v & 0x07U) == 0U && S.f_haptic_stop_wr) {
				return -EIO;
			}
			S.haptic_ctl1 = v;
			if ((v & 0x07U) == 0x01U) {
				S.haptic_dro_starts++;
				if (S.vbus_present) {
					S.haptic_dro_on_vbus++;
				}
			}
		}
		return 0;
	}
	if (s->addr == 0x55) {
		int r = afe_sim_reg_write(reg, v);
		if (r == 0) {
			S.click_i2c_writes++;
		}
		return r;
	}
	return 0;
}

bool spi_is_ready_dt(const struct spi_dt_spec *s) { return device_is_ready(s->bus); }

int spi_transceive_dt(const struct spi_dt_spec *s, const struct spi_buf_set *tx, const struct spi_buf_set *rx)
{
	const uint8_t *t = tx->buffers[0].buf;
	size_t len = tx->buffers[0].len;
	uint8_t *r = (rx && rx->buffers[0].buf) ? rx->buffers[0].buf : NULL;

	if (s->bus == &dev_spi_afe) {
		/* DS001077 Figs. 59-60 SPI framing:
		 *   Single Write: {reg, 0x00, val} (rx == NULL)
		 *   Single Read:  {reg, 0x80, 0x00} -> r[2]
		 *   FIFO Burst:   {0xFD, 0x80, 0, 0, 0} -> r[2..4]
		 *   Diagnostic prose-order probe (read-only): {0x80, 0xEC, 0x00} -> r[2]
		 */
		if (r == NULL && len == 3 && t[1] == 0x00U) {
			int wret = afe_sim_reg_write(t[0], t[2]);
			if (wret == 0) {
				S.afe_spi_writes++;
			}
			return wret;
		}
		if (r != NULL && len == 3 && t[0] == 0x80U && t[1] == 0xECU) {
			S.afe_spi_prose_diag_reads++;
			r[0] = 0; r[1] = 0; r[2] = S.afe_spi_prose_id;
			return 0;
		}
		if (r != NULL && len == 3 && t[1] == 0x80U) {
			uint8_t val = 0;
			int rret = afe_sim_reg_read(t[0], &val);
			S.afe_reads++;
			r[0] = 0; r[1] = 0x5AU; r[2] = val;
			return rret;
		}
		if (r != NULL && len == 5 && t[0] == 0xFDU && t[1] == 0x80U) {
			S.afe_reads++;
			S.afe_spi_fifo_reads++;
			r[0] = 0; r[1] = 0x5AU;
			afe_sim_fill_fifo_word(&r[2], false); /* Pod MUST set PPG1_PDSEL1 = 0x03 (PD1|PD2) */
			return 0;
		}
		if (r == NULL) {
			S.afe_spi_bad_frame_writes++;
		}
		return -EINVAL;
	}
	/* flash SPIM00 */
	S.flash_reads++;
	if (!S.vstore_on) S.flash_read_while_vstore_off++;
	if (r && t[0] == 0x9F && rx->buffers[0].len >= 5) {
		memset(r, 0, rx->buffers[0].len);
		if (S.vstore_on) {
			/* 1 dummy byte at r[1], 3-byte W25N02JW JEDEC ID at r[2..4] */
			memcpy(&r[2], S.flash_id, 3);
		}
	}
	return 0;
}

/* ---- GPIOs: pin 1 = AVDD_EN (P0.02), pin 2 = VLED_EN (P0.04) */
bool gpio_is_ready_dt(const struct gpio_dt_spec *s) { (void)s; return true; }

static void rails_apply(void)
{
	bool new_avdd = S.avdd_is_output && S.avdd_latch;
	bool new_vled = S.vled_is_output && S.vled_latch;

	/* DS001077 Table 4: VCSELS must never drop below AVDD; power-up is AVDD -> <=1 ms -> VLED;
	 * power-down is AVDD low FIRST -> >=5 ms active discharge -> VLED low.
	 */
	if (new_vled && !S.vled && !new_avdd) S.vled_on_while_avdd_off++;
	if (!new_vled && S.vled && (S.avdd || new_avdd)) S.vled_dropped_while_avdd_on++;
	if (!new_vled && S.vled && !new_avdd && S.avdd_needs_dischg && S.avdd_dischg_ms < 5) {
		S.vled_drop_before_avdd_dischg++;
	}
	if (new_vled && !S.vled && S.vbus_present) S.vled_on_while_vbus++;
	if (new_vled && !S.vled) {
		S.vled_asserts++;
		S.avdd_without_vled_ms = 0;
	}
	if (new_avdd && !S.avdd) {
		S.avdd_without_vled_ms = 0;
		S.avdd_needs_dischg = true;
		S.avdd_dischg_ms = 0;
	}
	if (!new_avdd && S.avdd) {
		S.avdd_needs_dischg = true;
		S.avdd_dischg_ms = 0;
		S.avdd_without_vled_ms = 0;
	}

	S.avdd = new_avdd;
	S.vled = new_vled;
}

int gpio_pin_configure_dt(const struct gpio_dt_spec *s, int flags)
{
	if (s->pin == GPIO_PIN_avdd_en_gpios) {
		if (S.f_avdd_cfg) return -EIO;
		if (flags == GPIO_OUTPUT_INACTIVE) { S.avdd_is_output = true; S.avdd_latch = false; rails_apply(); }
	} else if (s->pin == GPIO_PIN_vled_en_gpios) {
		if (S.f_vled_cfg) return -EIO;
		if (flags == GPIO_OUTPUT_INACTIVE) { S.vled_is_output = true; S.vled_latch = false; rails_apply(); }
	} else if (s->pin == GPIO_PIN_flash_cs_gpios) {
		S.flash_cs_driven = (flags == GPIO_OUTPUT_INACTIVE);
		flash_pins_check();
	}
	return 0;
}

int gpio_pin_set_dt(const struct gpio_dt_spec *s, int v)
{
	if (s->pin == GPIO_PIN_avdd_en_gpios) {
		if (S.f_avdd_set) return -EIO;
		S.avdd_latch = (v != 0);
		rails_apply();
	} else if (s->pin == GPIO_PIN_vled_en_gpios) {
		if (v != 0 && S.f_vled_set) return -EIO;
		if (v == 0 && S.f_vled_clr) return -EIO;
		S.vled_latch = (v != 0);
		rails_apply();
	}
	return 0;
}
int gpio_pin_interrupt_configure_dt(const struct gpio_dt_spec *s, int flags)
{
	(void)s;
	(void)flags;
	return 0;
}
int gpio_pin_get_dt(const struct gpio_dt_spec *s)
{
	if (s->pin == GPIO_PIN_host_int_gpios) {
		if (S.f_pmic_int_stuck_low) return 0;
		if (S.f_pmic_int_stuck_high) return 1;
		return (S.pmic_gpio0_mode == 8U) ? 1 : 0; /* 8=GPOLOGIC1 -> 1; 5=GPOIRQ / 9=GPOLOGIC0 -> 0 */
	}
	if (s->pin == GPIO_PIN_int1_gpios) {
		if (S.f_acc_int1_stuck_low) return 0;
		if (S.f_acc_int1_stuck_high) return 1;
		/* ADXL367 p. 60: unmapped INT1 is Hi-Z with bus keeper holding last driven level. */
		if (S.accel_intmap1 == 0x00U) {
			return S.accel_int1_latch;
		}
		/* ADXL367 INTMAP1_LOWER (0x2A) bit0 DATA_RDY_INT1 & bit7 INT_LOW_INT1 (0=active-high) */
		bool active = ((S.accel_intmap1 & 0x01U) != 0U) && ((S.accel_status & 0x01U) != 0U);
		bool inv = ((S.accel_intmap1 & 0x80U) != 0U);
		int lvl = (active ^ inv) ? 1 : 0;

		S.accel_int1_latch = lvl;
		return lvl;
	}
	if (s->pin == GPIO_PIN_int_gpios) {
		if (S.f_afe_int_stuck_high) return 1;
		if (S.f_afe_int_unwired) return 0;
		/* AS7058A FIFO threshold IRQ: active when IRQ_ENABLE b1 set and FIFO_LEVEL > FIFO_THRESHOLD.
		 * Polarity must match DT: Click DT is GPIO_ACTIVE_LOW (needs INT_CFG int_inv=1),
		 * Pod DT is GPIO_ACTIVE_HIGH (needs INT_CFG int_inv=0).
		 */
		uint16_t thresh = (uint16_t)(((uint16_t)(S.click_regs[0xCB] & 0x01U) << 8) |
					     S.click_regs[0xCA]);
		bool irq_raw = ((S.click_regs[0x95] & 0x02U) != 0U) &&
			       (S.click_fifo_avail > (int)thresh);
		bool int_inv = ((S.click_regs[0x32] & 0x20U) != 0U);
		bool dt_active_low = IS_ENABLED(CONFIG_BAND_TARGET_KITS);

		return (int_inv == dt_active_low) ? (irq_raw ? 1 : 0) : (irq_raw ? 0 : 1);
	}
	return 0;
}
int pm_device_action_run(const struct device *d, enum pm_device_action action)
{
	if (d == &dev_spi_flash) {
		S.flash_spi_suspended = (action == PM_DEVICE_ACTION_SUSPEND);
		flash_pins_check();
	}
	return 0;
}
int k_msleep(int ms)
{
	S.total_sleep_ms += ms;
	S.vstore_ms += ms;
	if (!S.avdd && S.avdd_needs_dischg) {
		S.avdd_dischg_ms += ms;
		if (S.avdd_dischg_ms >= 5) {
			S.avdd_needs_dischg = false;
		}
	}
	if (S.avdd && !S.vled) {
		S.avdd_without_vled_ms += ms;
		if (S.avdd_without_vled_ms > 1) {
			S.avdd_held_without_vled++;
		}
	}
	return 0;
}
uint16_t sys_get_be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

/* ---- test harness */
static int failed, total;
static void expect(const char *name, bool ok, const char *what)
{
	total++;
	if (!ok) { failed++; printf("  FAIL  %-62s %s\n", name, what); }
	else { printf("  ok    %s\n", name); }
}

#ifdef CONFIG_BAND_SELFTEST_ENABLE_CHARGING
#define CHARGING 1
#else
#define CHARGING 0
#endif

int main(void)
{
	int r;

#if IS_ENABLED(CONFIG_BAND_KITS_CLICK_ONLY)
	printf("Band Rev D host self-test cases, KITS CLICK-ONLY build (3x LED-OFF/ON, no PMIC/charger/cell)\n");

	/* ----- CO1. Click-only happy path with PMIC absent/dead: 3x Green + multi-LED (G2/Red/IR) + AFE_INT */
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true;
	S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
	expect("Click-only happy path: 3x LED1->PD2 + G2/Red/IR + AFE_INT pass (0 PMIC ops, randext=0)",
	       r == 0 && S.pmic_reg_ops == 0 && S.chg_enable_cmds == 0 &&
	       S.click_phase_starts == 12 && S.click_multi_seen_mask == 0x0FU && S.saw_afe_int_pass &&
	       (S.click_regs[0xCB] & 0x04U) == 0U && S.click_regs[0x32] == 0x20U &&
	       S.click_regs[0xF0] == 0x00 && S.click_regs[0x2D] == 0x01 && !S.avdd && !S.vled,
	       "Click-only mode touched PMIC, missed multi-LED/AFE_INT, or failed capture");

	/* ----- CO1b. Click-only with optional Wire 6 (AFE_INT) disconnected -> NOTE afe.int, still PASS */
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true; S.f_afe_int_unwired = true;
	r = band_selftest_run();
	expect("Click-only unwired optional Wire 6 (AFE_INT): emits NOTE afe.int without false FAIL",
	       r == 0 && !S.saw_afe_int_pass && S.saw_afe_int_note && S.click_multi_seen_mask == 0x0FU,
	       "optional Wire 6 omission caused false FAIL or missed NOTE");

	/* ----- CO1c. Click-only Red LED2 optical dropout fails afe.ppg_red even if Green passes */
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true; S.click_no_delta_led_mask = (1U << 2);
	r = band_selftest_run();
	expect("Click-only Red LED2->PD5 no-delta fails afe.ppg_red cleanly",
	       r > 0 && S.pmic_reg_ops == 0 && S.click_phase_starts == 12 &&
	       S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "missed Red LED2->PD5 optical failure");

	/* ----- CO1d. Click-only IR LED3 optical dropout fails afe.ppg_ir cleanly */
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true; S.click_no_delta_led_mask = (1U << 3);
	r = band_selftest_run();
	expect("Click-only IR LED3->PD5 no-delta fails afe.ppg_ir cleanly",
	       r > 0 && S.pmic_reg_ops == 0 && S.click_phase_starts == 12 &&
	       S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "missed IR LED3->PD5 optical failure");

	/* ----- CO2. Click-only: cycle 2 optical dropout fails even if cycles 1 & 3 respond */
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true; S.click_drop_delta_phase = 4;
	r = band_selftest_run();
	expect("Click-only cycle 2 optical dropout fails afe.ppg (repeatability enforced)",
	       r > 0 && S.pmic_reg_ops == 0 && S.click_phase_starts == 12 &&
	       S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "accepted non-repeatable optical response across cycles");

	/* ----- CO3. Click-only: flatline + status-read error fails cleanly */
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true;
	S.f_click_st_led_rd = true; S.f_click_st_seq_rd = true; S.click_flatline = true;
	r = band_selftest_run();
	expect("Click-only status-read failures + flatline fail afe.ppg cleanly",
	       r > 0 && S.pmic_reg_ops == 0 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "false pass in Click-only mode");

	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#elif IS_ENABLED(CONFIG_BAND_KITS_BUS_A_ONLY)
	printf("Band Rev D host self-test cases, KITS STAGE 1 BUS-A-ONLY build (1.8 V nPM1304-EK + ADXL367, no Click)\n");

	/* ----- S1.1. Stage 1 happy path: unambiguous PASS with Click disconnected + ACC_INT1 toggle */
	sim_reset(); S.afe_id = 0x00;
	S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
	expect("Stage 1 Bus-A-only happy path: PASS on nPM1304-EK + ADXL367 + ACC_INT1 (Click absent)",
	       r == 0 && S.pmic_reg_ops > 0 && S.click_i2c_reads == 0 && S.click_i2c_writes == 0 &&
	       S.saw_pmic_int_pass && S.pmic_gpio0_mode == 5U &&
	       S.saw_acc_int1_pass && S.accel_intmap1 == 0x00U && S.accel_intmap1_measure_writes == 0 &&
	       S.accel_int1_latch == 0 && !S.accel_in_standby && !S.chg_en && !S.avdd && !S.vled,
	       "Stage 1 probed Click, missed PMIC_INT/ACC_INT1 toggle, wrote INTMAP1 in MEASURE, or failed healthy Bus A hookup");

	/* ----- S1.1a2. Stage 1 missing Wire 5 (PMIC_INT stuck low) fails pmic.int */
	sim_reset(); S.f_pmic_int_stuck_low = true; r = band_selftest_run();
	expect("Stage 1 Bus-A-only missing Wire 5 (PMIC_INT stuck low) fails pmic.int",
	       r > 0 && !S.saw_pmic_int_pass && S.pmic_gpio0_mode == 5U,
	       "Stage 1 missed disconnected Wire 5 (PMIC_INT)");

	/* ----- S1.1a3. Stage 1 PMIC_INT stuck high fails pmic.int */
	sim_reset(); S.f_pmic_int_stuck_high = true; r = band_selftest_run();
	expect("Stage 1 Bus-A-only PMIC_INT stuck high fails pmic.int",
	       r > 0 && !S.saw_pmic_int_pass && S.pmic_gpio0_mode == 5U,
	       "Stage 1 missed PMIC_INT stuck high");

	/* ----- S1.1b. Stage 1 missing Wire 13 (ACC_INT1 stuck low) fails accel.int1 */
	sim_reset(); S.f_acc_int1_stuck_low = true; r = band_selftest_run();
	expect("Stage 1 Bus-A-only missing Wire 13 (ACC_INT1 stuck low) fails accel.int1",
	       r > 0 && !S.saw_acc_int1_pass && S.accel_intmap1 == 0x00U,
	       "Stage 1 missed disconnected Wire 13 (ACC_INT1)");

	/* ----- S1.1c. Stage 1 ACC_INT1 stuck high fails accel.int1 */
	sim_reset(); S.f_acc_int1_stuck_high = true; r = band_selftest_run();
	expect("Stage 1 Bus-A-only ACC_INT1 stuck high fails accel.int1",
	       r > 0 && !S.saw_acc_int1_pass && S.accel_intmap1 == 0x00U,
	       "Stage 1 missed ACC_INT1 stuck high");

	/* ----- S1.2. Stage 1 still enforces nPM1304 VTERM encoding (rejects nPM1300 8/6) */
	sim_reset(); S.vterm_reg = 8; S.vterm_warm_reg = 6; r = band_selftest_run();
	expect("Stage 1 Bus-A-only nPM1304-EK rejects nPM1300 VTERM codes 8/6",
	       r > 0 && !S.chg_en,
	       "Stage 1 accepted nPM1300 VTERM codes on nPM1304-EK");

	/* ----- S1.3. Stage 1 fails cleanly if ADXL367 init fails */
	sim_reset(); S.f_accel_init = 1; r = band_selftest_run();
	expect("Stage 1 Bus-A-only ADXL367 init failure fails cleanly",
	       r > 0 && S.click_i2c_reads == 0,
	       "Stage 1 missed ADXL367 failure");

	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#elif defined(CONFIG_BAND_TARGET_KITS)
	printf("Band Rev D host self-test cases, KITS build (nPM1304-EK + MIKROE-6851 Click 3x PPG FIFO)\n");

	/* ----- K1. Happy path: Stage 2 banner + nPM1304-EK + ADXL367 INT1 + Click 3x Green + G2/Red/IR + AFE_INT */
	sim_reset(); S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
	expect("kits happy path: Stage 2 banner, nPM1304-EK, ACC_INT1, 3x Green+G2/Red/IR, AFE_INT, shutdown",
	       r == 0 && S.saw_stage2_banner && S.saw_acc_int1_pass && S.saw_afe_int_pass &&
	       S.click_i2c_reads > 0 && S.click_i2c_writes > 0 &&
	       S.click_vcsel_unlocked && S.click_vcsel_disabled && S.click_phase_starts == 12 &&
	       S.click_multi_seen_mask == 0x0FU && (S.click_regs[0xCB] & 0x04U) == 0U &&
	       S.click_fifo_read_idx == 32 && S.click_regs[0xF0] == 0x00 && S.click_regs[0x2D] == 0x01 &&
	       S.afe_reads == 0 && !S.avdd && !S.vled,
	       "Stage 2 banner, Click multi-LED/AFE_INT, ACC_INT1, or nPM1304-EK config check failed");

	/* ----- K1b. nPM1304-EK rejects nPM1300 VTERM codes (8/6 would be 4.30 V / 4.20 V on nPM1304!) */
	sim_reset(); S.vterm_reg = 8; S.vterm_warm_reg = 6; r = band_selftest_run();
	expect("kits nPM1304-EK rejects nPM1300 VTERM codes 8/6 (+100 mV overvoltage guard)",
	       r > 0 && !S.chg_en,
	       "accepted nPM1300 VTERM codes on nPM1304-EK");

	/* ----- K1c. nPM1304-EK rejects nPM1300 ISET code 16 (8 mA instead of 64 mA on nPM1304) */
	sim_reset(); S.iset_msb = 16; r = band_selftest_run();
	expect("kits nPM1304-EK rejects nPM1300 ISET code 16 (want 128 for 64 mA)",
	       r > 0 && !S.chg_en,
	       "accepted nPM1300 ISET code on nPM1304-EK");

	/* ----- K2. LED low-VDS flag (e.g. missing mikroBUS 5 V rail) */
	sim_reset(); S.click_status_led = 0x01; r = band_selftest_run();
	expect("kits Click LED low-VDS (STATUS_LED=0x01) fails afe.ppg cleanly",
	       r > 0 && S.click_phase_starts == 12 && S.click_regs[0xF0] == 0x00 &&
	       S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "missed LED low-VDS fault or left AFE active");

	/* ----- K3. STATUS_LED read error must fail (no silent 0 default) */
	sim_reset(); S.f_click_st_led_rd = true; r = band_selftest_run();
	expect("kits Click STATUS_LED I2C read failure fails afe.ppg cleanly",
	       r > 0 && S.click_regs[0xF0] == 0x00 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "false pass on STATUS_LED read error");

	/* ----- K4. STATUS_SEQ read error must fail (no silent 0 default) */
	sim_reset(); S.f_click_st_seq_rd = true; r = band_selftest_run();
	expect("kits Click STATUS_SEQ I2C read failure fails afe.ppg cleanly",
	       r > 0 && S.click_regs[0xF0] == 0x00 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "false pass on STATUS_SEQ read error");

	/* ----- K5. Both STATUS_LED & STATUS_SEQ read failures + flatline must fail */
	sim_reset(); S.f_click_st_led_rd = true; S.f_click_st_seq_rd = true; S.click_flatline = true;
	r = band_selftest_run();
	expect("kits Click both status reads failing + flatline fails afe.ppg",
	       r > 0 && S.click_regs[0xF0] == 0x00 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "false pass when both status reads failed and samples were flat");

	/* ----- K6. Sequencer-stop write error (SEQ_START=0x00) must fail */
	sim_reset(); S.f_click_seq_stop_wr = true; r = band_selftest_run();
	expect("kits Click SEQ_START stop write failure fails afe.ppg",
	       r > 0 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "false pass when SEQ_START=0 write failed");

	/* ----- K7. Shutdown PWR_ISO write error must fail */
	sim_reset(); S.f_click_shut_iso_wr = true; r = band_selftest_run();
	expect("kits Click shutdown PWR_ISO write failure fails afe.ppg",
	       r > 0 && !S.avdd,
	       "false pass when PWR_ISO shutdown write failed");

	/* ----- K8. Shutdown PWR_ON write error must fail */
	sim_reset(); S.f_click_shut_pwr_wr = true; r = band_selftest_run();
	expect("kits Click shutdown PWR_ON write failure fails afe.ppg",
	       r > 0 && !S.avdd,
	       "false pass when PWR_ON shutdown write failed");

	/* ----- K9. Flat signal (all 32 samples identical, p2p == 0) must fail */
	sim_reset(); S.click_flatline = true; r = band_selftest_run();
	expect("kits Click flatline signal (32 identical samples, p2p=0) fails afe.ppg",
	       r > 0 && S.click_phase_starts == 12 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "accepted flatline ADC counts as optical evidence");

	/* ----- K10. No optical response (LED-ON mean <= LED-OFF mean) must fail */
	sim_reset(); S.click_no_optical_delta = true; r = band_selftest_run();
	expect("kits Click no LED-ON vs LED-OFF optical delta fails afe.ppg",
	       r > 0 && S.click_phase_starts == 12 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "accepted zero optical delta between LED-OFF and LED-ON");

	/* ----- K10b. Cycle 2 optical dropout fails even when cycles 1 & 3 pass */
	sim_reset(); S.click_drop_delta_phase = 4; r = band_selftest_run();
	expect("kits Click cycle 2 optical dropout fails afe.ppg (repeatability check)",
	       r > 0 && S.click_phase_starts == 12 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "accepted non-repeatable response across cycles");

	/* ----- K11. FIFO timeout (no samples delivered) */
	sim_reset(); S.click_fifo_timeout = true; r = band_selftest_run();
	expect("kits Click FIFO timeout (0 samples) fails afe.ppg and shuts down",
	       r > 0 && S.click_fifo_read_idx == 0 && S.click_regs[0xF0] == 0x00 &&
	       S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "missed FIFO timeout or left sequencer running");

	/* ----- K12. Invalid FIFO channel marker */
	sim_reset(); S.click_fifo_marker = 0x05; r = band_selftest_run();
	expect("kits Click invalid FIFO marker (0x05) fails afe.ppg",
	       r > 0 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "accepted wrong FIFO channel marker");

	/* ----- K13. FIFO overflow flag */
	sim_reset(); S.click_fifo_overflow = true; r = band_selftest_run();
	expect("kits Click FIFO overflow flag fails afe.ppg",
	       r > 0 && S.click_regs[0x2D] == 0x01 && !S.avdd,
	       "accepted FIFO overflow");

	/* ----- K14. Wrong SILICON_ID does not start PPG sequencer */
	sim_reset(); S.afe_id = 0x00; r = band_selftest_run();
	expect("kits Click wrong SILICON_ID fails afe.id without starting PPG sequencer",
	       r > 0 && !S.click_seq_started && S.click_fifo_read_idx == 0 && !S.avdd,
	       "started PPG sequencer despite wrong SILICON_ID");

	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#elif IS_ENABLED(CONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY)
	printf("Band Rev D host self-test cases, POD UVP RECOVERY build (Gate 1C)\n");
	{
		int n_pass = 0, n_fail = 0, n_note = 0, n_skip = 0;

		/* ----- U1. 0 V PCM-tripped pack + VBUS present + 25 C -> arms 0x50=1 & enables trickle */
		sim_reset(); S.vbus_present = true; S.vbat_mv = 0;
		S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("UVP U1: 0 V + VBUS + 25 C arms BCHGVBATLOWCHARGE=1, enables trickle (0 fails, AFE skipped)",
		       S.vbatlow_chg && S.vbatlow_arm_cmds == 1 && S.chg_en && S.chg_enable_cmds == 1 &&
		       S.vled_asserts == 0 && n_fail == 0 && n_skip == 1 && r == 1,
		       "failed to arm guarded UVP recovery or miscounted skips/fails");

		/* ----- U2. Pass 2 @ 2.15 V (inside 2.10-2.20 V hyst) keeps 0x50=1 & charger enabled */
		S.vbat_mv = 2150;
		r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("UVP U2: repeat pass @ 2.15 V (<2.20 V hyst) keeps 0x50=1 and charger on",
		       S.vbatlow_chg && S.vbatlow_clr_cmds == 0 && S.chg_en && n_fail == 0 && n_skip == 1,
		       "prematurely cleared 0x50 or failed repeat pass in hysteresis band");

		/* ----- U3. Pass 3 @ 2.25 V (>=2.20 V, <2.80 V) auto-clears 0x50=0 while keeping trickle ON */
		S.vbat_mv = 2250;
		r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("UVP U3: repeat pass @ 2.25 V auto-clears 0x50=0 while keeping trickle charging ON",
		       !S.vbatlow_chg && S.vbatlow_clr_cmds == 1 && S.chg_en && n_fail == 0 && n_skip == 1,
		       "failed to clear 0x50 at >=2.20 V or dropped charging before 2.80 V");

		/* ----- U4. Pass 4 @ 3.00 V transitions seamlessly into normal CC charging with 0x50=0 */
		S.vbat_mv = 3000;
		r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("UVP U4: repeat pass @ 3.00 V stays enabled with 0x50=0",
		       !S.vbatlow_chg && S.chg_en && S.chg_enable_cmds == 1 && n_fail == 0,
		       "dropped or re-enabled charger at 3.00 V");

		/* ----- U5. 0 V with VBUS absent -> NEVER arms 0x50 or enables charging */
		sim_reset(); S.vbus_present = false; S.vbat_mv = 0; r = band_selftest_run();
		expect("UVP U5: 0 V with VBUS absent never arms 0x50 or enables charger",
		       !S.vbatlow_chg && S.vbatlow_arm_cmds == 0 && !S.chg_en && S.chg_enable_cmds == 0 && r > 0,
		       "armed UVP recovery without VBUS");

		/* ----- U6. Failed VBAT channel read (vbat_known=false, mv=0) -> NEVER arms 0x50 */
		sim_reset(); S.vbus_present = true; S.vbat_mv = 0; S.f_vbat_ch = 1; r = band_selftest_run();
		expect("UVP U6: failed VBAT read (vbat_known=false) never arms 0x50 or enables charger",
		       !S.vbatlow_chg && S.vbatlow_arm_cmds == 0 && !S.chg_en && S.chg_enable_cmds == 0 && r > 0,
		       "armed UVP recovery despite failed voltage read");

		/* ----- U7. Cold temp (10.5 C < 11 C) @ 0 V -> blocks & clears 0x50 */
		sim_reset(); S.vbus_present = true; S.vbat_mv = 0; S.vbatlow_chg = true; S.temp_mc = 10500;
		r = band_selftest_run();
		expect("UVP U7: 10.5 C (<11 C NTCCOLD) @ 0 V clears 0x50=0 and blocks charging",
		       !S.vbatlow_chg && S.vbatlow_clr_cmds == 1 && !S.chg_en && S.chg_enable_cmds == 0 && r > 0,
		       "allowed UVP recovery below +11 C");

		/* ----- U8. Latched TRICKLETIMEOUT (0x40) while 0x50=1 -> auto-clears 0x50, disables, 0 TASKRELEASEERR */
		sim_reset(); S.vbus_present = true; S.vbat_mv = 0; S.vbatlow_chg = true; S.chg_en = true;
		S.chg_err = 0x40; r = band_selftest_run();
		expect("UVP U8: latched TRICKLETIMEOUT clears 0x50=0, forces charger off, never writes TASKRELEASEERR",
		       !S.vbatlow_chg && !S.chg_en && S.err_releases == 0 && S.chg_enable_cmds == 0 && r > 0,
		       "failed to clear 0x50 or released error on TRICKLETIMEOUT");

		/* ----- U9. VBUS removed mid-recovery -> auto-clears 0x50=0 and forces charger off */
		sim_reset(); S.vbus_present = true; S.vbat_mv = 0; (void)band_selftest_run();
		S.vbus_present = false; r = band_selftest_run();
		expect("UVP U9: VBUS removed mid-recovery auto-clears 0x50=0 and forces charger off",
		       !S.vbatlow_chg && !S.chg_en && S.vbatlow_clr_cmds == 1 && r > 0,
		       "left 0x50 armed or charger on after VBUS removal");
	}
	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#elif (CONFIG_BAND_GATE6_VBUS_HOLD_MS > 0)
	printf("Band Rev D host self-test cases, POD GATE 6 HOLD build (HOLD_MS=%d)\n",
	       CONFIG_BAND_GATE6_VBUS_HOLD_MS);
	{
		int n_pass = 0, n_fail = 0, n_note = 0, n_skip = 0;
		int clean_vbus_reads;

		/* ----- H1. Full 10 ms hold with VBUS absent completes cleanly with PASS */
		sim_reset();
		S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		clean_vbus_reads = S.vbus_rd_count;
		expect("Gate6 Hold H1: full hold with VBUS absent passes (0 fail, 0 skip, SPI PPG + hold ran)",
		       r == 0 && n_fail == 0 && n_skip == 0 && S.vled_asserts == 1 && !S.avdd && !S.vled &&
		       S.afe_spi_fifo_reads == 64 && S.total_sleep_ms >= CONFIG_BAND_GATE6_VBUS_HOLD_MS &&
		       !S.saw_vbus_abort,
		       "clean Gate 6 hold failed or did not run hold loop");

		/* ----- H2. VBUS hot-plugged partway through the hold loop -> safe shutdown + SKIP (r > 0) */
		sim_reset(); S.f_vbus_hotplug_read = clean_vbus_reads - (CONFIG_BAND_GATE6_VBUS_HOLD_MS / 2);
		r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("Gate6 Hold H2: VBUS hot-plugged mid-hold -> AVDD->5ms->VLED shutdown, SKIP (r>0, 0 fail)",
		       r > 0 && n_fail == 0 && n_skip > 0 && S.saw_vbus_abort && S.afe_spi_fifo_reads == 64 &&
		       S.vled_asserts == 1 && S.vled_on_while_vbus == 0 &&
		       S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0 &&
		       !S.avdd && !S.vled,
		       "mid-hold VBUS insertion violated DS001077 shutdown or false-passed");
	}
	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#elif IS_ENABLED(CONFIG_BAND_GATE5_ENTER_SHIP_MODE)
	printf("Band Rev D host self-test cases, POD GATE 5.4 SHIP-MODE build\n");
	{
		int n_pass = 0, n_fail = 0, n_note = 0, n_skip = 0;

		/* ----- SM1. Battery (VBUS absent, rails off) enters Ship Mode (0x0B:0x02=1) cleanly */
		sim_reset();
		S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("Ship SM1: battery run with rails off writes SHIP TASKENTERSHIPMODE (0x0B:0x02=1)",
		       r == 0 && n_fail == 0 && n_skip == 0 && S.ship_mode_entered &&
		       !S.ship_entered_with_vbus && !S.avdd && !S.vled && !S.vstore_on,
		       "failed to enter ship mode cleanly on battery");

		/* ----- SM2. VBUS present refuses Ship Mode entry (PS v1.3 p. 121) and emits SKIP */
		sim_reset(); S.vbus_present = true; r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("Ship SM2: VBUS present refuses Ship Mode entry (R_SKIP, 0x0B:0x02 never written)",
		       r > 0 && n_fail == 0 && n_skip >= 2 && !S.ship_mode_entered,
		       "entered ship mode with VBUS present or failed to skip");
	}
	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#elif IS_ENABLED(CONFIG_BAND_GATE6_STRESS_TEST)
	printf("Band Rev D host self-test cases, POD GATE 6.2 STRESS build (coincident LED1 + DA7280 LRA)\n");
	{
		int n_pass = 0, n_fail = 0, n_note = 0, n_skip = 0;
		int clean_vbus_reads;

		/* ----- ST1. Battery run executes coincident LED1 + DA7280 DRO (250 Hz, 0.36 uA IDLE restored) */
		sim_reset();
		S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		clean_vbus_reads = S.vbus_rd_count;
		expect("Gate6.2 ST1: coincident LED1 + DA7280 DRO (250 Hz), IDLE (0x00) restored, 0 STANDBY_EN",
		       r == 0 && n_fail == 0 && n_skip == 0 && S.haptic_dro_starts == 1 &&
		       S.haptic_dro_on_vbus == 0 && (S.haptic_ctl1 & 0x0FU) == 0x00U &&
		       S.haptic_standby_en_writes == 0 &&
		       S.haptic_regs[0x0A] == 0x17U && S.haptic_regs[0x0B] == 0x38U &&
		       S.haptic_regs[0x13] == 0x1EU && !S.avdd && !S.vled,
		       "Gate 6.2 stress failed, set STANDBY_EN, used wrong LRA freq, or left DA7280 active");

		/* ----- ST2. VBUS present inhibits both +VLED and DA7280 stress pulse */
		sim_reset(); S.vbus_present = true; r = band_selftest_run();
		expect("Gate6.2 ST2: VBUS present blocks stress pulse (0 DRO starts, 0 VLED asserts, r>0)",
		       r > 0 && S.haptic_dro_starts == 0 && S.vled_asserts == 0 && !S.avdd && !S.vled,
		       "ran stress pulse on VBUS");

		/* ----- ST3. VBUS hot-plugged mid-DRO pulse aborts safely & restores DA7280 IDLE (0x00) */
		sim_reset(); S.f_vbus_hotplug_read = clean_vbus_reads - 10; r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("Gate6.2 ST3: mid-pulse VBUS insertion aborts LED+LRA, restores DA7280 IDLE (0x00), SKIP",
		       r > 0 && n_fail == 0 && n_skip > 0 && S.saw_vbus_abort && S.haptic_dro_starts == 1 &&
		       (S.haptic_ctl1 & 0x0FU) == 0x00U && S.haptic_standby_en_writes == 0 &&
		       !S.avdd && !S.vled &&
		       S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0,
		       "mid-stress VBUS abort violated DS001077, set STANDBY_EN, or left DA7280 running");

		/* ----- ST4. DA-02: VBUS hot-plugged during stress PWR_STAT/CGB wait aborts before DRO */
		sim_reset(); S.f_vbus_hotplug_read = clean_vbus_reads - 51; r = band_selftest_run();
		band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
		expect("Gate6.2 ST4: DA-02 VBUS hotplug during stress PWR_STAT wait aborts cleanly before DRO",
		       r > 0 && n_fail == 0 && n_skip > 0 && S.saw_vbus_abort && S.haptic_dro_starts == 0 &&
		       !S.avdd && !S.vled &&
		       S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0,
		       "missed VBUS hotplug in stress setup wait loop");
	}
	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#else
	printf("Band Rev D host self-test cases, %s build\n", CHARGING ? "CHARGING" : "default (no charging)");
	{
	int n_pass = 0, n_fail = 0, n_note = 0, n_skip = 0;

	/* ----- 1. Normal pass on battery (VBUS absent) */
	sim_reset(); S.quiet = (getenv("SIM_VERBOSE") == NULL); r = band_selftest_run(); S.quiet = true;
	expect("battery pass: rails off, AS7058 SPI Figs.59-60 PPG (PD1|PD2=0x03), INTs, VLED, NAND, no 1304 regs",
	       !S.vled && !S.avdd && !S.vstore_on && S.afe_reads > 0 && S.afe_spi_writes > 0 &&
	       S.afe_spi_bad_frame_writes == 0 && S.afe_spi_fifo_reads == 64 &&
	       S.saw_pmic_int_pass && S.pmic_gpio0_mode == 5U &&
	       S.saw_acc_int1_pass && S.saw_afe_int_pass && S.click_regs[0x32] == 0x00U &&
	       S.click_regs[0x5A] == 0x03U && (S.click_regs[0xCB] & 0x04U) == 0U &&
	       S.click_regs[0xF0] == 0x00U && S.click_regs[0x2D] == 0x01U &&
	       S.vled_asserts == 1 && S.flash_reads > 0 && S.flash_read_while_vstore_off == 0 &&
	       S.flash_backpower_violations == 0 && !S.flash_cs_driven && S.flash_spi_suspended &&
	       S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0 &&
	       S.vled_on_while_avdd_off == 0 && S.avdd_held_without_vled == 0 &&
	       S.npm1304_only_reg_reads == 0 && S.accel_soft_resets == 1 &&
	       S.accel_intmap1_measure_writes == 0 && S.accel_int1_latch == 0 && !S.accel_in_standby,
	       "rail sequencing, Figs.59-60 SPI PPG, INT checks, PDSEL=0x03, +VSTORE isolation, or ADXL367 reset violated");
#if !CHARGING
	expect("battery pass: zero failures and zero skips", r == 0, "self-test reported failures");
#endif
	sim_reset(); S.f_afe_int_unwired = true; r = band_selftest_run();
	expect("pod hardwired AFE_INT (P1.06) stuck low fails afe.int cleanly",
	       r > 0 && !S.saw_afe_int_pass && !S.avdd && !S.vled,
	       "missed broken AFE_INT trace on pod");
	sim_reset(); S.f_pmic_int_stuck_low = true; r = band_selftest_run();
	expect("pod hardwired PMIC_INT (P1.04) stuck low fails pmic.int cleanly",
	       r > 0 && !S.saw_pmic_int_pass && S.pmic_gpio0_mode == 5U,
	       "missed broken PMIC_INT trace on pod");
	sim_reset(); S.f_acc_int1_stuck_low = true; r = band_selftest_run();
	expect("pod hardwired ACC_INT1 (P0.03) stuck low fails accel.int1 cleanly",
	       r > 0 && !S.saw_acc_int1_pass && S.accel_intmap1 == 0x00U,
	       "missed broken ACC_INT1 trace on pod");

	/* ----- 2. VBUS safety inhibit (must emit R_SKIP -> r > 0; 1 ms window check) */
	sim_reset(); S.vbus_present = true; r = band_selftest_run();
	band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
	expect("VBUS present: AFE inhibited & R_SKIP emitted (r>0, 0 fail, skip>0, 0 AFE reads)",
	       r > 0 && n_fail == 0 && n_skip > 0 && S.vled_asserts == 0 && S.vled_on_while_vbus == 0 &&
	       S.avdd_held_without_vled == 0 && S.afe_reads == 0 && !S.avdd && !S.vled,
	       "false-passed on VBUS or asserted AFE rails");
	sim_reset(); S.f_vbus_hotplug_read = 2; r = band_selftest_run();
	band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
	expect("VBUS hot-plugged before test_afe: re-read inhibits AFE & emits R_SKIP (r>0, 0 fail)",
	       r > 0 && n_fail == 0 && n_skip > 0 && S.vled_asserts == 0 && S.vled_on_while_vbus == 0 &&
	       S.avdd_held_without_vled == 0 && S.afe_reads == 0 && !S.avdd && !S.vled,
	       "stale VBUS status allowed AFE power-up or false-passed");
	sim_reset(); S.f_vbus_rd_at = 2; r = band_selftest_run();
	band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
	expect("VBUS re-read I2C failure before test_afe emits R_FAIL afe.vbus + R_SKIP (r>0, fail>0)",
	       r > 0 && n_fail > 0 && n_skip > 0 && S.vled_asserts == 0 && S.afe_reads == 0 && !S.avdd && !S.vled,
	       "missed VBUS re-read I2C failure before AFE");
	sim_reset(); S.f_vbus_hotplug_read = 3; r = band_selftest_run();
	band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
	expect("VBUS hot-plugged during 1 ms AVDD->VLED window: AVDD dropped, VLED never asserted, SKIP",
	       r > 0 && n_fail == 0 && n_skip > 0 && S.vled_asserts == 0 && S.vled_on_while_vbus == 0 &&
	       S.saw_vbus_abort && S.afe_reads == 0 && !S.avdd && !S.vled,
	       "asserted VLED_EN despite VBUS landing during 1 ms tST_VCSELS delay");
	sim_reset(); S.f_vbus_hotplug_read = 4; r = band_selftest_run();
	band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
	expect("Gate 6: VBUS inserted WHILE +VLED running -> AVDD->5ms->VLED shutdown & R_SKIP (r>0, 0 fail)",
	       r > 0 && n_fail == 0 && n_skip > 0 && S.vled_asserts == 1 && S.vled_on_while_vbus == 0 &&
	       S.saw_vbus_abort && S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0 &&
	       S.afe_reads == 0 && !S.avdd && !S.vled,
	       "live charger attachment while boost running violated DS001077 shutdown or false-passed");
	sim_reset(); S.f_vbus_hotplug_read = 8; r = band_selftest_run();
	band_selftest_host_counts(&n_pass, &n_fail, &n_note, &n_skip);
	expect("Gate 6: VBUS inserted mid pod SPI PPG burst -> safe DS001077 shutdown & R_SKIP (r>0, 0 fail)",
	       r > 0 && n_fail == 0 && n_skip > 0 && S.vled_asserts == 1 && S.saw_vbus_abort &&
	       S.afe_reads > 0 && S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0 &&
	       !S.avdd && !S.vled,
	       "mid-PPG VBUS abort failed or emitted spurious PPG failure");
	sim_reset(); S.f_vbus_rd_at = 4; r = band_selftest_run();
	expect("Gate 6: VBUS read fails WHILE +VLED running -> emergency safe shutdown & FAIL",
	       S.vled_asserts == 1 && S.saw_vbus_abort && r > 0 &&
	       S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0 &&
	       S.afe_reads == 0 && !S.avdd && !S.vled,
	       "VBUS read error mid-boost failed to shut down safely or did not fail");
	sim_reset(); S.f_vbus_hotplug_read = 4; S.f_vled_clr = 1; r = band_selftest_run();
	expect("Gate 6: VBUS inserted mid-boost + VLED_EN stuck -> AVDD off, suspended & FAIL",
	       S.vled_asserts == 1 && S.saw_vbus_abort && r > 0 &&
	       S.vled && !S.avdd && S.vled_dropped_while_avdd_on == 0,
	       "stuck VLED during VBUS abort did not fail safely");
	sim_reset(); S.f_vbus_rd = 1; r = band_selftest_run();
	expect("VBUS status unreadable: VLED_EN & AVDD_EN fail-safe inhibited, test fails",
	       S.vled_asserts == 0 && S.afe_reads == 0 && r > 0, "AFE asserted with VBUS unknown");

	/* ----- 2b. SPI byte-order gate & pod SPI PPG faults */
	sim_reset(); S.afe_id = 0x00; S.afe_spi_prose_id = 0x92; r = band_selftest_run();
	expect("wrong SILICON_ID: runs 1 read-only prose diag probe, FAILS afe.id, 0 SPI writes",
	       r > 0 && S.afe_spi_prose_diag_reads == 1 && S.saw_spi_diag && S.afe_spi_writes == 0 &&
	       !S.click_seq_started && !S.avdd && !S.vled,
	       "wrote SPI registers or auto-switched framing after SILICON_ID failure");
	sim_reset(); S.click_status_led = 0x01; r = band_selftest_run();
	expect("pod SPI PPG: led_lowvds != 0 fails afe.ppg and shuts down AS7058A",
	       r > 0 && S.afe_spi_fifo_reads == 64 && S.click_regs[0x2D] == 0x01U && !S.avdd && !S.vled,
	       "missed led_lowvds fault on pod SPI PPG");
	sim_reset(); S.click_no_optical_delta = true; r = band_selftest_run();
	expect("pod SPI PPG: no optical delta fails afe.ppg (REQUIRE_DELTA=y)",
	       r > 0 && S.afe_spi_fifo_reads == 64 && S.click_regs[0x2D] == 0x01U && !S.avdd && !S.vled,
	       "accepted zero optical delta on pod SPI PPG");
	sim_reset(); S.click_flatline = true; r = band_selftest_run();
	expect("pod SPI PPG: flatline (p2p=0) fails afe.ppg cleanly",
	       r > 0 && S.click_regs[0x2D] == 0x01U && !S.avdd && !S.vled,
	       "accepted flatline counts on pod SPI PPG");

	/* ----- 3. Sensor supply sequencing (AVDD_EN P0.02 / VLED_EN P0.04, DS001077 Table 4) */
	sim_reset(); S.vled_is_output = true; S.vled_latch = true; S.vled = true;
	S.avdd_is_output = true; S.avdd_latch = true; S.avdd = true; (void)band_selftest_run();
	expect("AVDD & VLED found high at entry: AVDD dropped and discharged >=5 ms before VLED",
	       !S.vled && !S.avdd && S.vled_dropped_while_avdd_on == 0 && S.vled_drop_before_avdd_dischg == 0,
	       "DS001077 VCSELS >= VAVDD power-down rule violated");

	sim_reset(); S.f_avdd_cfg = 1; (void)band_selftest_run();
	bool c1 = !S.vled && S.vled_on_while_avdd_off == 0 && S.afe_reads == 0;
	S.f_avdd_cfg = 0; (void)band_selftest_run();
	expect("AVDD_EN cannot be made output: VLED_EN never asserted, no AFE SPI", c1, "VLED came up over undriven AVDD");
	expect(" ... recovers on next pass", S.afe_reads > 0 && !S.vled && !S.avdd, "did not recover");

	sim_reset(); S.f_avdd_set = 1; (void)band_selftest_run();
	expect("AVDD_EN write fails: VLED_EN never asserted, no AS7058 traffic",
	       S.vled_asserts == 0 && S.afe_reads == 0, "sequence continued");

	sim_reset(); S.f_avdd_set = 0; S.f_vled_clr = 1; (void)band_selftest_run();
	bool p1 = S.vled && !S.avdd && S.vled_dropped_while_avdd_on == 0;
	S.f_vled_cfg = 1; S.afe_reads = 0; (void)band_selftest_run();
	expect("VLED_EN off fails at power-down: AVDD dropped safely, suspended (pass 1)", p1, "unsafe power-down");
	expect(" ... and stays suspended on next pass", S.vled && !S.avdd && S.afe_reads == 0, "resumed unsafely");
	S.f_vled_clr = 0; S.f_vled_cfg = 0; (void)band_selftest_run();
	expect(" ... recovers once VLED_EN can be driven low", !S.vled && !S.avdd && S.vled_dropped_while_avdd_on == 0, "did not recover");

	/* ----- 4. Power-gated +VSTORE (nPM1300 LDSW2) & W25N02JW NAND */
	sim_reset(); S.vstore_on = true; (void)band_selftest_run();
	expect("+VSTORE found on at entry: reconciled off, probed, ends off",
	       !S.vstore_on && S.flash_reads > 0, "+VSTORE left on");

	sim_reset(); S.vstore_cfg_ldo = true; r = band_selftest_run();
	expect("+VSTORE configured as LDO instead of load switch: never started, fails",
	       S.vstore_starts == 0 && S.flash_reads == 0 && r > 0, "started in LDO mode");

	sim_reset(); S.vstore_status_ldo = true; r = band_selftest_run();
	expect("+VSTORE reports LDO status (0x08): rolled back off, no flash SPI",
	       !S.vstore_on && S.flash_reads == 0 && r > 0, "accepted LDO status");

	sim_reset(); S.vstore_delay_ms = 22; r = band_selftest_run();
	expect("+VSTORE takes 22 ms soft-start: accepted and confirmed off",
	       S.flash_reads > 0 && !S.vstore_on && r == (CHARGING ? 0 : 0), "slow valid start failed");

	sim_reset(); S.vstore_delay_ms = 400; r = band_selftest_run();
	expect("+VSTORE times out (>50 ms): rolled back off, no flash SPI",
	       !S.vstore_on && S.flash_reads == 0 && r > 0, "ran on unconfirmed rail");

	sim_reset(); S.softstart_disabled = true; r = band_selftest_run();
	expect("+VSTORE soft-start disabled in LDSWCONFIG: never started",
	       S.vstore_starts == 0 && S.flash_reads == 0 && r > 0, "started without soft-start");

	sim_reset(); S.active_dischg_disabled = true; r = band_selftest_run();
	expect("+VSTORE active discharge bit7 clear in LDSWCONFIG: never started, fails",
	       S.vstore_starts == 0 && S.flash_reads == 0 && r > 0, "accepted missing LDSW2ACTIVEDISCHARGE");

	sim_reset(); S.gpisel = 2; r = band_selftest_run();
	expect("+VSTORE GPIO control bit set (LDSW2GPISEL): never started",
	       S.vstore_starts == 0 && S.flash_reads == 0 && r > 0, "started under GPIO control");

	sim_reset(); S.f_vstore_clr_wr = 2; r = band_selftest_run();
	expect("+VSTORE power-off fails after probe: test reports failure",
	       S.vstore_on && r > 0, "missed stuck +VSTORE");

	sim_reset(); S.flash_id[0] = 0; S.flash_id[1] = 0; S.flash_id[2] = 0; r = band_selftest_run();
	expect("missing W25N02JW on Rev D pod is a failure", r > 0 && !S.vstore_on, "passed empty flash");

	sim_reset(); S.flash_id[0] = 0xEF; S.flash_id[1] = 0xBE; S.flash_id[2] = 0x21; r = band_selftest_run();
	expect("wrong NAND part (W25N01KW EF BE 21) fails on Rev D pod", r > 0 && !S.vstore_on, "accepted wrong NAND");

	sim_reset(); S.flash_id[0] = 0xEF; S.flash_id[1] = 0xBC; S.flash_id[2] = 0x21; r = band_selftest_run();
	expect("half-capacity 128 MB W25N01JW (EF BC 21) fails on Rev D pod", r > 0 && !S.vstore_on, "accepted half-capacity NAND");

	/* ----- 4b. Retired BUCK1 & charger config verification */
	sim_reset(); S.buck_status = 0x04; r = band_selftest_run();
	expect("retired nPM1300 BUCK1 found ON fails on Rev D pod", r > 0, "missed active BUCK1");
	sim_reset(); S.vterm_warm_reg = 8; r = band_selftest_run();
	expect("wrong warm VTERM (4.20 V instead of 4.10 V) fails", r > 0 && !S.chg_en, "accepted missing warm step");
	sim_reset(); S.dischg_msb = 207; S.dischg_lsb = 1; r = band_selftest_run();
	expect("wrong discharge limit (1 A instead of 200 mA) fails", r > 0 && !S.chg_en, "accepted 1 A discharge limit");

	/* ----- 5. DA7280 haptic driver, IDLE check, LRA/VLED interlock & ADXL367 */
	sim_reset(); S.haptic_rev = 0x00; r = band_selftest_run();
	expect("DA7280 wrong CHIP_REV fails", r > 0, "accepted wrong CHIP_REV");
	sim_reset(); S.haptic_ctl1 = 0x01; r = band_selftest_run();
	expect("DA7280 active OPERATION_MODE at boot fails", r > 0, "missed active haptic mode");
	sim_reset(); S.haptic_ctl1 = 0x08; r = band_selftest_run();
	expect("DA7280 STANDBY_EN (0x08, 0.8-1.0 mA) at boot fails haptic.mode",
	       r > 0, "accepted STANDBY_EN=1 instead of 0.36 uA IDLE");

	sim_reset();
	band_selftest_host_set_interlock(true, false, true); /* +VLED active */
	int il_vled = band_haptic_dro_pulse(0x40U, 10, false);
	band_selftest_host_set_interlock(true, true, false); /* VBUS present */
	int il_vbus = band_haptic_dro_pulse(0x40U, 10, true);
	band_selftest_host_set_interlock(true, false, false); /* battery, +VLED off */
	int il_ok = band_haptic_dro_pulse(0x40U, 5, false);
	int il_repass = band_selftest_run();
	expect("LRA/VLED interlock & IDLE return: blocks +VLED/VBUS, 0 STANDBY_EN, repass OK",
	       il_vled == -EBUSY && il_vbus == -EACCES && il_ok == 0 && il_repass == 0 &&
	       S.haptic_dro_starts == 1 && S.haptic_dro_on_vbus == 0 &&
	       (S.haptic_ctl1 & 0x0FU) == 0x00U && S.haptic_standby_en_writes == 0,
	       "LRA/VLED interlock failed, set STANDBY_EN, or broke next-pass haptic.mode");

	sim_reset(); S.f_accel_init = 1; int r1 = band_selftest_run(); S.f_accel_init = 0; int r2 = band_selftest_run();
	expect("ADXL367 init fails: stays failed on next pass until reset", r1 > 0 && r2 > 0, "reported failed driver working");
	sim_reset(); int ap1 = band_selftest_run(); int ap2 = band_selftest_run();
	expect("ADXL367 Pass 2+: SOFT_RESET issued once on Pass 1 only, stays in MEASURE on Pass 2",
	       ap1 == 0 && ap2 == 0 && S.accel_soft_resets == 1 && !S.accel_in_standby,
	       "re-issued SOFT_RESET on Pass 2+ or dropped ADXL367 into STANDBY");
	sim_reset(); S.accel_status = 0x81; r = band_selftest_run();
	expect("ADXL367 STATUS ERR_USER_REGS (b7) set fails accel.status",
	       r > 0, "missed ERR_USER_REGS fault");
	sim_reset(); S.accel_status2 = 0x80; r = band_selftest_run();
	expect("ADXL367 STATUS2 ERR_FUSE_REGS (b7) set fails accel.status",
	       r > 0, "missed ERR_FUSE_REGS fault");
	sim_reset(); S.accel_status2 = 0x40; r = band_selftest_run();
	expect("ADXL367 STATUS2 FUSE_REFRESH (b6) set fails accel.status",
	       r > 0, "missed FUSE_REFRESH fault");

	/* ----- 6. PMIC bus dead / driver unavailable */
	sim_reset(); S.pmic_dead = true; S.chg_en = true; S.vstore_on = true; r = band_selftest_run();
	expect("nPM1300 driver unavailable, chip answers: charger & +VSTORE forced off",
	       r > 0 && !S.chg_en && !S.vstore_on && S.vstore_starts == 0, "left rail or charger on");
	sim_reset(); S.pmic_dead = true; S.pmic_bus_dead = true; S.chg_en = true; r = band_selftest_run();
	expect("nPM1300 dead on bus: test fails, VLED inhibited, warns remove VBUS",
	       r > 0 && S.vled_asserts == 0 && S.saw_remove_vbus, "no remove VBUS warning or VLED asserted");

	sim_reset(); (void)band_selftest_run(); S.vstore_on = true; S.vled = true; S.avdd = true; sim_mcu_reset(); r = band_selftest_run();
	expect("MCU reset mid-measurement: next boot reconciles cleanly and passes",
	       !S.vled && !S.avdd && !S.vstore_on && S.afe_reads > 0 && S.flash_reads > 0, "failed reset recovery");

	/* ----- 7. nPM1300 charger safety */
#if !CHARGING
	sim_reset(); S.chg_en = true; r = band_selftest_run();
	expect("default build, charger on at boot: switched off before driver writes ISET",
	       !S.chg_en && S.chg_disable_cmds >= 1 && S.chg_enable_cmds == 0 && S.iset_written_while_enabled == 0 && r > 0,
	       "left enabled or wrote ISET while charging");
	sim_reset(); S.chg_en = true; S.charger_drv_dead = true; (void)band_selftest_run();
	expect("charger driver dead while charger on: forced off", !S.chg_en && S.chg_enable_cmds == 0, "left on");
	sim_reset(); S.chg_en = true; S.f_en_rd = 1; (void)band_selftest_run();
	expect("enable-state read fails: forced off and confirmed", !S.chg_en && S.chg_enable_cmds == 0, "left on");
	sim_reset(); (void)band_selftest_run();
	expect("default build never issues charger enable", S.chg_enable_cmds == 0 && !S.chg_en, "enabled");
#else
	sim_reset(); S.vbus_present = true; (void)band_selftest_run();
	expect("charging build, all conditions good: enabled once, VLED still inhibited",
	       S.chg_en && S.chg_enable_cmds == 1 && S.vled_asserts == 0, "enable or VLED inhibit failed");
	(void)band_selftest_run();
	expect(" ... second pass keeps charger on cleanly", S.chg_en && S.chg_enable_cmds == 1, "dropped or re-enabled");

	sim_reset(); S.chg_en = true; (void)band_selftest_run();
	expect("warm reset with charger on: off before ISET write, then re-enabled",
	       S.chg_en && S.iset_written_while_enabled == 0 && S.chg_disable_cmds >= 1 && S.chg_enable_cmds == 1,
	       "ISET written while enabled");

	sim_reset(); S.ntc_bypassed = true; (void)band_selftest_run();
	expect("NTC monitor bypassed: restored and confirmed before enabling", S.chg_en && !S.ntc_bypassed, "enabled bypassed");
	sim_reset(); S.ntc_bypassed = true; S.ntc_bypass_sticky = true; (void)band_selftest_run();
	expect("NTC bypass sticky: no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled bypassed");
	sim_reset(); S.f_dis_rd = 1; (void)band_selftest_run();
	expect("NTC monitor unreadable: no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled unknown");

	sim_reset(); (void)band_selftest_run();
	S.late_fault = S.err_ch_reads + 1; (void)band_selftest_run();
	expect("repeat pass, late fault: no re-enable, TASKRELEASEERR never written",
	       S.chg_enable_cmds == 1 && S.err_releases == 0 && S.chg_err == 0x04, "released error");
	sim_reset(); S.late_fault = 1; (void)band_selftest_run();
	expect("first pass, late fault: not enabled, TASKRELEASEERR never written",
	       !S.chg_en && S.err_releases == 0 && S.chg_err == 0x04, "enabled over fault");

	sim_reset(); S.temp_mc = 43000; (void)band_selftest_run();
	expect("pack at 43 C (> 42 C board limit): no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled hot");
	sim_reset(); S.temp_mc = 10500; (void)band_selftest_run();
	expect("pack at 10.5 C (< 11 C NTCCOLD): no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled cold");
	sim_reset(); S.f_temp_ch = 1; (void)band_selftest_run();
	expect("pack temp read fails: no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled");
	sim_reset(); S.chg_err = 0x04; (void)band_selftest_run();
	expect("latched charger error: no enable", !S.chg_en && S.chg_enable_cmds == 0 && S.chg_err == 0x04, "enabled");
	sim_reset(); S.chg_err_sensor = 0x01; (void)band_selftest_run();
	expect("BCHGERRSENSOR set: no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled");
	sim_reset(); S.vbatlow_chg = true; (void)band_selftest_run();
	expect("BCHGVBATLOWCHARGE set (without ALLOW_UVP_RECOVERY): no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled");
	sim_reset(); S.vbat_mv = 4400; (void)band_selftest_run();
	expect("pack 4.40 V: no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled");
	sim_reset(); S.vbat_mv = 0; (void)band_selftest_run();
	expect("no pack (0 V, without ALLOW_UVP_RECOVERY): no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled");
	sim_reset(); S.f_fetch = 1; (void)band_selftest_run();
	expect("charger sample fetch fails: no enable", !S.chg_en && S.chg_enable_cmds == 0, "enabled");
	sim_reset(); S.f_en_rd = 3; r = band_selftest_run();
	expect("enable confirmation read fails: switched back off", !S.chg_en && S.chg_enable_cmds == 1 && S.chg_disable_cmds >= 1 && r > 0, "left on");
	sim_reset(); S.chg_en = true; S.f_ntc_rd = 1; (void)band_selftest_run();
	expect("NTC window read fails while enabled: switched off", !S.chg_en && S.chg_enable_cmds == 0, "left on");
#endif
	}

	printf("%d of %d cases passed\n\n", total - failed, total);
	return failed ? 1 : 0;
#endif
}
