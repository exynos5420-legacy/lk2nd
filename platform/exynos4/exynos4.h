/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef __EXYNOS4_PRIV_H
#define __EXYNOS4_PRIV_H

#include <stdint.h>

struct exynos_fb {
	uint32_t base;		/* physical == virtual */
	uint32_t end;		/* exclusive */
	unsigned width, height, bpp;
	unsigned window;
	uint32_t wincon;
};

int exynos_fb_discover(struct exynos_fb *out);
int exynos_fbcon_init(void);
void exynos_fbcon_putc(char c);
void exynos_fbcon_set_color(uint32_t color);

void exynos_gic_init(void);
void exynos_timer_init(void);
uint64_t exynos_mct_read(void);

#endif
