// SPDX-License-Identifier: BSD-3-Clause
/*
 * Samsung Galaxy Note GT-N7000 (Exynos4210) target hooks for aboot/lk2nd.
 */
#include <debug.h>
#include <reg.h>
#include <string.h>
#include <stdint.h>
#include <platform.h>
#include <target.h>
#include <dev_tree.h>
#include <dev/keys.h>
#include <lk2nd/hw/gpio.h>
#include <dt-bindings/lk2nd/gpio-exynos.h>

#include "../../lk2nd/device/device.h"
#include "../../platform/exynos4/exynos4.h"

/* Keys (all active low), from the stock kernel / Exynos441xPkg keypad */
#define GPIO_VOL_UP	EXYNOS_GPIO(2, 0xC40, 0)	/* GPX2(0) */
#define GPIO_VOL_DOWN	EXYNOS_GPIO(2, 0xC40, 1)	/* GPX2(1) */
#define GPIO_POWER	EXYNOS_GPIO(2, 0xC40, 7)	/* GPX2(7) */
#define GPIO_HOME	EXYNOS_GPIO(2, 0xC60, 5)	/* GPX3(5) */

static struct gpiol_desc key_desc(uint32_t pin)
{
	struct gpiol_desc d = {
		.pin = pin,
		.dev = GPIOL_DEVICE_TLMM,
		.active_low = 1,
	};
	return d;
}

static int key_pressed(uint32_t pin)
{
	return gpiol_is_asserted(key_desc(pin));
}

void target_early_init(void)
{
}

void target_init(void)
{
	dprintf(INFO, "target_init: Samsung Galaxy Note GT-N7000\n");

	gpiol_direction_input(key_desc(GPIO_VOL_UP));
	gpiol_direction_input(key_desc(GPIO_VOL_DOWN));
	gpiol_direction_input(key_desc(GPIO_POWER));
	gpiol_direction_input(key_desc(GPIO_HOME));
	keys_init();

	/* eMMC before lk2nd/aboot look for partitions */
	exynos_mshc_init();
}

int target_volume_up(void)
{
	return key_pressed(GPIO_VOL_UP);
}

uint32_t target_volume_down(void)
{
	return key_pressed(GPIO_VOL_DOWN);
}

uint32_t target_is_pwrkey_pon_reason(void)
{
	return 0;
}

int target_power_key(void)
{
	return key_pressed(GPIO_POWER);
}

int target_home_key(void)
{
	return key_pressed(GPIO_HOME);
}

void *target_get_scratch_address(void)
{
	return (void *)SCRATCH_ADDR;
}

unsigned target_get_max_flash_size(void)
{
	return SCRATCH_SIZE;
}

void target_serialno(unsigned char *buf)
{
	/* sboot passes androidboot.serialno=..., parsed by lk2nd device/2nd */
	if (lk2nd_dev.serialno && lk2nd_dev.serialno[0])
		strlcpy((char *)buf, lk2nd_dev.serialno, 13);
	else
		snprintf((char *)buf, 13, "%08x", readl(0x10000000));
}

unsigned target_baseband(void)
{
	return 0;
}

unsigned board_machtype(void)
{
	return 0xB16;	/* what sboot hands the stock kernel in r1 */
}

bool target_warm_boot(void)
{
	return false;
}

const char *target_usb_controller(void)
{
	return "dwc2";
}

void target_fastboot_init(void)
{
}

void target_uninit(void)
{
}

unsigned target_pause_for_battery_charge(void)
{
	return 0;
}

void target_crypto_init_params(void)
{
}

uint32_t target_get_hlos_subtype(void)
{
	return 0;
}

int get_target_boot_params(const char *cmdline, const char *part, char **buf)
{
	return -1;
}

uint32_t target_dev_tree_mem(void *fdt, uint32_t memory_node_offset)
{
	/* 1 GiB in four 256 MiB banks (sboot ATAG_MEM) */
	return dev_tree_add_mem_info(fdt, memory_node_offset,
				     0x40000000, 0x40000000);
}

int _emmc_recovery_init(void);

int emmc_recovery_init(void)
{
	return _emmc_recovery_init();
}

void target_load_ssd_keystore(void)
{
}

/* No msm-style panel cmdline: the kernel takes sboot's lcdtype / fb. */
bool target_display_panel_node(char *pbuf, uint16_t buf_size)
{
	return false;
}

/* FIMD keeps scanning out sboot's window; the kernel takes it over. */
void target_display_shutdown(void)
{
}
