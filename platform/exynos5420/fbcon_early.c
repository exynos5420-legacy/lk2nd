// SPDX-License-Identifier: BSD-3-Clause
/*
 * Early panel console for Exynos5420 (SM-P900 v1awifi).
 *
 * The Samsung bootloader leaves FIMD0 + the panel running with its splash
 * buffer in DRAM.  We find that buffer from the FIMD window registers (same
 * logic as Exynos441xPkg FrameBufferConfigLib) and draw text into it.
 *
 * Design choices for speed on this SoC:
 *  - the FB is mapped Normal non-cacheable (see platform.c), so no cache
 *    maintenance is needed and stores are buffered;
 *  - no scrolling (a memmove of 4 MiB uncached is seconds): the console wraps
 *    to the top and always clears the line it is about to write plus a
 *    marker line below it, so the newest output is easy to spot.
 */
#include <debug.h>
#include <reg.h>
#include <string.h>
#include <platform/iomap.h>
#include "exynos5420.h"
extern unsigned font5x12[];	/* dev/fbcon/font5x12.h, via dev/fbcon */

#define S3C_VIDCON0		0x0000
#define S3C_VIDTCON2		0x0018
#define S3C_WINCON(x)		(0x0020 + ((x) * 4))
#define S3C_VIDADD0B0(x)	(0x00A0 + ((x) * 8))
#define S3C_VIDADD1B0(x)	(0x00D0 + ((x) * 8))
/*
 * CPU (i80) interface: the SM-T805 AMOLED runs in MIPI-DSI command mode, so
 * FIMD only sends a frame when triggered (sboot arms the TE hardware trigger
 * and sends its logo once).  Exynos5 keeps TRIGCON in the timing block at
 * +0x20000; TRGMODE + SWTRGCMD (self-clearing) push one frame.
 */
#define S3C_I80IFCONA0		0x01B0
#define S3C_I80IF_EN		(1 << 0)
#define EXYNOS5_TIMING_BASE	0x20000
#define S3C_TRIGCON		0x01A4
#define S3C_TRGMODE_ENABLE	(1 << 0)
#define S3C_SWTRGCMD_ENABLE	(1 << 1)

#define FONT_W		5
#define FONT_H		12
#define SCALE		3
#define CELL_W		((FONT_W + 1) * SCALE)
#define CELL_H		(FONT_H * SCALE)

static struct exynos_fb fb;
static unsigned cols, rows, cx, cy;
static int fb_tried;
static uint32_t fg = 0xFFFFFFFF, bg = 0xFF000000, mark = 0xFF00A0FF;

static unsigned bppmode_bytes(uint32_t m)
{
	switch (m) {
	case 0x5: case 0x7: case 0xE:
		return 2;
	case 0x8: case 0x9: case 0xB:
		return 3; /* stored in 4 bytes on Exynos */
	case 0xA: case 0xC: case 0xD:
		return 4;
	default:
		return 0;
	}
}

int exynos_fb_discover(struct exynos_fb *out)
{
	uint32_t base = EXYNOS_FIMD1_BASE;
	unsigned w = 2560, h = 1600;
	unsigned win;

	if (fb_tried) {
		if (out && fb.base)
			*out = fb;
		return fb.base ? 0 : -1;
	}
	fb_tried = 1;

	if (readl(base + S3C_VIDCON0) & 3) {
		uint32_t t2 = readl(base + S3C_VIDTCON2);
		unsigned W = (t2 & 0x7FF) + 1, H = ((t2 >> 11) & 0x7FF) + 1;

		if (W >= 320 && W <= 2048 && H >= 320 && H <= 2048) {
			w = W;
			h = H;
		}
	}

	for (win = 0; win < 5; win++) {
		uint32_t wincon = readl(base + S3C_WINCON(win));
		uint32_t start, end, diff;
		unsigned bytes = 0, cand;

		if (!(wincon & 1))
			continue;
		start = readl(base + S3C_VIDADD0B0(win));
		end = readl(base + S3C_VIDADD1B0(win));
		if (start < EXYNOS_DRAM_BASE || start >= 0xE0000000 || end <= start)
			continue;
		diff = end - start;

		/* Pick the bytes/pixel whose stride tiles the buffer (1..4 frames) */
		for (cand = 4; cand >= 2; cand--) {
			unsigned lines = diff / (w * cand), f;

			for (f = 1; f <= 4; f++)
				if (lines + 2 >= f * h && lines <= f * h + 2)
					break;
			if (f > 4)
				continue;
			if (bppmode_bytes((wincon >> 2) & 0xF) == cand || !bytes)
				bytes = cand;
			if (bppmode_bytes((wincon >> 2) & 0xF) == cand)
				break;
		}
		if (!bytes)
			bytes = bppmode_bytes((wincon >> 2) & 0xF);
		if (bytes == 3 || bytes < 2)
			bytes = 4;

		fb.base = start;
		fb.end = end + 4;
		fb.width = w;
		fb.height = h;
		fb.bpp = bytes * 8;
		fb.window = win;
		fb.wincon = wincon;
		break;
	}

	if (!fb.base && exynos_early_fb) {
		/* C discovery disagreed with the asm scan: trust the asm one
		 * with the v1awifi panel defaults, and flag it (yellow mark 5). */
		fb.base = exynos_early_fb;
		fb.width = 2560;
		fb.height = 1600;
		fb.bpp = 32;
		fb.end = fb.base + 2560 * 1600 * 4;
		fb.window = 0xFF;
		early_mark(5, MARK_WARN);
	} else if (fb.base) {
		early_mark(5, MARK_OK);
	} else {
		early_mark(5, MARK_FAIL);
	}

	if (out && fb.base)
		*out = fb;
	return fb.base ? 0 : -1;
}

static inline void put_px(unsigned x, unsigned y, uint32_t c)
{
	if (fb.bpp == 32)
		((volatile uint32_t *)fb.base)[y * fb.width + x] = c;
	else
		((volatile uint16_t *)fb.base)[y * fb.width + x] =
			((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F);
}

static void fill_rows(unsigned y0, unsigned n, uint32_t c)
{
	unsigned y, x;

	for (y = y0; y < y0 + n && y < fb.height; y++)
		for (x = 0; x < fb.width; x++)
			put_px(x, y, c);
}

static void draw_glyph(unsigned col, unsigned row, char ch)
{
	const unsigned *g = font5x12 + (ch - 32) * 2;
	unsigned px = col * CELL_W, py = EARLY_DEBUG_ROWS + row * CELL_H;
	unsigned half, y, x, sx, sy;

	for (half = 0; half < 2; half++) {
		unsigned data = g[half];

		for (y = 0; y < FONT_H / 2; y++) {
			for (x = 0; x < FONT_W; x++, data >>= 1) {
				uint32_t c = (data & 1) ? fg : bg;

				for (sy = 0; sy < SCALE; sy++)
					for (sx = 0; sx < SCALE; sx++)
						put_px(px + x * SCALE + sx,
						       py + (half * 6 + y) * SCALE + sy, c);
			}
		}
	}
}

int exynos_fb_cmd_mode(void)
{
	return !!(readl(EXYNOS_FIMD1_BASE + S3C_I80IFCONA0) & S3C_I80IF_EN);
}

/* Push the current buffer to a command-mode panel (no-op in video mode) */
void exynos_fb_trigger(void)
{
	uint32_t trig = EXYNOS_FIMD1_BASE + EXYNOS5_TIMING_BASE + S3C_TRIGCON;

	if (!exynos_fb_cmd_mode())
		return;
	writel(readl(trig) | S3C_TRGMODE_ENABLE | S3C_SWTRGCMD_ENABLE, trig);
}

static void new_line(void)
{
	cx = 0;
	if (++cy >= rows)
		cy = 0;
	/* clear the line we're about to use and put a marker below it */
	fill_rows(EARLY_DEBUG_ROWS + cy * CELL_H, CELL_H, bg);
	if (cy + 1 < rows)
		fill_rows(EARLY_DEBUG_ROWS + (cy + 1) * CELL_H, 2, mark);
	exynos_fb_trigger();
}

void exynos_fbcon_putc(char c)
{
	if (!cols)
		return;
	if (c == '\n') {
		new_line();
		return;
	}
	if (c == '\r') {
		cx = 0;
		return;
	}
	if ((unsigned char)c < 32 || (unsigned char)c > 127)
		c = '?';
	if (cx >= cols)
		new_line();
	draw_glyph(cx++, cy, c);
}

void exynos_fbcon_set_color(uint32_t color)
{
	fg = color;
}

int exynos_fbcon_init(void)
{
	if (cols)
		return 0;
	if (exynos_fb_discover(NULL))
		return -1;

	cols = fb.width / CELL_W;
	rows = (fb.height - EARLY_DEBUG_ROWS) / CELL_H;
	cx = cy = 0;
	/* Rows above EARLY_DEBUG_ROWS keep the asm stripe/post codes. */
	fill_rows(EARLY_DEBUG_ROWS, fb.height - EARLY_DEBUG_ROWS, bg);
	fill_rows(EARLY_DEBUG_ROWS + CELL_H, 2, mark);
	early_mark(6, MARK_OK);
	return 0;
}
