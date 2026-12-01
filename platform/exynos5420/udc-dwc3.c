// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos5420 USB 3.0 DRD (Synopsys DWC3) device controller for aboot's
 * fastboot, behind the generic udc_* API (include/dev/udc.h).
 *
 * Placeholder for the first boot test: every call fails cleanly so aboot
 * gets as far as the menu.  The real driver is a port of Exynos5420Pkg
 * Drivers/UsbFnDxe (Dwc3.c, Board.c).
 */
#include <debug.h>
#include <stdlib.h>
#include <dev/udc.h>

struct udc_request *udc_request_alloc(void)
{
	return NULL;
}

void udc_request_free(struct udc_request *req)
{
}

struct udc_endpoint *udc_endpoint_alloc(unsigned type, unsigned maxpkt)
{
	return NULL;
}

void udc_endpoint_free(struct udc_endpoint *ept)
{
}

int udc_request_queue(struct udc_endpoint *ept, struct udc_request *req)
{
	return -1;
}

int udc_request_cancel(struct udc_endpoint *ept, struct udc_request *req)
{
	return -1;
}

int udc_init(struct udc_device *devinfo)
{
	dprintf(CRITICAL, "udc-dwc3: not implemented yet, no fastboot\n");
	return -1;
}

int udc_register_gadget(struct udc_gadget *gadget)
{
	return -1;
}

int udc_start(void)
{
	return -1;
}

int udc_stop(void)
{
	return 0;
}
