// SPDX-License-Identifier: BSD-3-Clause
/*
 * Continuous splash on Samsung Exynos FIMD: take over the window the
 * bootloader (sboot) left scanning out.  In video mode writes to the buffer
 * show up on the next frame.  Command-mode (i80 / MIPI-DSI command) panels,
 * e.g. the SM-T805 AMOLED, need a frame trigger after each update; the
 * platform provides exynos_fb_cmd_mode()/exynos_fb_trigger() for that.
 * Discovery: platform/exynos{4,5420}/fbcon_early.c.
 */
#include <debug.h>
#include <dev/fbcon.h>
#include <kernel/event.h>
#include <kernel/thread.h>

#include "cont-splash.h"

struct exynos_fb {
	uint32_t base, end;
	unsigned width, height, bpp;
	unsigned window;
	uint32_t wincon;
};
int exynos_fb_discover(struct exynos_fb *out);
int exynos_fb_cmd_mode(void);
void exynos_fb_trigger(void);

bool mdp_read_pipe_config(struct fbcon_config *fb)
{
	struct exynos_fb efb;

	if (exynos_fb_discover(&efb))
		return false;

	fb->base = (void *)efb.base;
	fb->width = efb.width;
	fb->height = efb.height;
	fb->stride = efb.width;
	fb->bpp = efb.bpp == 16 ? 16 : 32;
	fb->format = efb.bpp == 16 ? FB_FORMAT_RGB565 : FB_FORMAT_RGB888;

	dprintf(INFO, "Continuous splash: FIMD win%u %ux%u %ubpp @ %#08x\n",
		efb.window, fb->width, fb->height, fb->bpp, efb.base);
	return true;
}

__WEAK int exynos_fb_cmd_mode(void)
{
	return 0;
}

__WEAK void exynos_fb_trigger(void)
{
}

static event_t refresh_event;

/*
 * fbcon_flush() calls update_start() for every printed line, before it
 * cleans the cache: coalesce in a thread, trigger at most ~50 Hz, after the
 * caller had time to finish drawing.
 */
static int fimd_refresh_loop(void *data)
{
	while (true) {
		event_wait(&refresh_event);
		thread_sleep(20);
		exynos_fb_trigger();
	}
	return 0;
}

static void fimd_signal_refresh(void)
{
	event_signal(&refresh_event, false);
}

bool mdp_setup_refresh(struct fbcon_config *fb)
{
	thread_t *thr;

	if (!exynos_fb_cmd_mode())
		return true;

	dprintf(INFO, "cont-splash: FIMD i80 command mode, SW frame trigger\n");
	event_init(&refresh_event, false, EVENT_FLAG_AUTOUNSIGNAL);
	thr = thread_create("display-refresh", fimd_refresh_loop, fb,
			    HIGH_PRIORITY, DEFAULT_STACK_SIZE);
	if (!thr) {
		dprintf(CRITICAL, "Failed to create display-refresh thread\n");
		return true;
	}
	thread_resume(thr);
	fb->update_start = fimd_signal_refresh;
	return true;
}

/*
 * The MDP format/relocation helpers have no FIMD equivalent yet: the window
 * keeps the format and address sboot programmed (32bpp, 0x5EC00000), which
 * is also what the kernel is told via s3cfb.bootloaderfb / simplefb.
 */
void mdp_set_rgb565(struct fbcon_config *fb)		{ }
void mdp_set_xrgb8888(struct fbcon_config *fb)		{ }
void mdp_enable_autorefresh(struct fbcon_config *fb)	{ }
void mdp_relocate(struct fbcon_config *fb, void *target)
{
	dprintf(INFO, "cont-splash: FIMD relocation not supported, keeping %p\n",
		fb->base);
}
