// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos4 implementations of the msm_shared hooks aboot / lk2nd call.
 * Everything that has a real meaning on Exynos is implemented; the rest
 * (Qualcomm SMEM/SCM/NAND/crypto engine) reports "not available".
 */
#include <debug.h>
#include <reg.h>
#include <string.h>
#include <stdint.h>
#include <platform.h>
#include <platform/iomap.h>
#include <platform/timer.h>
#include <platform/interrupts.h>
#include <board.h>
#include <smem.h>
#include <crypto_hash.h>
#include <dev/flash.h>
#include <lib/ptable.h>
#include <reboot.h>

/* --- board / smem ------------------------------------------------------ */

uint32_t board_platform_id(void)	{ return 0; }
uint32_t board_target_id(void)		{ return 0; }
uint32_t board_hardware_id(void)	{ return 0; }
uint32_t board_hardware_subtype(void)	{ return 0; }
uint32_t board_foundry_id(void)		{ return 0; }
uint32_t board_pmic_target(uint8_t num_ent) { return 0; }

uint32_t board_soc_version(void)
{
	/* CHIPID: 0x4321xxxx, low byte = main/sub revision */
	return readl(EXYNOS4_CHIPID_BASE) & 0xFF;
}

uint32_t get_ddr_start(void)
{
	return EXYNOS4_DRAM_BASE;
}

uint64_t smem_get_ddr_size(void)
{
	/* 4 x 256 MiB banks reported by sboot's ATAG_MEM */
	return 0x40000000ULL;
}

size_t smem_get_hw_platform_name(void *buf, uint32 buf_size)
{
	strlcpy(buf, "exynos4210", buf_size);
	return 0;
}

uint32_t smem_get_ram_ptable_version(void)
{
	return 0;
}

void *smem_get_alloc_entry(smem_mem_type_t type, uint32_t *size)
{
	return NULL;
}

void *smem_alloc_entry(smem_mem_type_t type, uint32_t size)
{
	return NULL;
}

/* --- secure world / crypto -------------------------------------------- */

bool is_secure_boot_enable(void)	{ return false; }
bool is_scm_armv8_support(void)		{ return false; }

void scm_elexec_call(paddr_t kernel_entry, paddr_t dtb_offset)
{
	dprintf(CRITICAL, "scm_elexec_call: no Qualcomm TZ on Exynos\n");
}

crypto_result_type hash_find(unsigned char *addr, unsigned int size,
			     unsigned char *digest, unsigned char auth_alg)
{
	/* Only used by Qualcomm image verification / MDTP (disabled). */
	memset(digest, 0, 32);
	return CRYPTO_SHA_ERR_FAIL;
}

void regulator_enable(uint32_t enable)
{
}

/* --- power ------------------------------------------------------------- */

#define EXYNOS4_PS_HOLD_CONTROL	(EXYNOS4_PMU_BASE + 0x330C)

void shutdown_device(void)
{
	dprintf(ALWAYS, "Shutting down\n");
	/* PS_HOLD low: PMIC cuts power (Linux exynos_power_off) */
	writel(readl(EXYNOS4_PS_HOLD_CONTROL) & ~(1u << 8), EXYNOS4_PS_HOLD_CONTROL);
	mdelay(2000);
	dprintf(CRITICAL, "Shutdown failed (charger connected?)\n");
	for (;;)
		;
}

unsigned check_reboot_mode(void)
{
	/* TODO: Samsung INFORM3 reboot reasons ("reboot bootloader") */
	return 0;
}

void platform_uninit(void)
{
	platform_uninit_timer();
}

/* --- NAND flash API: no raw NAND on this device ------------------------ */

static struct ptable no_ptable;

struct ptable *flash_get_ptable(void)	{ return &no_ptable; }
unsigned flash_page_size(void)		{ return 0; }
unsigned flash_block_size(void)		{ return 0; }
unsigned flash_num_pages_per_blk(void)	{ return 0; }

int flash_read_ext(struct ptentry *ptn, unsigned extra_per_page,
		   unsigned offset, void *data, unsigned bytes)
{
	return -1;
}

int flash_write(struct ptentry *ptn, unsigned write_extra_bytes,
		const void *data, unsigned bytes)
{
	return -1;
}

int flash_erase(struct ptentry *ptn)
{
	return -1;
}

int flash_ubi_img(struct ptentry *ptn, void *data, unsigned size)
{
	return -1;
}

int update_ubi_vol(struct ptentry *ptn, const char *vol_name,
		   void *data, unsigned size)
{
	return -1;
}
