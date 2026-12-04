# SPDX-License-Identifier: BSD-3-Clause
# Common lk2nd project for the Exynos5420 Samsung tablets; the per-device
# project (lk2nd-v1awifi.mk, lk2nd-chagalllte.mk) only sets EXYNOS5420_DEVICE.
ifeq ($(EXYNOS5420_DEVICE),)
$(error EXYNOS5420_DEVICE is not set: build lk2nd-v1awifi or lk2nd-chagalllte)
endif
TARGET := exynos5420-samsung
# sboot passes no device tree: bundle lk2nd's own description of the device
LK2ND_BUNDLE_DTB := exynos5420-samsung-$(EXYNOS5420_DEVICE).dtb
# lk2nd's own boot image (what sboot loads: it only reads the header and
# kernel at offset 0) lives in the first MiB of BOOT ("lk2nd"); the OS
# boot.img goes behind it ("boot").
LK2ND_BOOT_PARTITION_SIZE := 1024*1024
LK2ND_RECOVERY_PARTITION_SIZE :=
include lk2nd/project/lk2nd.mk
