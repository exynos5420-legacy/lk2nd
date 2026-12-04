# SPDX-License-Identifier: BSD-3-Clause
LOCAL_DIR := $(GET_LOCAL_DIR)

# Bundled into lk2nd (LK2ND_BUNDLE_DTB): Samsung sboot does not pick or
# pass a device tree.
DTBS += \
	$(LOCAL_DIR)/exynos5420-samsung-chagalllte.dtb \
	$(LOCAL_DIR)/exynos5420-samsung-v1awifi.dtb \
