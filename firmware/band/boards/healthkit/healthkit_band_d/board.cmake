# SPDX-License-Identifier: Apache-2.0
# The pod has no on-board debugger. It is programmed via Tag-Connect TC2030-NL
# (J501) from the nRF54L15 DK "debug out" connector, so the runners match the DK.

board_runner_args(jlink "--device=nRF54L15_M33" "--speed=4000")

include(${ZEPHYR_BASE}/boards/common/nrfutil.board.cmake)
include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)
