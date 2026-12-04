# sboot loads the BOOT partition as an Android boot image (v0, 2048-byte
# pages) and jumps to the kernel like a zImage: lk.bin already starts with
# the zImage magic at 0x24 (arch/arm/crt0.S) and relocates itself, so it is
# the "kernel" of that image.  Header addresses copied from the TWRP image
# that boots on the SM-P900 (same sboot family on the SM-T805); ramdisk is a
# 1-byte stub.  "--cmdline lk2nd" makes aboot refuse to chain-boot lk2nd
# itself when the "boot" part behind it is empty.
EXYNOS5420_NAME := lk2nd-$(or $(EXYNOS5420_DEVICE),exynos5420)
EXYNOS5420_KERNEL := $(BUILDDIR)/$(EXYNOS5420_NAME)-kernel.bin
EXYNOS5420_BOOTIMG := $(BUILDDIR)/$(EXYNOS5420_NAME)-boot.img
# V1AWIFI_MKBOOTIMG kept as an alias for old build commands
EXYNOS5420_MKBOOTIMG ?= $(or $(V1AWIFI_MKBOOTIMG),mkbootimg)

APPSBOOTHEADER: $(EXYNOS5420_BOOTIMG)

$(EXYNOS5420_KERNEL): $(OUTBIN)
	@echo generating $(EXYNOS5420_DEVICE) kernel image: $@
	$(NOECHO)cp -f $< $@

$(EXYNOS5420_BOOTIMG): $(EXYNOS5420_KERNEL)
	@echo generating $(EXYNOS5420_DEVICE) BOOT image: $@
	$(NOECHO)printf '\0' > $(BUILDDIR)/$(EXYNOS5420_NAME)-ramdisk
	$(NOECHO)$(EXYNOS5420_MKBOOTIMG) --header_version 0 --pagesize 2048 \
		--base 0x10000000 --kernel_offset 0x00010000 \
		--ramdisk_offset 0x11008000 --second_offset 0x00f08000 \
		--tags_offset 0x10008100 --cmdline lk2nd \
		--kernel $< --ramdisk $(BUILDDIR)/$(EXYNOS5420_NAME)-ramdisk -o $@
