# top level project rules for the Samsung Galaxy Note Pro 12.2 SM-P900
# (v1awifi, Exynos5420)
#
LOCAL_DIR := $(GET_LOCAL_DIR)

TARGET := v1awifi

MODULES += app/aboot

DEBUG := 1

# Boots from eMMC (dw_mmc channel 0).  No eMMC driver yet, so no
# partition access, no devinfo storage.
EMMC_BOOT := 1

DEFINES += DEVICE_TREE=1
# selects the mmc_sdhci.h flavour of the msm_shared mmc headers (as msm8994)
DEFINES += MMC_SDHCI_SUPPORT=1
DEFINES += ABOOT_IGNORE_BOOT_HEADER_ADDRS=1
# 32-bit ARM kernel at 0x20008000; ramdisk / tags above zImage, its
# decompressed copy and sboot's logs at 0x26000000-0x26440000.
DEFINES += ABOOT_FORCE_KERNEL_ADDR=0x20008000
DEFINES += ABOOT_FORCE_RAMDISK_ADDR=0x28000000
DEFINES += ABOOT_FORCE_TAGS_ADDR=0x27F00000
DEFINES += ABOOT_FORCE_ATAGS_ADDR=0x20000100
DEFINES += ABOOT_FORCE_KERNEL64_ADDR=0x20080000

# lk2nd extlinux: kernel/tags/ramdisk window from BASE_ADDR (up to scratch)
LK2ND_BOOT_MEM_SIZE := 0x10000000

# Boot images carry header_version/os_version in the v0 dt_size slots
# (mkbootimg v1+ headers): without this aboot reads header_version=1 as a
# 1-page DTB.
DEFINES += OSVERSION_IN_BOOTIMAGE=1
