/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef DT_BINDINGS_LK2ND_GPIO_EXYNOS_H
#define DT_BINDINGS_LK2ND_GPIO_EXYNOS_H

/*
 * Exynos pin numbers for the lk2nd "tlmm" (SoC pin controller) device.
 *   bits  0..2  pin in bank
 *   bits  3..10 bank offset / 0x20 inside its GPIO block
 *   bits 12..13 GPIO block 1..3, bases per platform (EXYNOS_GPIO_PARTn_BASE;
 *               Exynos4210: 0x11400000, 0x11000000, 0x03860000)
 * e.g. GPL0(6) = EXYNOS_GPIO(2, 0x0C0, 6)
 */
#define EXYNOS_GPIO(part, bank_off, pin) \
	(((part) << 12) | ((((bank_off) >> 5) & 0xFF) << 3) | ((pin) & 7))

#endif
