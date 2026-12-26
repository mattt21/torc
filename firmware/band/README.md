# Firmware

Firmware for the Rev D board, built on Zephyr and Nordic's nRF Connect SDK. Today it is a hardware self-test: it powers each part of the band in a safe order, checks that every chip answers and behaves, and prints one clear `PASS` or `FAIL`. Bluetooth streaming, recording and algorithms come next.

| Guide | Use it to |
|---|---|
| [KIT_WIRING.md](KIT_WIRING.md) | Try the sensors on evaluation boards |
| [BRINGUP.md](BRINGUP.md) | Power up an assembled Rev D board for the first time |
| [PINMAP.md](PINMAP.md) | Look up pins, buses and addresses |

## Test without hardware

The self-test runs against simulated chips on your computer. It needs only a C compiler:

```sh
sh firmware/band/tests/host/run.sh
```

## Build

You need nRF Connect SDK v3.4.2 (Zephyr 4.4.2) and Zephyr SDK 1.0.1. The commands here assume one folder holding the workspace as `ws/`, the Zephyr SDK under `sdk/`, and a Python environment with `west` in `.venv/`. Adjust the paths if yours differ.

```sh
export NCS=$HOME/ncs-v3.4.2
export APP=$(git rev-parse --show-toplevel)/firmware/band
export ZEPHYR_SDK_INSTALL_DIR=$NCS/sdk/zephyr-sdk-1.0.1
cd $NCS/ws
```

**Rev D board**

```sh
$NCS/.venv/bin/west build -p always -b healthkit_band_d/nrf54l15/cpuapp $APP \
  -d /tmp/band-build-pod -- -DBOARD_ROOT=$APP
```

**Evaluation boards, stage 0:** optical sensor only

```sh
$NCS/.venv/bin/west build -p always -b nrf54l15dk/nrf54l15/cpuapp $APP \
  -d /tmp/band-build-dk-click -- -DBOARD_ROOT=$APP \
  -DEXTRA_CONF_FILE=boards/nrf54l15dk_click_only.conf \
  -DEXTRA_DTC_OVERLAY_FILE=boards/nrf54l15dk_click_only.overlay
```

**Evaluation boards, stage 1:** power and motion at 1.8 V

```sh
$NCS/.venv/bin/west build -p always -b nrf54l15dk/nrf54l15/cpuapp $APP \
  -d /tmp/band-build-dk-stage1 -- -DBOARD_ROOT=$APP \
  -DEXTRA_CONF_FILE=boards/nrf54l15dk_stage1_bus_a.conf \
  -DEXTRA_DTC_OVERLAY_FILE=boards/nrf54l15dk_stage1_bus_a.overlay
```

**Evaluation boards, stage 2:** everything together

```sh
$NCS/.venv/bin/west build -p always -b nrf54l15dk/nrf54l15/cpuapp $APP \
  -d /tmp/band-build-dk -- -DBOARD_ROOT=$APP
```

Flash with `$NCS/.venv/bin/west flash -d <build folder>`. Never flash the Rev D build onto evaluation boards: the two use different charger chips, and the wrong one would set the charge voltage 0.1 V too high.

## What the self-test checks

| Area | Checks |
|---|---|
| **Power** | The power chip answers, unused regulators are off, and the interrupt line works |
| **Charging** | Voltage, current and temperature limits read back correctly, the battery sensor is live, and charging stays off unless you turn it on |
| **Motion** | Identity, error flags, interrupt line and a reading near 1 g |
| **Skin temperature** *(Rev D)* | Identity and a plausible reading |
| **Haptics** *(Rev D)* | Identity and lowest-power idle mode |
| **Optical** | Identity before anything is written, then light-on against light-off readings, supply warnings and the interrupt line. On evaluation boards it also checks the second green, red and infrared channels |
| **Storage** *(Rev D)* | Power switches on, the 256 MB chip identifies itself, then power switches off fully |

Two safety rules are built in. The LED supply never turns on while a charger is connected. It also turns on last and off last, as the sensor's datasheet requires. A run that has to skip the optical test never reports `PASS`.

## Options for bench work

Add these to the Rev D build. They are all off by default. [BRINGUP.md](BRINGUP.md) explains when to use each one.

| Option | Effect |
|---|---|
| `-DCONFIG_BAND_SELFTEST_ENABLE_CHARGING=y` | Allows charging |
| `-DCONFIG_BAND_SELFTEST_ALLOW_UVP_RECOVERY=y` | Allows waking a fully drained battery. Needs charging on |
| `-DCONFIG_BAND_GATE5_ENTER_SHIP_MODE=y` | Enters the lowest-power shipping mode |
| `-DCONFIG_BAND_GATE6_VBUS_HOLD_MS=10000` | Holds the LED supply on for 10 seconds, to test plugging in a charger |
| `-DCONFIG_BAND_GATE6_STRESS_TEST=y` | Runs the LEDs and haptic motor together |

## Source

| Path | Contents |
|---|---|
| `src/selftest.c`, `src/regs.h` | The self-test and chip registers |
| `boards/` | Rev D board definition and evaluation board settings |
| `dts/` | Shared pin assignments and device bindings |
| `tests/host/` | Simulated chips and test cases |
