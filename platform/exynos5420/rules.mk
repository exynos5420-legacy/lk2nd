# SPDX-License-Identifier: BSD-3-Clause
# Samsung Exynos5420 (4x Cortex-A15 + 4x Cortex-A7) - non-Qualcomm platform
LOCAL_DIR := $(GET_LOCAL_DIR)

ARCH := arm
# The LK "cortex-a8" arch paths are generic ARMv7-A (CLIDR set/way cache
# walks, VBAR, wfi) and are correct on the A15.  ARM_CPU_CORE_A15 selects
# the 64-byte cache line.
ARM_CPU := cortex-a8
CPU := generic

PLATFORM_NON_QCOM := 1

DEFINES += PLATFORM_NON_QCOM=1 ARM_CPU_CORE_A15=1 WITH_CPU_EARLY_INIT=1 WITH_EARLY_MARKS=1 MEMBASE=$(MEMBASE)

# Until arch_early_init turns the MMU on, every access is Strongly-ordered
# and unaligned accesses always fault (regardless of SCTLR.A).  GCC emits
# unaligned ldr/ldrh for ARMv7 by default (string/struct copies); this was
# the cause of the first boot hang.
CFLAGS += -mno-unaligned-access

INCLUDES += -I$(LOCAL_DIR)/include
# aboot/lk2nd are written against the msm_shared headers; ours come first so
# exynos versions of reboot.h/boot_stats.h win.
INCLUDES += -I$(LK_TOP_DIR)/platform/msm_shared/include -I$(LK_TOP_DIR)/platform/msm_shared -I$(LK_TOP_DIR)/app/aboot

MODULES += dev/fbcon dev/keys lib/ptable

# generic (libfdt based) msm_shared code used by aboot/lk2nd
OBJS += \
	platform/msm_shared/dev_tree.o \
	platform/msm_shared/partition_parser.o \
	platform/msm_shared/ab_partition_parser.o \
	platform/msm_shared/crc32.o

OBJS += \
	$(LOCAL_DIR)/early_debug.o \
	$(LOCAL_DIR)/early_exc.o \
	$(LOCAL_DIR)/debug.o \
	$(LOCAL_DIR)/fbcon_early.o \
	$(LOCAL_DIR)/gic.o \
	$(LOCAL_DIR)/mmc_wrapper.o \
	$(LOCAL_DIR)/mshc.o \
	$(LOCAL_DIR)/muic.o \
	$(LOCAL_DIR)/udc-dwc3.o \
	$(LOCAL_DIR)/platform.o \
	$(LOCAL_DIR)/qcom_compat.o \
	$(LOCAL_DIR)/timer.o

LINKER_SCRIPT += $(BUILDDIR)/system-onesegment.ld
