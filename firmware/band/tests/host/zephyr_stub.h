/* Stand-ins for Zephyr / nRF Connect SDK declarations used by src/selftest.c
 * (Band Rev D host simulator). NOT the real API: only shapes and names.
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct device { const char *name; };
struct i2c_dt_spec { const struct device *bus; uint16_t addr; };
struct spi_dt_spec { const struct device *bus; };
struct gpio_dt_spec { const struct device *port; int pin; };
struct sensor_value { int32_t val1, val2; };
struct spi_buf { void *buf; size_t len; };
struct spi_buf_set { const struct spi_buf *buffers; size_t count; };
enum sensor_channel {
	SENSOR_CHAN_GAUGE_VOLTAGE, SENSOR_CHAN_GAUGE_TEMP, SENSOR_CHAN_DIE_TEMP,
	SENSOR_CHAN_GAUGE_DESIRED_CHARGING_CURRENT, SENSOR_CHAN_ACCEL_XYZ, SENSOR_CHAN_AMBIENT_TEMP,
	SENSOR_CHAN_NPM13XX_CHARGER_VBUS_STATUS, SENSOR_CHAN_NPM13XX_CHARGER_STATUS,
	SENSOR_CHAN_NPM13XX_CHARGER_ERROR
};
enum sensor_attribute { SENSOR_ATTR_CONFIGURATION };

extern const struct device dev_pmic, dev_ldsw2, dev_charger, dev_accel, dev_temp,
	dev_bus, dev_bus_a, dev_bus_click, dev_spi_afe, dev_spi_flash;

#define N_npm1300_pmic    1
#define N_npm1300_ldsw2   3
#define N_npm1300_charger 4
#define N_accel           5
#define N_skin_temp       6
#define N_haptic          7
#define N_as7058          8
#define N_flash_probe     9
#define N_as7058_click    10

#define DT_NODELABEL(x) N_##x
#define DT_PATH(x) 0
#define DT_BUS(x) 100
#define DT_REG_ADDR(x) ( \
	(x) == N_npm1300_pmic ? 0x6B : \
	(x) == N_accel        ? 0x1D : \
	(x) == N_skin_temp    ? 0x48 : \
	(x) == N_haptic       ? 0x4A : \
	(x) == N_as7058_click ? 0x55 : 0)

#define DEVICE_DT_GET(x) ( \
	(x) == N_npm1300_pmic    ? &dev_pmic : \
	(x) == N_npm1300_ldsw2   ? &dev_ldsw2 : \
	(x) == N_npm1300_charger ? &dev_charger : \
	(x) == N_accel           ? &dev_accel : \
	(x) == N_skin_temp       ? &dev_temp : \
	(x) == 100               ? &dev_bus_a : &dev_bus)

#define I2C_DT_SPEC_GET(x) {(x) == N_as7058_click ? &dev_bus_click : &dev_bus_a, DT_REG_ADDR(x)}
#define SPI_DT_SPEC_GET(x, y) {(x) == N_as7058 ? &dev_spi_afe : &dev_spi_flash}

enum pm_device_action { PM_DEVICE_ACTION_RESUME = 0, PM_DEVICE_ACTION_SUSPEND = 1 };

#define GPIO_PIN_avdd_en_gpios  1
#define GPIO_PIN_vled_en_gpios  2
#define GPIO_PIN_host_int_gpios 3
#define GPIO_PIN_int1_gpios     4
#define GPIO_PIN_int_gpios      5
#define GPIO_PIN_flash_cs_gpios 6
#define GPIO_DT_SPEC_GET(x, y) {&dev_bus, GPIO_PIN_##y}

#define SPI_OP_MODE_MASTER 0
#define SPI_WORD_SET(x)    0
#define SPI_TRANSFER_MSB   0
#define SPI_MODE_CPOL      1
#define GPIO_DISCONNECTED       0
#define GPIO_OUTPUT_INACTIVE    1
#define GPIO_INPUT              2
#define GPIO_INT_DISABLE        0
#define GPIO_INT_EDGE_TO_ACTIVE 1
#define BIT(n) (1U << (n))
#define BIT_MASK(n) (BIT(n) - 1U)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#define Z_XXXX1 Z_YYYY,
#define Z_IS_ENABLED3(ignore, val, ...) val
#define Z_IS_ENABLED2(one_or_two_args) Z_IS_ENABLED3(one_or_two_args 1, 0)
#define Z_IS_ENABLED1(x) Z_IS_ENABLED2(Z_XXXX##x)
#define IS_ENABLED(x) Z_IS_ENABLED1(x)
#define CONFIG_BOARD_TARGET "host-sim-band-d"

#define RESET_PIN            1
#define RESET_SOFTWARE       2
#define RESET_WATCHDOG       4
#define RESET_CPU_LOCKUP     8
#define RESET_DEBUG          16
#define RESET_LOW_POWER_WAKE 128
#define RESET_CLOCK          2048

int printk(const char *fmt, ...);
int vsnprintk(char *b, size_t n, const char *fmt, va_list ap);
int snprintk(char *b, size_t n, const char *fmt, ...);
int mfd_npm13xx_reg_read(const struct device *d, uint8_t base, uint8_t off, uint8_t *v);
int mfd_npm13xx_reg_read_burst(const struct device *d, uint8_t base, uint8_t off, uint8_t *v, size_t n);
int mfd_npm13xx_reg_write(const struct device *d, uint8_t base, uint8_t off, uint8_t v);
bool i2c_is_ready_dt(const struct i2c_dt_spec *s);
int i2c_read(const struct device *bus, uint8_t *b, uint32_t n, uint16_t addr);
int i2c_burst_read_dt(const struct i2c_dt_spec *s, uint8_t reg, uint8_t *b, uint32_t n);
int i2c_reg_read_byte_dt(const struct i2c_dt_spec *s, uint8_t reg, uint8_t *v);
int i2c_reg_write_byte_dt(const struct i2c_dt_spec *s, uint8_t reg, uint8_t v);
bool device_is_ready(const struct device *d);
int device_init(const struct device *d);
int hwinfo_get_reset_cause(uint32_t *c);
int hwinfo_clear_reset_cause(void);
int regulator_get_voltage(const struct device *d, int32_t *uv);
int sensor_sample_fetch(const struct device *d);
int sensor_channel_get(const struct device *d, enum sensor_channel c, struct sensor_value *v);
int sensor_attr_set(const struct device *d, enum sensor_channel c, enum sensor_attribute a,
		    const struct sensor_value *v);
int64_t sensor_value_to_milli(const struct sensor_value *v);
int32_t sensor_ms2_to_mg(const struct sensor_value *v);
int spi_transceive_dt(const struct spi_dt_spec *s, const struct spi_buf_set *tx, const struct spi_buf_set *rx);
bool spi_is_ready_dt(const struct spi_dt_spec *s);
bool gpio_is_ready_dt(const struct gpio_dt_spec *s);
int gpio_pin_configure_dt(const struct gpio_dt_spec *s, int flags);
int gpio_pin_set_dt(const struct gpio_dt_spec *s, int v);
int gpio_pin_get_dt(const struct gpio_dt_spec *s);
int gpio_pin_interrupt_configure_dt(const struct gpio_dt_spec *s, int flags);
int pm_device_action_run(const struct device *d, enum pm_device_action action);
int k_msleep(int ms);
uint16_t sys_get_be16(const uint8_t *p);
