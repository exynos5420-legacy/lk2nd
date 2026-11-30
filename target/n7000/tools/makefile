# The Samsung bootloader loads the KERNEL partition as a raw zImage: lk.bin
# already starts with the zImage magic at 0x24 (arch/arm/crt0.S), so it is
# flashed as-is:  heimdall flash --KERNEL lk.bin
N7000_KERNEL := $(BUILDDIR)/lk2nd-n7000-kernel.bin

APPSBOOTHEADER: $(N7000_KERNEL)

$(N7000_KERNEL): $(OUTBIN)
	@echo generating N7000 KERNEL image: $@
	$(NOECHO)cp -f $< $@
