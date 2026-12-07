// SPDX-License-Identifier: BSD-3-Clause
/*
 * Put the MAX77888 MUIC D+/D- switch back on AP USB before the DWC3 comes up.
 * Its path survives reboots (until battery removal), so a kernel that left it on
 * UART/open otherwise leaves fastboot dead with no way back short of opening the tab.
 */
#include <debug.h>
#include <reg.h>
#include <platform/timer.h>
#include <platform/iomap.h>

#define MUIC_MMIO_RD(a)		readl(a)
#define MUIC_MMIO_WR(a, v)	writel((v), (a))
#define MUIC_UDELAY(us)		udelay(us)
#define MUIC_GPB_BASE		EXYNOS_GPIO_PART3_BASE
#include "muic_max77888.h"

void exynos5420_muic_usb(void)
{
	uint8_t before = 0, after = 0;
	int r = muic_set_path(MUIC_CTRL1_AP_USB, &before, &after);

	if (r)
		dprintf(CRITICAL, "muic: AP USB path failed (ctrl1 %02x -> %02x)\n", before, after);
	else
		dprintf(INFO, "muic: AP USB path (ctrl1 %02x -> %02x)\n", before, after);
	if (!r && (before & MUIC_CTRL1_SW_MASK) != MUIC_CTRL1_AP_USB)
		mdelay(100);	/* let the host see the D+ pull-up only after the switch settles */
}
