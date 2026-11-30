// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos4 (Exynos4210, GT-N7000) platform glue.
 *
 * MMU notes:
 *  - The Samsung BL leaves ACTLR.SMP = 0.  On Cortex-A9 that makes any
 *    Inner-Cacheable *Shareable* memory behave as non-cacheable, which was
 *    the cause of the huge slowness in Exynos441xPkg (fixed upstream in
 *    kernel86-64/Exynos441xPkg 00717fe).  DRAM is therefore mapped
 *    Write-Back non-shareable: never OR in the section S bit (1 << 16).
 *  - The BL's framebuffer is remapped Normal non-cacheable so the panel
 *    console needs no cache maintenance.
 */
#include <debug.h>
#include <reg.h>
#include <platform.h>
#include <arch/arm.h>
#include <arch/arm/mmu.h>
#include <reboot.h>
#include <platform/iomap.h>
#include "exynos4.h"

#define MB_SZ		(1024 * 1024)
#define SECTION_S	(1u << 16)

#define DRAM_FLAGS	(MMU_MEMORY_TYPE_NORMAL_WRITE_BACK_ALLOCATE | \
			 MMU_MEMORY_AP_READ_WRITE)
#define FB_FLAGS	(MMU_MEMORY_TYPE_NORMAL | MMU_MEMORY_AP_READ_WRITE | \
			 MMU_MEMORY_XN)
#define DEV_FLAGS	(MMU_MEMORY_TYPE_DEVICE_SHARED | \
			 MMU_MEMORY_AP_READ_WRITE | MMU_MEMORY_XN)

_Static_assert((DRAM_FLAGS & SECTION_S) == 0,
	       "DRAM must be non-shareable while ACTLR.SMP=0 (Cortex-A9)");

/*
 * The panel console is brought up here, i.e. from arch_early_init() before
 * the MMU is on, so the first lines (and any crash in arch/kernel init)
 * already land on the screen.
 */
static void early_console(void)
{
	struct exynos_fb fb;

	if (exynos_fbcon_init())
		return;

	exynos_fb_discover(&fb);
	exynos_fbcon_set_color(0xFF00FF00);
	dprintf(ALWAYS, "lk2nd-n7000: panel console up\n");
	exynos_fbcon_set_color(0xFFFFFFFF);
	dprintf(ALWAYS, "fb: %ux%u %ubpp @ 0x%08x-0x%08x (win%u wincon=0x%08x)\n",
		fb.width, fb.height, fb.bpp, fb.base, fb.end, fb.window,
		fb.wincon);
}

int platform_use_identity_mmu_mappings(void)
{
	return 0;
}

void platform_init_mmu_mappings(void)
{
	struct exynos_fb fb;
	addr_t a;

	early_mark(4, MARK_OK);
	early_console();

	/* Peripherals: 0x00000000 - 0x3FFFFFFF */
	for (a = EXYNOS4_PERIPH_BASE; a < EXYNOS4_PERIPH_BASE + EXYNOS4_PERIPH_SIZE; a += MB_SZ)
		arm_mmu_map_section(a, a, DEV_FLAGS);

	/* DRAM: cached, non-shareable */
	for (a = EXYNOS4_DRAM_BASE; a < EXYNOS4_DRAM_BASE + EXYNOS4_DRAM_SIZE; a += MB_SZ)
		arm_mmu_map_section(a, a, DRAM_FLAGS);

	/* Framebuffer: Normal non-cacheable (overrides the DRAM entries) */
	if (!exynos_fb_discover(&fb)) {
		for (a = fb.base & ~(MB_SZ - 1); a < fb.end; a += MB_SZ)
			arm_mmu_map_section(a, a, FB_FLAGS);
	}

	dprintf(INFO, "mmu: dram 0x%08x+0x%08x WB non-shared, fb NC, periph dev\n",
		EXYNOS4_DRAM_BASE, EXYNOS4_DRAM_SIZE);
}

addr_t platform_get_virt_to_phys_mapping(addr_t virt_addr)
{
	return virt_addr;
}

addr_t platform_get_phys_to_virt_mapping(addr_t phys_addr)
{
	return phys_addr;
}

static void dump_cpu_state(void)
{
	uint32_t midr, actlr, sctlr, l2ctrl;

	__asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(midr));
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 1" : "=r"(actlr));
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
	l2ctrl = readl(EXYNOS4_PL310_BASE + 0x100);

	dprintf(INFO, "cpu: MIDR=0x%08x ACTLR=0x%08x SCTLR=0x%08x\n",
		midr, actlr, sctlr);
	dprintf(INFO, "soc: CHIPID=0x%08x PL310 ctrl=0x%08x (L2 %s)\n",
		readl(EXYNOS4_CHIPID_BASE), l2ctrl, (l2ctrl & 1) ? "on" : "off");
}

void platform_early_init(void)
{
	dump_cpu_state();
	exynos_gic_init();
	exynos_timer_init();
}

void platform_init(void)
{
	dprintf(INFO, "platform_init: exynos4\n");
}

/*
 * Samsung sboot reads INFORM3 after a SW reset: 0x12345670 | mode.
 * Values from the GT-N7000 downstream kernel (mach-exynos/sec-reboot.c).
 */
#define REBOOT_MODE_PREFIX	0x12345670
#define REBOOT_MODE_NONE	0
#define REBOOT_MODE_DOWNLOAD	1
#define REBOOT_MODE_RECOVERY	4

void reboot_device(unsigned reboot_reason)
{
	uint32_t mode = REBOOT_MODE_NONE;

	switch (reboot_reason) {
	case RECOVERY_MODE:
		mode = REBOOT_MODE_RECOVERY;
		break;
	case NORMAL_DLOAD:
	case EMERGENCY_DLOAD:
	case DLOAD:
		mode = REBOOT_MODE_DOWNLOAD;
		break;
	default:
		break;
	}

	dprintf(ALWAYS, "rebooting (mode %u)\n", mode);
	writel(REBOOT_MODE_PREFIX | mode, EXYNOS4_PMU_INFORM3);
	__asm__ volatile("dsb" ::: "memory");
	writel(1, EXYNOS4_PMU_SWRESET);
	for (;;)
		;
}
