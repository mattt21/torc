/* SPDX-License-Identifier: Apache-2.0 */

#ifndef BAND_SELFTEST_H_
#define BAND_SELFTEST_H_

#include <stdbool.h>
#include <stdint.h>

/* Run every check once and print one line per item.
 * Returns 0 when nothing failed and nothing had to be skipped.
 */
int band_selftest_run(void);

/* Runtime Gate 6 safety guard: while +VLED (TPS612994 4.5 V boost) is active,
 * re-read nPM1300 VBUSINSTATUS and immediately execute the AS7058A DS001077
 * Table 4 shutdown sequence (AVDD_EN=0 -> >=5 ms active discharge -> VLED_EN=0)
 * if VBUS is present or unreadable.
 * Returns 0 if safe to continue, -ECANCELED on VBUS insertion, -EIO on error.
 */
int band_afe_vbus_guard(void);

/* Runtime LRA/VLED interlock + Gate 6.2 DRO haptic pulse helper:
 *   - Hard-blocked (-EACCES) whenever VBUS is present or VBUS status is unknown.
 *   - Normal runtime (allow_during_vled == false): blocked (-EBUSY) whenever
 *     +VLED (TPS612994 boost) is active so U9 + DA7280 never exceed nPM1300
 *     200 mA IBATLIMLOW.
 *   - Gate 6.2 stress mode (allow_during_vled == true): drives a short
 *     conservative LRA DRO pulse (always restored to 0.36 uA IDLE:
 *     TOP_CTL1[3:0]==0, STANDBY_EN=0) while polling band_afe_vbus_guard()
 *     each 1 ms.
 */
int band_haptic_dro_pulse(uint8_t override_val, uint32_t duration_ms, bool allow_during_vled);

#endif /* BAND_SELFTEST_H_ */
