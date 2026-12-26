#!/bin/sh
# Host test of the self-test's control flow: firmware/band/tests/host/run.sh
# Needs only a C compiler. Builds src/selftest.c against stand-in headers and the simulated devices in sim.c
# across default pod, CHARGING pod, UVP recovery (Gate 1C), Gate 6 hold, Gate 5.4 ship mode,
# Gate 6.2 stress (LED+LRA), and all 3 DK kits stages. Exit status 0 = every case passed.
set -e
HERE=$(cd "$(dirname "$0")" && pwd); SRC="$HERE/../../src"; B=$(mktemp -d)
mkdir -p "$B/zephyr/drivers/mfd" "$B/zephyr/drivers/sensor" "$B/zephyr/pm" "$B/zephyr/sys"
for h in device.h devicetree.h kernel.h pm/device.h drivers/gpio.h drivers/hwinfo.h drivers/i2c.h drivers/mfd/npm13xx.h drivers/regulator.h \
         drivers/sensor.h drivers/sensor/npm13xx_charger.h drivers/spi.h sys/byteorder.h sys/printk.h sys/util.h; do
  echo '#include "zephyr_stub.h"' > "$B/zephyr/$h"
done
CFLAGS="-std=c11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable -Wno-missing-field-initializers -Wno-unused-function"
rc=0
for chg in 0 1; do
  ${CC:-cc} $CFLAGS \
    $( [ $chg = 1 ] && echo -DCONFIG_BAND_SELFTEST_ENABLE_CHARGING=1 ) \
    -DCONFIG_BAND_FLASH_FITTED=1 -DCONFIG_BAND_POD_PPG_REQUIRE_DELTA=1 -DBAND_HOST_TEST=1 \
    -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/t$chg"
  "$B/t$chg" || rc=1
done
# Pod UVP recovery build (Gate 1C: guarded BCHGVBATLOWCHARGE).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_SELFTEST_ENABLE_CHARGING=1 -DCONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY=1 \
  -DCONFIG_BAND_FLASH_FITTED=1 -DCONFIG_BAND_POD_PPG_REQUIRE_DELTA=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/tuvp"
"$B/tuvp" || rc=1
# Pod Gate 6 hold build (non-zero CONFIG_BAND_GATE6_VBUS_HOLD_MS).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_GATE6_VBUS_HOLD_MS=10 \
  -DCONFIG_BAND_FLASH_FITTED=1 -DCONFIG_BAND_POD_PPG_REQUIRE_DELTA=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/tg6h"
"$B/tg6h" || rc=1
# Pod Gate 5.4 ship-mode build (guarded nPM1300 SHIP 0x0B:0x02=1).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_GATE5_ENTER_SHIP_MODE=1 \
  -DCONFIG_BAND_FLASH_FITTED=1 -DCONFIG_BAND_POD_PPG_REQUIRE_DELTA=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/tship"
"$B/tship" || rc=1
# Pod Gate 6.2 stress build (coincident LED1 + DA7280 LRA DRO).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_GATE6_STRESS_TEST=1 \
  -DCONFIG_BAND_FLASH_FITTED=1 -DCONFIG_BAND_POD_PPG_REQUIRE_DELTA=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/tg6s"
"$B/tg6s" || rc=1
# The kits build (DK + nPM1304-EK + MIKROE-6851 Click I2C 0x55 3-cycle + multi-LED PPG FIFO test).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_TARGET_KITS=1 -DCONFIG_BAND_HOST_NPM1304=1 -DCONFIG_BAND_CLICK_PPG_CYCLES=3 -DCONFIG_BAND_CLICK_MULTI_LED=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/tk"
"$B/tk" || rc=1
# The Stage 1 Bus-A-only kits build (1.8 V nPM1304-EK + ADXL367, Click disconnected).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_TARGET_KITS=1 -DCONFIG_BAND_KITS_BUS_A_ONLY=1 -DCONFIG_BAND_HOST_NPM1304=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/ts1"
"$B/ts1" || rc=1
# The Click-only kits build (DK + Click only: no nPM1304-EK, no charger, no cell, 3x Green + G2/Red/IR).
${CC:-cc} $CFLAGS \
  -DCONFIG_BAND_TARGET_KITS=1 -DCONFIG_BAND_KITS_CLICK_ONLY=1 -DCONFIG_BAND_CLICK_PPG_CYCLES=3 -DCONFIG_BAND_CLICK_MULTI_LED=1 -DBAND_HOST_TEST=1 \
  -I"$B" -I"$HERE" -I"$SRC" "$SRC/selftest.c" "$HERE/sim.c" -o "$B/tco"
"$B/tco" || rc=1
exit $rc
