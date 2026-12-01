// SPDX-License-Identifier: BSD-3-Clause
/*
 * Debug output for Exynos5420: every character goes to the panel console and,
 * with WITH_DEBUG_LOG_BUF (set by lk2nd/project/base.mk), into the same RAM
 * log msm_shared/debug.c keeps, so lk2nd's "fastboot oem log" works
 * unchanged.  UART2 is not wired to an accessible port on the v1awifi.
 */
#include <debug.h>
#include <string.h>
#include <compiler.h>
#include <platform.h>
#include <platform/debug.h>
#include <dev/fbcon.h>
#include "exynos5420.h"

#if WITH_DEBUG_LOG_BUF

#ifndef LK_LOG_BUF_SIZE
#define LK_LOG_BUF_SIZE		32768
#endif
#define LK_LOG_COOKIE		0x474f4c52 /* "RLOG" */

/* Same layout/cookie as msm_shared/debug.c.  Statically initialised (in
 * .data) so it already works before debug_init(). */
static struct lk_log {
	struct {
		unsigned cookie;
		unsigned max_size;
		unsigned size_written;
		unsigned idx;
	} header;
	char data[LK_LOG_BUF_SIZE];
} log = {
	.header = {
		.cookie = LK_LOG_COOKIE,
		.max_size = LK_LOG_BUF_SIZE,
	},
};

static void log_putc(char c)
{
	log.data[log.header.idx++] = c;
	log.header.size_written++;
	if (unlikely(log.header.idx >= log.header.max_size))
		log.header.idx = 0;
}

unsigned log_copy(void *dst)
{
	if (log.header.size_written >= log.header.max_size) {
		unsigned tail = log.header.max_size - log.header.idx;

		memcpy(dst, &log.data[log.header.idx], tail);
		memcpy((char *)dst + tail, log.data, log.header.idx);
		return log.header.max_size;
	}
	memcpy(dst, log.data, log.header.idx);
	return log.header.idx;
}
#endif /* WITH_DEBUG_LOG_BUF */

void debug_init(void)
{
}

void _dputc(char c)
{
#if WITH_DEBUG_LOG_BUF
	log_putc(c);
#endif
	/*
	 * Until lk2nd's cont-splash fbcon takes the panel (display init), log
	 * to the early panel console.  Afterwards the panel belongs to the
	 * lk2nd menu; logs only go there with DEBUG_FBCON=1 (as upstream) and
	 * are always in the RAM log ("fastboot oem log").
	 */
	if (!fbcon_display())
		exynos_fbcon_putc(c);
#if WITH_DEBUG_FBCON
	else
		fbcon_putc(c, 0);
#endif
}

int dgetc(char *c, bool wait)
{
	return -1;
}

void platform_halt(void)
{
	exynos_fbcon_set_color(0xFFFF0000);
	dprintf(ALWAYS, "HALT: spinning forever...\n");
	for (;;)
		;
}
