// SPDX-License-Identifier: BSD-3-Clause
/*
 * Debug output for Exynos4: every character goes to the panel console and
 * into a RAM ring (read back later with "fastboot oem log").  The GT-N7000
 * has no accessible UART, so the panel is the primary sink.
 */
#include <debug.h>
#include <string.h>
#include <compiler.h>
#include <platform.h>
#include <platform/debug.h>
#include "exynos4.h"

#ifndef LK_LOG_BUF_SIZE
#define LK_LOG_BUF_SIZE		32768
#endif
#define LK_LOG_COOKIE		0x474f4c52 /* "RLOG" */

/* Statically initialised: usable before debug_init() and before .bss clear
 * matters (lives in .data). */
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

void debug_init(void)
{
}

void _dputc(char c)
{
	log_putc(c);
	exynos_fbcon_putc(c);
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
