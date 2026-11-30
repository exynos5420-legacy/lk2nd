# SPDX-License-Identifier: BSD-3-Clause
# Samsung Galaxy Note GT-N7000 (Exynos4210)
LOCAL_DIR := $(GET_LOCAL_DIR)

PLATFORM := exynos4

# Samsung sboot loads the KERNEL partition at 0x40008000 and jumps to it;
# crt0 relocates LK to MEMBASE.  0x41000000 is where Exynos441xPkg runs, so
# it is known to be free of BL-owned data.  16 MiB: image + heap.
MEMBASE := 0x41000000
MEMSIZE := 0x01000000

# Scratch area for fastboot downloads etc. (later)
SCRATCH_ADDR := 0x48000000
SCRATCH_SIZE := 0x10000000

DEFINES += \
	MEMSIZE=$(MEMSIZE) \
	SCRATCH_ADDR=$(SCRATCH_ADDR) \
	SCRATCH_SIZE=$(SCRATCH_SIZE)

OBJS += \
	$(LOCAL_DIR)/init.o
