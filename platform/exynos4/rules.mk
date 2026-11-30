# SPDX-License-Identifier: BSD-3-Clause
# Samsung Exynos4 (Exynos4210, Cortex-A9) - non-Qualcomm platform
LOCAL_DIR := $(GET_LOCAL_DIR)

ARCH := arm
# The LK "cortex-a8" arch paths are generic ARMv7-A (CLIDR set/way cache
# walks, VBAR, wfi) and are correct on the A9.  ARM_CPU_CORE_A9 selects the
# 32-byte L1 line size.
ARM_CPU := cortex-a8
CPU := generic

PLATFORM_NON_QCOM := 1

DEFINES += PLATFORM_NON_QCOM=1 ARM_CPU_CORE_A9=1 WITH_CPU_EARLY_INIT=1 WITH_EARLY_MARKS=1 MEMBASE=$(MEMBASE)

INCLUDES += -I$(LOCAL_DIR)/include

OBJS += \
	$(LOCAL_DIR)/early_debug.o \
	$(LOCAL_DIR)/early_exc.o \
	$(LOCAL_DIR)/debug.o \
	$(LOCAL_DIR)/fbcon_early.o \
	$(LOCAL_DIR)/gic.o \
	$(LOCAL_DIR)/platform.o \
	$(LOCAL_DIR)/timer.o

LINKER_SCRIPT += $(BUILDDIR)/system-onesegment.ld
