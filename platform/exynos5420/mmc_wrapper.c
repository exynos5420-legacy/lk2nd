// SPDX-License-Identifier: BSD-3-Clause
/*
 * msm_shared mmc_wrapper API (used by aboot and the generic GPT parser in
 * partition_parser.c) on top of an Exynos block backend.
 *
 * The v1awifi eMMC sits on dw_mmc channel 0; until that
 * driver is in, no backend registers and every access fails cleanly, so
 * aboot finds no partitions and drops to fastboot.
 */
#include <debug.h>
#include <string.h>
#include <stdint.h>
#include <mmc_wrapper.h>
#include <partition_parser.h>
#include "exynos5420.h"

static const struct exynos_mmc_ops *ops;

/*
 * GPT partitions use Samsung-style names (BOOT, SYSTEM = super, ...).
 * Give the ones with a standard Android role the names aboot/lk2nd and
 * fastboot expect.  BOOT -> "boot": lk2nd then splits off its own first
 * MiB ("lk2nd", the boot image sboot loads) and boot.img lives behind it.
 */
static const struct {
	const char *samsung, *android;
} part_alias[] = {
	{ "BOOT",	"boot" },
	{ "RECOVERY",	"recovery" },
	{ "SYSTEM",	"system" },
	{ "USERDATA",	"userdata" },
	{ "MISC",	"misc" },	/* bootloader message (BCB), 4 MiB */
	{ "METADATA",	"metadata" },
};

static void alias_partitions(void)
{
	struct partition_entry *e = partition_get_partition_entries();
	unsigned i, j, n = partition_get_partition_count();

	for (i = 0; i < n; i++)
		for (j = 0; j < ARRAY_SIZE(part_alias); j++)
			if (!strcmp((char *)e[i].name, part_alias[j].samsung)) {
				strlcpy((char *)e[i].name, part_alias[j].android,
					sizeof(e[i].name));
				break;
			}
}

void exynos_mmc_register(const struct exynos_mmc_ops *o)
{
	ops = o;
	dprintf(INFO, "mmc: %s, %llu bytes, %u byte blocks\n", o->name,
		o->capacity(), o->block_size());
	partition_read_table();
	alias_partitions();
}

uint32_t mmc_get_device_blocksize(void)
{
	return ops ? ops->block_size() : 512;
}

uint32_t mmc_page_size(void)
{
	return mmc_get_device_blocksize();
}

uint64_t mmc_get_device_capacity(void)
{
	return ops ? ops->capacity() : 0;
}

uint32_t mmc_read(uint64_t data_addr, uint32_t *out, uint32_t data_len)
{
	if (!ops)
		return 1;
	return ops->read(data_addr, out, data_len) ? 1 : 0;
}

uint32_t mmc_write(uint64_t data_addr, uint32_t data_len, void *in)
{
	if (!ops || !ops->write)
		return 1;
	return ops->write(data_addr, in, data_len) ? 1 : 0;
}

uint32_t mmc_erase_card(uint64_t addr, uint64_t len)
{
	if (!ops || !ops->erase)
		return 1;
	return ops->erase(addr, len) ? 1 : 0;
}

void mmc_set_lun(uint8_t lun)
{
}

uint8_t mmc_get_lun(void)
{
	return 0;
}

void platform_boot_dev_cmdline(char *buf, uint32_t buf_size)
{
	/* androidboot.bootdevice: dw_mmc channel 0 on Exynos5420 */
	snprintf(buf, buf_size, "12200000.mmc");
}
