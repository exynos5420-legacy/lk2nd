// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos5420 Multi-Core Timer (MCT): 64-bit global counter at 24 MHz,
 * global comparator 0 in auto-increment mode drives the LK tick through the
 * interrupt combiner (group 23 bit 3 -> GIC INTID 55, as Exynos5420Pkg
 * MctTimerDxe).
 */
#include <debug.h>
#include <reg.h>
#include <kernel/thread.h>
#include <platform/interrupts.h>
#include <platform/timer.h>
#include <platform/iomap.h>
#include <platform/debug.h>
#include "exynos5420.h"

#define MCT(x)			(EXYNOS_MCT_BASE + (x))
#define MCT_G_CNT_L		MCT(0x100)
#define MCT_G_CNT_U		MCT(0x104)
#define MCT_G_CNT_WSTAT		MCT(0x110)
#define MCT_G_COMP0_L		MCT(0x200)
#define MCT_G_COMP0_U		MCT(0x204)
#define MCT_G_COMP0_ADD_INCR	MCT(0x208)
#define MCT_G_TCON		MCT(0x240)
#define MCT_G_INT_CSTAT		MCT(0x244)
#define MCT_G_INT_ENB		MCT(0x248)
#define MCT_G_WSTAT		MCT(0x24C)

#define G_TCON_START		(1u << 8)
#define G_TCON_COMP0_AUTOINC	(1u << 1)
#define G_TCON_COMP0_EN		(1u << 0)

#define WSTAT_COMP0_L		(1u << 0)
#define WSTAT_COMP0_U		(1u << 1)
#define WSTAT_COMP0_ADD_INCR	(1u << 2)
#define WSTAT_TCON		(1u << 16)

/* Interrupt combiner: four groups per 0x10 block, 8 bits each; group N
 * drives GIC SPI N.  MCT G_COMP0 is group 23 bit 3 on Exynos5420. */
#define COMBINER_ENABLE_SET	0x0
#define COMBINER_ENABLE_CLEAR	0x4
#define COMBINER_REG(g, off)	(EXYNOS_COMBINER_BASE + ((g) >> 2) * 0x10 + (off))
#define COMBINER_BIT(g, b)	(1u << (((g) & 3) * 8 + (b)))
#define MCT_G0_COMBINER_BIT	COMBINER_BIT(EXYNOS_MCT_G0_COMBINER_GROUP, \
					     EXYNOS_MCT_G0_COMBINER_BIT)

#define TICKS_PER_MS		(EXYNOS_MCT_HZ / 1000)
#define TICKS_PER_US		(EXYNOS_MCT_HZ / 1000000)

static platform_timer_callback timer_cb;
static void *timer_arg;
static time_t timer_interval;

static void mct_write(uint32_t val, uint32_t reg, uint32_t wbit)
{
	unsigned tries = 0x10000;

	writel(val, reg);
	while (--tries)
		if (readl(MCT_G_WSTAT) & wbit) {
			writel(wbit, MCT_G_WSTAT);
			return;
		}
}

uint64_t exynos_mct_read(void)
{
	uint32_t hi, lo, hi2;

	hi2 = readl(MCT_G_CNT_U);
	do {
		hi = hi2;
		lo = readl(MCT_G_CNT_L);
		hi2 = readl(MCT_G_CNT_U);
	} while (hi != hi2);

	return ((uint64_t)hi << 32) | lo;
}

void exynos_timer_init(void)
{
	uint32_t tcon = readl(MCT_G_TCON);

	if (!(tcon & G_TCON_START))
		mct_write(tcon | G_TCON_START, MCT_G_TCON, WSTAT_TCON);
}

time_t current_time(void)
{
	return (time_t)(exynos_mct_read() / TICKS_PER_MS);
}

bigtime_t current_time_hires(void)
{
	return (bigtime_t)(exynos_mct_read() / TICKS_PER_US);
}

uint32_t platform_tick_rate(void)
{
	return EXYNOS_MCT_HZ;
}

void udelay(unsigned usecs)
{
	uint64_t end = exynos_mct_read() + (uint64_t)usecs * TICKS_PER_US;

	while (exynos_mct_read() < end)
		;
}

void mdelay(unsigned msecs)
{
	udelay(msecs * 1000);
}

static enum handler_return mct_irq(void *arg)
{
	writel(1, MCT_G_INT_CSTAT);
	return timer_cb(timer_arg, current_time());
}

status_t platform_set_periodic_timer(platform_timer_callback callback,
				     void *arg, time_t interval)
{
	uint64_t next;
	uint32_t incr = interval * TICKS_PER_MS;
	uint32_t tcon;

	enter_critical_section();

	timer_cb = callback;
	timer_arg = arg;
	timer_interval = interval;

	tcon = readl(MCT_G_TCON) & ~(G_TCON_COMP0_EN | G_TCON_COMP0_AUTOINC);
	mct_write(tcon, MCT_G_TCON, WSTAT_TCON);

	next = exynos_mct_read() + incr;
	mct_write((uint32_t)next, MCT_G_COMP0_L, WSTAT_COMP0_L);
	mct_write((uint32_t)(next >> 32), MCT_G_COMP0_U, WSTAT_COMP0_U);
	mct_write(incr, MCT_G_COMP0_ADD_INCR, WSTAT_COMP0_ADD_INCR);

	writel(1, MCT_G_INT_CSTAT);
	writel(1, MCT_G_INT_ENB);

	writel(MCT_G0_COMBINER_BIT,
	       COMBINER_REG(EXYNOS_MCT_G0_COMBINER_GROUP, COMBINER_ENABLE_SET));
	register_int_handler(EXYNOS_IRQ_MCT_G0, mct_irq, NULL);
	unmask_interrupt(EXYNOS_IRQ_MCT_G0);

	mct_write(tcon | G_TCON_START | G_TCON_COMP0_EN | G_TCON_COMP0_AUTOINC,
		  MCT_G_TCON, WSTAT_TCON);

	exit_critical_section();
	return 0;
}

void platform_uninit_timer(void)
{
	mask_interrupt(EXYNOS_IRQ_MCT_G0);
	writel(MCT_G0_COMBINER_BIT,
	       COMBINER_REG(EXYNOS_MCT_G0_COMBINER_GROUP, COMBINER_ENABLE_CLEAR));
	writel(0, MCT_G_INT_ENB);
	writel(1, MCT_G_INT_CSTAT);
	mct_write(readl(MCT_G_TCON) & ~(G_TCON_COMP0_EN | G_TCON_COMP0_AUTOINC),
		  MCT_G_TCON, WSTAT_TCON);
}

/* Stack protector seed: no TRNG wired up yet, use the 24 MHz counter. */
uintptr_t get_canary(void)
{
	uint64_t c = exynos_mct_read();

	return (uintptr_t)(c ^ (c >> 32) ^ 0xA5C3F00Du);
}
