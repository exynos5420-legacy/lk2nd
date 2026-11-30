/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Exynos4210 (GT-N7000) physical memory map.
 * Values cross-checked against Exynos441xPkg (CommonDsc.dsc.inc) which
 * boots on this phone.
 */
#ifndef __PLATFORM_EXYNOS4_IOMAP_H
#define __PLATFORM_EXYNOS4_IOMAP_H

#define EXYNOS4_DRAM_BASE	0x40000000
/* 1 GiB fitted; the top 64 MiB are left alone for the Samsung BL (as EDK2). */
#define EXYNOS4_DRAM_SIZE	0x3C000000

#define EXYNOS4_PERIPH_BASE	0x00000000
#define EXYNOS4_PERIPH_SIZE	0x40000000

#define EXYNOS4_CHIPID_BASE	0x10000000
#define EXYNOS4_PMU_BASE	0x10020000
#define EXYNOS4_MCT_BASE	0x10050000
#define EXYNOS4_WDT_BASE	0x10060000
#define EXYNOS4_GIC_CPU_BASE	0x10480000
#define EXYNOS4_GIC_DIST_BASE	0x10490000
#define EXYNOS4_PL310_BASE	0x10502000
#define EXYNOS4_FIMD0_BASE	0x11C00000
#define EXYNOS4_UART0_BASE	0x13800000

/* PMU */
#define EXYNOS4_PMU_SWRESET	(EXYNOS4_PMU_BASE + 0x0400)
#define EXYNOS4_PMU_INFORM2	(EXYNOS4_PMU_BASE + 0x0808)
#define EXYNOS4_PMU_INFORM3	(EXYNOS4_PMU_BASE + 0x080C)

/* MCT global timer is clocked straight from XusbXTI/fin_pll */
#define EXYNOS4_MCT_HZ		24000000

/* GIC INTIDs (SPI n = INTID n + 32) */
#define EXYNOS4_IRQ_MCT_G0	(32 + 57)
#define EXYNOS4_IRQ_USB_OTG	(32 + 71)

#endif
