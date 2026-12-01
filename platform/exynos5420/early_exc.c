// SPDX-License-Identifier: BSD-3-Clause
/*
 * Readable on-panel exception dump for the early vectors (early_debug.S).
 * Large 5x12 font at 3x straight into the bootloader framebuffer: needs
 * nothing but exynos_early_fb, so it works before the MMU or the console.
 */
#include <stdint.h>
#include "exynos5420.h"

extern unsigned font5x12[];	/* dev/fbcon/font5x12.h, via dev/fbcon */

struct exc_frame {
	uint32_t r[13];
	uint32_t lr, spsr, dfar, dfsr, ifar, ifsr, type;
};

#define W	2560		/* v1awifi BL framebuffer: 2560 px, 32 bpp */
#define S	5		/* font scale */
#define CW	(6 * S)
#define CH	(13 * S)
#define Y0	(EARLY_DEBUG_ROWS + 4)

static unsigned cx, cy;

static void px(unsigned x, unsigned y, uint32_t c)
{
	((volatile uint32_t *)exynos_early_fb)[y * W + x] = c;
}

static void ch(char c, uint32_t fg)
{
	const unsigned *g = font5x12 + (c - 32) * 2;
	unsigned x, y, sx, sy;

	for (y = 0; y < 13; y++)
		for (x = 0; x < 6; x++) {
			int on = 0;

			if (y < 12 && x < 5)
				on = (g[y / 6] >> ((y % 6) * 5 + x)) & 1;
			for (sy = 0; sy < S; sy++)
				for (sx = 0; sx < S; sx++)
					px(cx * CW + x * S + sx, Y0 + cy * CH + y * S + sy,
					   on ? fg : 0xFF000000);
		}
	if (++cx >= W / CW) {
		cx = 0;
		cy++;
	}
}

static void str(const char *s, uint32_t fg)
{
	while (*s) {
		if (*s == '\n') {
			cx = 0;
			cy++;
			s++;
			continue;
		}
		ch(*s++, fg);
	}
}

static void hex(uint32_t v)
{
	int i;

	for (i = 28; i >= 0; i -= 4)
		ch("0123456789ABCDEF"[(v >> i) & 0xF], 0xFFFFFF00);
}

static void reg(const char *name, uint32_t v)
{
	str(name, 0xFFFFFFFF);
	hex(v);
	str("  ", 0xFFFFFFFF);
}

void exynos_early_exc_dump(struct exc_frame *f)
{
	static const char *const names[] = {
		"RESET", "UNDEF", "SVC", "PREFETCH ABORT",
		"DATA ABORT", "RESERVED", "IRQ", "FIQ",
	};
	static const char dec[] = "r0 r1 r2 r3 r4 r5 r6 r7 r8 r9 r10r11r12";
	char nm[5] = { 0 };
	unsigned i;

	if (!exynos_early_fb)
		return;

	cx = cy = 0;
	str("EXCEPTION: ", 0xFFFF4040);
	str(f->type < 8 ? names[f->type] : "?", 0xFFFF4040);
	str("\n", 0);
	reg("lr  ", f->lr);
	reg("spsr", f->spsr);
	str("\n", 0);
	reg("dfar", f->dfar);
	reg("dfsr", f->dfsr);
	str("\n", 0);
	reg("ifar", f->ifar);
	reg("ifsr", f->ifsr);
	str("\n", 0);
	for (i = 0; i < 13; i++) {
		nm[0] = dec[i * 3];
		nm[1] = dec[i * 3 + 1];
		nm[2] = dec[i * 3 + 2];
		nm[3] = ' ';
		reg(nm, f->r[i]);
		if (i % 2 == 1)
			str("\n", 0);
	}
	str("\npc = lr-8 (abort) / lr-4 (undef, pabt)", 0xFF80C0FF);
}
