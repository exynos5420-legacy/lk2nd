# SPDX-License-Identifier: BSD-3-Clause
TARGET := v1awifi
# sboot passes no device tree: bundle lk2nd's own v1awifi description
LK2ND_BUNDLE_DTB := exynos5420-samsung-v1awifi.dtb
# lk2nd's own boot image (what sboot loads: it only reads the header and
# kernel at offset 0) lives in the first MiB of BOOT ("lk2nd"); the OS
# boot.img goes behind it ("boot").
LK2ND_BOOT_PARTITION_SIZE := 1024*1024
LK2ND_RECOVERY_PARTITION_SIZE :=
include lk2nd/project/lk2nd.mk
