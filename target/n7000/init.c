// SPDX-License-Identifier: BSD-3-Clause
#include <debug.h>
#include <target.h>

void target_early_init(void)
{
}

void target_init(void)
{
	dprintf(INFO, "target_init: Samsung Galaxy Note GT-N7000\n");
}
