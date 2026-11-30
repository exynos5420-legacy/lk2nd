/* SPDX-License-Identifier: BSD-3-Clause */
/* No MPM sleep clock / IMEM on Exynos: boot stats are no-ops. */
#ifndef __BOOT_STATS_H
#define __BOOT_STATS_H

enum bs_entry {
	BS_BL_START = 0,
	BS_KERNEL_ENTRY,
	BS_SPLASH_SCREEN_DISPLAY,
	BS_KERNEL_LOAD_TIME,
	BS_KERNEL_LOAD_START,
	BS_KERNEL_LOAD_DONE,
	BS_DTB_OVERLAY_START,
	BS_DTB_OVERLAY_END,
	BS_MAX,
};

static inline void bs_set_timestamp(enum bs_entry bs_id) { (void)bs_id; }

#endif
