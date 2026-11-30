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
 *  - Layout follows the msm platforms so lk2nd's on-demand mappings
 *    (lk2nd_mmu_map_ram_dynamic: kernel, ATAGs, cont-splash FB) match:
 *      LK image (MEMBASE)        write-back       (code)
 *      scratch (fastboot buffer) write-back, XN
 *      all other DRAM ("HLOS")   write-through, XN  - includes the BL
 *                                framebuffer, so the panel console needs
 *                                no cache cleaning
 *      peripherals               shared device, XN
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

#define LK_FLAGS	(MMU_MEMORY_TYPE_NORMAL_WRITE_BACK_ALLOCATE | \
			 MMU_MEMORY_AP_READ_WRITE)
#define SCRATCH_FLAGS	(MMU_MEMORY_TYPE_NORMAL_WRITE_BACK_ALLOCATE | \
			 MMU_MEMORY_AP_READ_WRITE | MMU_MEMORY_XN)
#define HLOS_FLAGS	(MMU_MEMORY_TYPE_NORMAL_WRITE_THROUGH | \
			 MMU_MEMORY_AP_READ_WRITE | MMU_MEMORY_XN)
#define DEV_FLAGS	(MMU_MEMORY_TYPE_DEVICE_SHARED | \
			 MMU_MEMORY_AP_READ_WRITE | MMU_MEMORY_XN)

_Static_assert(((LK_FLAGS | SCRATCH_FLAGS | HLOS_FLAGS) & SECTION_S) == 0,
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
	addr_t a;
	uint32_t flags;

	early_mark(4, MARK_OK);
	early_console();

	/* Peripherals: 0x00000000 - 0x3FFFFFFF */
	for (a = EXYNOS4_PERIPH_BASE; a < EXYNOS4_PERIPH_BASE + EXYNOS4_PERIPH_SIZE; a += MB_SZ)
		arm_mmu_map_section(a, a, DEV_FLAGS);

	for (a = EXYNOS4_DRAM_BASE; a < EXYNOS4_DRAM_BASE + EXYNOS4_DRAM_SIZE; a += MB_SZ) {
		if (a >= MEMBASE && a < MEMBASE + MEMSIZE)
			flags = LK_FLAGS;
		else if (a >= SCRATCH_ADDR && a < SCRATCH_ADDR + SCRATCH_SIZE)
			flags = SCRATCH_FLAGS;
		else
			flags = HLOS_FLAGS;
		arm_mmu_map_section(a, a, flags);
	}

	dprintf(INFO, "mmu: lk 0x%08x WB, scratch 0x%08x WB, rest of dram WT (non-shared)\n",
		MEMBASE, SCRATCH_ADDR);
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

static void reboot_mode_init(void);

void platform_early_init(void)
{
	dump_cpu_state();
	reboot_mode_init();
	exynos_gic_init();
	exynos_timer_init();
}

void platform_init(void)
{
	dprintf(INFO, "platform_init: exynos4\n");
}

/*
 * Samsung sboot reads INFORM3 after a reset: 0x12345670 | mode (values from
 * the downstream kernel's sec-reboot.c).  It acts on DOWNLOAD itself and
 * never clears the register.  Modes sboot does not know (here 0xA-0xB)
 * boot the KERNEL partition normally, i.e. lk2nd, which then handles them.
 * sboot's own RECOVERY mode is not used: with isorec the RECOVERY partition
 * holds a ramdisk, not a kernel.
 */
#define REBOOT_MODE_PREFIX	0x12345670
#define REBOOT_MODE_MASK	0xFFFFFFF0
#define REBOOT_MODE_NONE	0x0
#define REBOOT_MODE_DOWNLOAD	0x1
#define REBOOT_MODE_LK2ND_FASTBOOT	0xA
#define REBOOT_MODE_LK2ND_RECOVERY	0xB

static uint32_t boot_inform3;

/* Called once early: remember why we were started, then reset INFORM3 so a
 * later crash/watchdog reset does not repeat it (e.g. land in download). */
static void reboot_mode_init(void)
{
	boot_inform3 = readl(EXYNOS4_PMU_INFORM3);
	writel(REBOOT_MODE_PREFIX | REBOOT_MODE_NONE, EXYNOS4_PMU_INFORM3);
	dprintf(INFO, "INFORM3 at boot: 0x%08x\n", boot_inform3);
}

unsigned check_reboot_mode(void)
{
	if ((boot_inform3 & REBOOT_MODE_MASK) != REBOOT_MODE_PREFIX)
		return 0;

	switch (boot_inform3 & 0xF) {
	case REBOOT_MODE_LK2ND_FASTBOOT:
		return FASTBOOT_MODE;
	case REBOOT_MODE_LK2ND_RECOVERY:
		return RECOVERY_MODE;
	default:
		return 0;
	}
}

void reboot_device(unsigned reboot_reason)
{
	uint32_t mode = REBOOT_MODE_NONE;

	switch (reboot_reason) {
	case FASTBOOT_MODE:
		mode = REBOOT_MODE_LK2ND_FASTBOOT;
		break;
	case RECOVERY_MODE:
		mode = REBOOT_MODE_LK2ND_RECOVERY;
		break;
	case NORMAL_DLOAD:
	case EMERGENCY_DLOAD:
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
