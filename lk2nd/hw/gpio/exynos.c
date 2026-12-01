// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos SoC GPIO as the lk2nd "tlmm" supplier.  Pin encoding:
 * dt-bindings/lk2nd/gpio-exynos.h.  Bank layout (CON/DAT/PUD/DRV at
 * 0x0/0x4/0x8/0xC, 4-bit CON fields): Linux gpio-samsung / pinctrl-exynos.
 */
#include <bits.h>
#include <debug.h>
#include <reg.h>
#include <stdint.h>

#include <lk2nd/hw/gpio.h>
#include <platform/iomap.h>

#include "supplier.h"

/* GPIO blocks 1..3 of the pin encoding; platforms override in iomap.h */
#ifndef EXYNOS_GPIO_PART1_BASE
#define EXYNOS_GPIO_PART1_BASE	0x11400000	/* Exynos4210 */
#define EXYNOS_GPIO_PART2_BASE	0x11000000
#define EXYNOS_GPIO_PART3_BASE	0x03860000
#endif

static const uint32_t part_base[4] = {
	0, EXYNOS_GPIO_PART1_BASE, EXYNOS_GPIO_PART2_BASE, EXYNOS_GPIO_PART3_BASE,
};

#define EX_PIN(n)	((n) & 7)
#define EX_BANK(n)	(part_base[((n) >> 12) & 3] + (((n) >> 3) & 0xFF) * 0x20)

#define CON(n)		(EX_BANK(n) + 0x0)
#define DAT(n)		(EX_BANK(n) + 0x4)
#define PUD(n)		(EX_BANK(n) + 0x8)

#define CON_IN		0x0
#define CON_OUT		0x1
#define PUD_NONE	0x0
#define PUD_DOWN	0x1
#define PUD_UP		0x3

static void rmw(uint32_t reg, uint32_t mask, uint32_t val)
{
	writel((readl(reg) & ~mask) | val, reg);
}

void exynos_gpio_cfg(uint32_t num, unsigned func, unsigned pud)
{
	unsigned p = EX_PIN(num);

	rmw(PUD(num), 3u << (p * 2), pud << (p * 2));
	rmw(CON(num), 0xFu << (p * 4), func << (p * 4));
}

int lk2nd_gpio_tlmm_config(uint32_t num, int flags)
{
	unsigned pud = PUD_NONE;

	if (!part_base[(num >> 12) & 3])
		return -1;

	if (flags & GPIO_PULL_UP)
		pud = PUD_UP;
	else if (flags & GPIO_PULL_DOWN)
		pud = PUD_DOWN;

	lk2nd_gpio_tlmm_set(num, !!(flags & GPIOL_FLAGS_ASSERTED));
	exynos_gpio_cfg(num, (flags & GPIOL_FLAGS_OUT) ? CON_OUT : CON_IN, pud);
	return 0;
}

void lk2nd_gpio_tlmm_output_enable(uint32_t num, bool oe)
{
	unsigned p = EX_PIN(num);

	rmw(CON(num), 0xFu << (p * 4), (oe ? CON_OUT : CON_IN) << (p * 4));
}

void lk2nd_gpio_tlmm_set(uint32_t num, bool on)
{
	unsigned p = EX_PIN(num);

	rmw(DAT(num), 1u << p, (on ? 1u : 0) << p);
}

bool lk2nd_gpio_tlmm_get(uint32_t num)
{
	return (readl(DAT(num)) >> EX_PIN(num)) & 1;
}

/* No Qualcomm PMIC GPIOs on Exynos boards */
int lk2nd_gpio_pmic_config(uint32_t num, int flags)		{ return -1; }
int lk2nd_gpio_pmic_set_dir(uint32_t num, bool oe, bool on)	{ return -1; }
void lk2nd_gpio_pmic_set(uint32_t num, bool on)			{ }
bool lk2nd_gpio_pmic_get(uint32_t num)				{ return false; }
bool lk2nd_gpio_pmic_pon_get(uint32_t num)			{ return false; }
