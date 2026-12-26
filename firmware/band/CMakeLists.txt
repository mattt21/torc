# HealthKit band pod firmware (nRF Connect SDK application).
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# This directory holds the custom board (boards/healthkit/healthkit_band_d) and
# the shared devicetree include and local bindings (dts/). With sysbuild, also
# pass -DBOARD_ROOT=<this dir> on the west command line (see README.md).
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR})
list(APPEND DTS_ROOT ${CMAKE_CURRENT_LIST_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(healthkit_band)

target_sources(app PRIVATE
  src/main.c
  src/selftest.c
)
