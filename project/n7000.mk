# top level project rules for the Samsung Galaxy Note GT-N7000 (Exynos4210)
#
LOCAL_DIR := $(GET_LOCAL_DIR)

TARGET := n7000

MODULES += app/aboot

DEBUG := 1

# Samsung sboot loads us like a zImage; there is no eMMC driver yet, so no
# partition access, no devinfo storage.
EMMC_BOOT := 0

DEFINES += DEVICE_TREE=1
DEFINES += ABOOT_IGNORE_BOOT_HEADER_ADDRS=1
# 32-bit ARM kernel at 0x40008000; ramdisk / tags well above any zImage and
# its decompressed copy, below the BL-reserved sec_log/fb at 0x5EA00000.
DEFINES += ABOOT_FORCE_KERNEL_ADDR=0x40008000
DEFINES += ABOOT_FORCE_RAMDISK_ADDR=0x44000000
DEFINES += ABOOT_FORCE_TAGS_ADDR=0x43F00000
DEFINES += ABOOT_FORCE_KERNEL64_ADDR=0x40080000
