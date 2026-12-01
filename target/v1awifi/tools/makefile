# sboot loads the BOOT partition as an Android boot image (v0, 2048-byte
# pages) and jumps to the kernel like a zImage: lk.bin already starts with
# the zImage magic at 0x24 (arch/arm/crt0.S) and relocates itself, so it is
# the "kernel" of that image.  Header addresses copied from the TWRP image
# that boots on the tablet; ramdisk is a 1-byte stub.
V1AWIFI_KERNEL := $(BUILDDIR)/lk2nd-v1awifi-kernel.bin
V1AWIFI_BOOTIMG := $(BUILDDIR)/lk2nd-v1awifi-boot.img
V1AWIFI_MKBOOTIMG ?= mkbootimg

APPSBOOTHEADER: $(V1AWIFI_BOOTIMG)

$(V1AWIFI_KERNEL): $(OUTBIN)
	@echo generating v1awifi kernel image: $@
	$(NOECHO)cp -f $< $@

$(V1AWIFI_BOOTIMG): $(V1AWIFI_KERNEL)
	@echo generating v1awifi BOOT image: $@
	$(NOECHO)printf '\0' > $(BUILDDIR)/lk2nd-v1awifi-ramdisk
	$(NOECHO)$(V1AWIFI_MKBOOTIMG) --header_version 0 --pagesize 2048 \
		--base 0x10000000 --kernel_offset 0x00010000 \
		--ramdisk_offset 0x11008000 --second_offset 0x00f08000 \
		--tags_offset 0x10008100 --cmdline lk2nd \
		--kernel $< --ramdisk $(BUILDDIR)/lk2nd-v1awifi-ramdisk -o $@
