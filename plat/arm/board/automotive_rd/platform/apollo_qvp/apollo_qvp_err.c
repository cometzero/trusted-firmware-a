/*
 * Copyright (c) 2025, Arm Limited. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#if APOLLO_QVP_LEGACY_FATAL_WDOG
#include <drivers/arm/sbsa.h>
#endif
#include <plat/arm/common/plat_arm.h>

/*
 * Apollo QVP error handler
 */
void __dead2 plat_arm_error_handler(int err)
{
	console_flush();

#if APOLLO_QVP_LEGACY_FATAL_WDOG
	sbsa_wdog_refresh(SBSA_SECURE_WDOG_BASE);
#endif

	while (1) {
		wfi();
	}
}
