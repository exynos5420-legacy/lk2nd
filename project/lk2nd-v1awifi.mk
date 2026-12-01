# SPDX-License-Identifier: BSD-3-Clause
TARGET := v1awifi
# sboot passes no device tree: bundle lk2nd's own v1awifi description
LK2ND_BUNDLE_DTB := exynos5420-samsung-v1awifi.dtb
# BOOT holds lk2nd's own boot image (sboot needs the Android header); the
# OS boot image comes from elsewhere (fastboot boot / extlinux) for now.
LK2ND_BOOT_PARTITION_SIZE :=
LK2ND_RECOVERY_PARTITION_SIZE :=
include lk2nd/project/lk2nd.mk
