# top level project rules for the Samsung Galaxy Note GT-N7000 (Exynos4210)
#
LOCAL_DIR := $(GET_LOCAL_DIR)

TARGET := n7000

MODULES += app/aboot

DEBUG := 1

# The N7000 boots from eMMC (moviNAND).  No eMMC driver yet, so no
# partition access, no devinfo storage.
EMMC_BOOT := 1

DEFINES += DEVICE_TREE=1
# selects the mmc_sdhci.h flavour of the msm_shared mmc headers (as msm8994)
DEFINES += MMC_SDHCI_SUPPORT=1
DEFINES += ABOOT_IGNORE_BOOT_HEADER_ADDRS=1
# 32-bit ARM kernel at 0x40008000; ramdisk / tags well above any zImage and
# its decompressed copy, below the BL-reserved sec_log/fb at 0x5EA00000.
DEFINES += ABOOT_FORCE_KERNEL_ADDR=0x40008000
DEFINES += ABOOT_FORCE_RAMDISK_ADDR=0x44000000
DEFINES += ABOOT_FORCE_TAGS_ADDR=0x43F00000
# ATAGs for downstream (non-DT) kernels: where sboot puts them, inside the
# first MiB that 3.0-era kernels map before paging_init()
DEFINES += ABOOT_FORCE_ATAGS_ADDR=0x40000100
DEFINES += ABOOT_FORCE_KERNEL64_ADDR=0x40080000

# lk2nd extlinux: kernel/tags/ramdisk window from BASE_ADDR (up to scratch)
LK2ND_BOOT_MEM_SIZE := 0x08000000

# Boot images carry header_version/os_version in the v0 dt_size slots
# (mkbootimg v1+ headers): without this aboot reads header_version=1 as a
# 1-page DTB.  (makefile only turns OSVERSION_IN_BOOTIMAGE=1 into this
# define before projects are included, so set the define here.)
DEFINES += OSVERSION_IN_BOOTIMAGE=1
