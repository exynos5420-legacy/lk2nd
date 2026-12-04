# SPDX-License-Identifier: BSD-3-Clause
# Exynos5420 Samsung tablets: SM-P900 v1awifi, SM-T805 chagalllte
LOCAL_DIR := $(GET_LOCAL_DIR)

PLATFORM := exynos5420

# RAM layout (3 GiB @ 0x20000000):
#   0x20000000 +256M  kernel / tags / ramdisk (aboot + lk2nd extlinux,
#                     BASE_ADDR + LK2ND_BOOT_MEM_SIZE); sboot's sec_log /
#                     tima / avc logs sit at 0x26000000-0x26440000
#   0x30000000 +512M  scratch: fastboot download buffer
#   0x60000000 +16M   lk2nd itself (image + heap); crt0 relocates us here
#                     from wherever sboot put the BOOT kernel
#   0x67000000        sboot framebuffer (s3cfb.bootloaderfb), 2560x1600x4
BASE_ADDR := 0x20000000
MEMBASE := 0x60000000
MEMSIZE := 0x01000000

SCRATCH_ADDR := 0x30000000
SCRATCH_SIZE := 0x20000000

# aboot: run target_display_init() (lk2nd cont-splash on sboot's FIMD1
# window), which sets up fbcon for the lk2nd menu
DEFINES += DISPLAY_SPLASH_SCREEN=1

DEFINES += \
	BASE_ADDR=$(BASE_ADDR) \
	MEMSIZE=$(MEMSIZE) \
	SCRATCH_ADDR=$(SCRATCH_ADDR) \
	SCRATCH_SIZE=$(SCRATCH_SIZE)

OBJS += \
	$(LOCAL_DIR)/init.o
