// SPDX-License-Identifier: BSD-3-Clause
/*
 * Continuous splash on Samsung Exynos4 FIMD: take over the window the
 * bootloader (sboot) left scanning out.  FIMD is a video-mode controller, so
 * there is nothing to trigger: writes to the buffer show up on the next
 * frame.  Discovery: platform/exynos4/fbcon_early.c.
 */
#include <debug.h>
#include <dev/fbcon.h>

#include "cont-splash.h"

struct exynos_fb {
	uint32_t base, end;
	unsigned width, height, bpp;
	unsigned window;
	uint32_t wincon;
};
int exynos_fb_discover(struct exynos_fb *out);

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

bool mdp_setup_refresh(struct fbcon_config *fb)
{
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
