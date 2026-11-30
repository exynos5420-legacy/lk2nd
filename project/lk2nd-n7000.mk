# SPDX-License-Identifier: BSD-3-Clause
TARGET := n7000
# sboot passes no device tree: bundle lk2nd's own N7000 description
LK2ND_BUNDLE_DTB := exynos4210-samsung-n7000.dtb
# lk2nd lives in the first MiB of KERNEL (aliased "boot"), boot.img behind.
LK2ND_BOOT_PARTITION_SIZE := 1024*1024
# RECOVERY holds the isorec ramdisk the LOS kernel reads from offset 0:
# do not split it.
LK2ND_RECOVERY_PARTITION_SIZE :=
include lk2nd/project/lk2nd.mk
