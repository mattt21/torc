/*
 * Health Band firmware. For now the application is the boot self-test:
 * it runs once after reset, prints its result, and idles.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>

#include "selftest.h"

int main(void)
{
	/* Let the rails and the parts that reset with them settle, and give a
	 * terminal that was just opened time to attach.
	 */
	k_msleep(200);

	for (;;) {
		(void)band_selftest_run();

		if (CONFIG_BAND_SELFTEST_REPEAT_S == 0) {
			break;
		}
		k_sleep(K_SECONDS(CONFIG_BAND_SELFTEST_REPEAT_S));
	}

	return 0;
}
