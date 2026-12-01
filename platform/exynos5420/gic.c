// SPDX-License-Identifier: BSD-3-Clause
/*
 * Minimal GIC driver (GIC-400, used as GICv2 without security extensions
 * from the non-secure side) for Exynos5420.  Only the boot CPU is used.
 */
#include <debug.h>
#include <reg.h>
#include <arch/arm.h>
#include <kernel/thread.h>
#include <platform/interrupts.h>
#include <platform/irqs.h>
#include <platform/iomap.h>
#include "exynos5420.h"

#define GICD		EXYNOS_GIC_DIST_BASE
#define GICC		EXYNOS_GIC_CPU_BASE

#define GICD_CTLR		(GICD + 0x000)
#define GICD_TYPER		(GICD + 0x004)
#define GICD_ISENABLER(n)	(GICD + 0x100 + 4 * (n))
#define GICD_ICENABLER(n)	(GICD + 0x180 + 4 * (n))
#define GICD_ICPENDR(n)		(GICD + 0x280 + 4 * (n))
#define GICD_IPRIORITYR(n)	(GICD + 0x400 + 4 * (n))
#define GICD_ITARGETSR(n)	(GICD + 0x800 + 4 * (n))
#define GICD_ICFGR(n)		(GICD + 0xC00 + 4 * (n))

#define GICC_CTLR		(GICC + 0x00)
#define GICC_PMR		(GICC + 0x04)
#define GICC_BPR		(GICC + 0x08)
#define GICC_IAR		(GICC + 0x0C)
#define GICC_EOIR		(GICC + 0x10)

struct ihandler {
	int_handler func;
	void *arg;
};

static struct ihandler handlers[NR_IRQS];
static unsigned nr_irqs;

void exynos_gic_init(void)
{
	unsigned i;
	uint32_t self;

	/* ITARGETSR0..7 are banked and read back the calling CPU's interface
	 * mask: on Exynos5420 the boot CPU need not be interface 0. */
	self = readl(GICD_ITARGETSR(0)) & 0xFF;
	if (!self)
		self = 0x01;
	self *= 0x01010101;

	nr_irqs = ((readl(GICD_TYPER) & 0x1F) + 1) * 32;
	if (nr_irqs > NR_IRQS)
		nr_irqs = NR_IRQS;

	writel(0, GICD_CTLR);

	for (i = 0; i < nr_irqs / 32; i++) {
		writel(0xFFFFFFFF, GICD_ICENABLER(i));
		writel(0xFFFFFFFF, GICD_ICPENDR(i));
	}
	for (i = 0; i < nr_irqs / 4; i++)
		writel(0xA0A0A0A0, GICD_IPRIORITYR(i));
	/* SPIs -> boot CPU, level triggered */
	for (i = 32 / 4; i < nr_irqs / 4; i++)
		writel(self, GICD_ITARGETSR(i));
	for (i = 32 / 16; i < nr_irqs / 16; i++)
		writel(0, GICD_ICFGR(i));

	writel(1, GICD_CTLR);

	writel(0xF0, GICC_PMR);
	writel(0, GICC_BPR);
	writel(1, GICC_CTLR);

	dprintf(INFO, "GIC: %u interrupt lines\n", nr_irqs);
}

status_t mask_interrupt(unsigned int vector)
{
	if (vector >= nr_irqs)
		return -1;
	writel(1u << (vector % 32), GICD_ICENABLER(vector / 32));
	return 0;
}

status_t unmask_interrupt(unsigned int vector)
{
	if (vector >= nr_irqs)
		return -1;
	writel(1u << (vector % 32), GICD_ISENABLER(vector / 32));
	return 0;
}

void register_int_handler(unsigned int vector, int_handler func, void *arg)
{
	if (vector >= NR_IRQS)
		panic("register_int_handler: vector %u out of range\n", vector);

	enter_critical_section();
	handlers[vector].func = func;
	handlers[vector].arg = arg;
	exit_critical_section();
}

enum handler_return platform_irq(struct arm_iframe *frame)
{
	enum handler_return ret = INT_NO_RESCHEDULE;
	uint32_t iar = readl(GICC_IAR);
	unsigned num = iar & 0x3FF;

	if (num >= 1020)
		return INT_NO_RESCHEDULE; /* spurious */

	if (num < NR_IRQS && handlers[num].func)
		ret = handlers[num].func(handlers[num].arg);
	else
		dprintf(CRITICAL, "unhandled irq %u\n", num);

	writel(iar, GICC_EOIR);
	return ret;
}

void platform_fiq(struct arm_iframe *frame)
{
	PANIC_UNIMPLEMENTED;
}
