# SPDX-License-Identifier: BSD-3-Clause
# Samsung Galaxy Note GT-N7000 (Exynos4210)
LOCAL_DIR := $(GET_LOCAL_DIR)

PLATFORM := exynos4

# RAM layout (1 GiB @ 0x40000000):
#   0x40000000 +128M  kernel / tags / ramdisk (aboot + lk2nd extlinux,
#                     BASE_ADDR + LK2ND_BOOT_MEM_SIZE)
#   0x48000000 +256M  scratch: fastboot download buffer
#   0x5C000000 +16M   lk2nd itself (image + heap); sboot loads the KERNEL
#                     partition at 0x40008000 and crt0 relocates us here
#   0x5EA00000        sboot sec_log (1M), 0x5EC00000 sboot framebuffer
BASE_ADDR := 0x40000000
MEMBASE := 0x5C000000
MEMSIZE := 0x01000000

SCRATCH_ADDR := 0x48000000
SCRATCH_SIZE := 0x10000000

# aboot: run target_display_init() (lk2nd cont-splash on sboot's FIMD
# window), which sets up fbcon for the lk2nd menu
DEFINES += DISPLAY_SPLASH_SCREEN=1

DEFINES += \
	BASE_ADDR=$(BASE_ADDR) \
	MEMSIZE=$(MEMSIZE) \
	SCRATCH_ADDR=$(SCRATCH_ADDR) \
	SCRATCH_SIZE=$(SCRATCH_SIZE)

OBJS += \
	$(LOCAL_DIR)/init.o
