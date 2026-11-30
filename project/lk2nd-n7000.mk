# SPDX-License-Identifier: BSD-3-Clause
TARGET := n7000
# sboot passes no device tree: bundle lk2nd's own N7000 description
LK2ND_BUNDLE_DTB := exynos4210-samsung-n7000.dtb
include lk2nd/project/lk2nd.mk
