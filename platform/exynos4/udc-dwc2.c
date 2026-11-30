// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos4210 DWC2 (Samsung "s3c-hsotg") USB device controller behind LK's
 * generic udc_* API (include/dev/udc.h), so aboot's fastboot runs on it
 * unchanged (its "hsusb" path).
 *
 * Slave (PIO) mode, interrupt driven: data moves through the FIFOs by the
 * CPU, so there is no DMA and no cache maintenance.  Hardware sequences are
 * ported from Exynos441xPkg Drivers/UsbFnDxe (working on GT-N7000), which
 * follow the downstream kernel's s3c_udc_otg.c / setup-usb-phy.c.
 */
#include <debug.h>
#include <reg.h>
#include <stdlib.h>
#include <string.h>
#include <kernel/thread.h>
#include <arch/ops.h>
#include <arch/defines.h>
#include <platform/interrupts.h>
#include <platform/timer.h>
#include <platform/iomap.h>
#include <dev/udc.h>
#include <dt-bindings/lk2nd/gpio-exynos.h>
#include "exynos4.h"

/* ---- board: port routing + PHY (UsbFnDxe/Board.c) --------------------- */

#define CLKGATE_IP_FSYS		0x1003C940
#define CLKGATE_USBOTG		(1u << 13)
#define PMU_USBOTG_PHY_CONTROL	0x10020704

#define PHY_BASE		0x125B0000
#define PHYPWR			(PHY_BASE + 0x00)
#define PHYCLK			(PHY_BASE + 0x04)
#define RSTCON			(PHY_BASE + 0x08)

#define USB_SEL_GPIO		EXYNOS_GPIO(2, 0x0C0, 6)	/* GPL0(6) */
#define I2C5_SDA		EXYNOS_GPIO(1, 0x040, 6)	/* GPB(6) */
#define I2C5_SCL		EXYNOS_GPIO(1, 0x040, 7)	/* GPB(7) */
#define MUIC_I2C_BUS		5
#define MUIC_I2C_ADDR		0x25
#define MUIC_REG_CTRL1		0x0C
#define MUIC_CTRL1_SW_MASK	0x3F
#define MUIC_CTRL1_SW_USB	0x09	/* COMN1SW = COMP2SW = USB */

void exynos_gpio_cfg(uint32_t num, unsigned func, unsigned pud);
int exynos_i2c_xfer(unsigned bus, uint8_t chip, uint8_t *wbuf, unsigned wlen,
		    uint8_t *rbuf, unsigned rlen);

static int i2c5_read(uint8_t chip, uint8_t reg, uint8_t *val)
{
	return exynos_i2c_xfer(MUIC_I2C_BUS, chip, &reg, 1, val, 1);
}

static int i2c5_write(uint8_t chip, uint8_t reg, uint8_t val)
{
	uint8_t w[2] = { reg, val };

	return exynos_i2c_xfer(MUIC_I2C_BUS, chip, w, 2, NULL, 0);
}

/*
 * MAX8997 PMIC (i2c5 @0x66): the USB PHY rails.  Linux' dwc2 shutdown path
 * (regulator_bulk_disable) switches them off and the PMIC keeps that over a
 * warm reset; only a cold boot through sboot turns them on again.
 * LDOxCTRL = 0x3B + (x - 1): [7:6] = 3 on, [5:0] = (mV - 800) / 50.
 */
#define MAX8997_I2C_ADDR	0x66
#define MAX8997_LDOCTRL(x)	(0x3B + (x) - 1)

static void usb_pmic_ldo_on(unsigned ldo, unsigned mv)
{
	uint8_t cur, val;

	if (i2c5_read(MAX8997_I2C_ADDR, MAX8997_LDOCTRL(ldo), &cur)) {
		dprintf(CRITICAL, "udc: MAX8997 LDO%u read failed\n", ldo);
		return;
	}
	val = (cur & 0x3F) ? (cur | 0xC0) : (0xC0 | ((mv - 800) / 50));
	if (val != cur && i2c5_write(MAX8997_I2C_ADDR, MAX8997_LDOCTRL(ldo), val))
		dprintf(CRITICAL, "udc: MAX8997 LDO%u write failed\n", ldo);
	dprintf(INFO, "udc: MAX8997 LDO%u 0x%02x -> 0x%02x\n", ldo, cur, val);
}

#define MUIC_REG_CTRL2		0x0D
#define MUIC_CTRL2_SBOOT	0x3A	/* what sboot leaves on a cold boot */

static void usb_route_port(void)
{
	uint8_t ctrl1, ctrl2, val;

	/* GPL0(6) = USB_SEL: output low -> AP */
	writel(readl(0x11000000 + 0x0C0 + 4) & ~(1u << 6), 0x11000000 + 0x0C0 + 4);
	exynos_gpio_cfg(USB_SEL_GPIO, 1, 0);

	/* I2C5 pins: func 3, pull-up */
	exynos_gpio_cfg(I2C5_SDA, 3, 3);
	exynos_gpio_cfg(I2C5_SCL, 3, 3);

	usb_pmic_ldo_on(3, 1100);	/* VUSB 1.1 V */
	usb_pmic_ldo_on(8, 3300);	/* VUSB/VDAC 3.3 V */
	mdelay(5);

	if (i2c5_read(MUIC_I2C_ADDR, MUIC_REG_CTRL1, &ctrl1) ||
	    i2c5_read(MUIC_I2C_ADDR, MUIC_REG_CTRL2, &ctrl2)) {
		dprintf(CRITICAL, "udc: MUIC read failed\n");
		return;
	}

	/* extcon-max8997 leaves LowPwr=1/CPEn=0 when nothing was attached */
	if (ctrl2 != MUIC_CTRL2_SBOOT &&
	    i2c5_write(MUIC_I2C_ADDR, MUIC_REG_CTRL2, MUIC_CTRL2_SBOOT))
		dprintf(CRITICAL, "udc: MUIC CTRL2 write failed\n");

	val = (ctrl1 & ~MUIC_CTRL1_SW_MASK) | MUIC_CTRL1_SW_USB;
	if (i2c5_write(MUIC_I2C_ADDR, MUIC_REG_CTRL1, val))
		dprintf(CRITICAL, "udc: MUIC CTRL1 write failed\n");
	dprintf(INFO, "udc: MUIC CTRL1 0x%02x -> 0x%02x, CTRL2 0x%02x -> 0x%02x\n",
		ctrl1, val, ctrl2, MUIC_CTRL2_SBOOT);
}

/*
 * Full PHY power cycle.  After a warm reboot from Linux (phy-exynos4210-usb2)
 * PHY0 may be powered down / held in reset and the PMU PHY enable cleared;
 * just "powering up" over that is not enough, so go down first.
 */
static void usb_phy_init(void)
{
	writel(readl(CLKGATE_IP_FSYS) | CLKGATE_USBOTG, CLKGATE_IP_FSYS);

	/* down: PHY0 powered off and in reset, PMU isolation on */
	writel(readl(PHYPWR) | 0x29, PHYPWR);
	writel(readl(RSTCON) | 0x7, RSTCON);
	writel(0, PMU_USBOTG_PHY_CONTROL);
	mdelay(1);

	/* up */
	writel(1, PMU_USBOTG_PHY_CONTROL);
	writel((readl(PHYCLK) & ~(0x3 | (1u << 4))) | 0x3, PHYCLK);	/* 24 MHz */
	writel(readl(PHYPWR) & ~0x29, PHYPWR);
	udelay(10);
	writel(readl(RSTCON) & ~0x7, RSTCON);
	mdelay(1);	/* PHY PLL lock */
}

/* ---- DWC2 registers (UsbFnDxe.h) -------------------------------------- */

#define DWC2_BASE		0x12480000
#define R(x)			(DWC2_BASE + (x))

#define GOTGCTL			0x000
#define GAHBCFG			0x008
#define GUSBCFG			0x00C
#define GRSTCTL			0x010
#define GINTSTS			0x014
#define GINTMSK			0x018
#define GRXSTSP			0x020
#define GRXFSIZ			0x024
#define GNPTXFSIZ		0x028
#define GSNPSID			0x040
#define GHWCFG3			0x04C
#define DIEPTXF(n)		(0x104 + ((n) - 1) * 4)
#define DCFG			0x800
#define DCTL			0x804
#define DSTS			0x808
#define DIEPMSK			0x810
#define DOEPMSK			0x814
#define DAINT			0x818
#define DAINTMSK		0x81C
#define DIEPEMPMSK		0x834
#define DIEPCTL(n)		(0x900 + (n) * 0x20)
#define DIEPINT(n)		(0x908 + (n) * 0x20)
#define DIEPTSIZ(n)		(0x910 + (n) * 0x20)
#define DTXFSTS(n)		(0x918 + (n) * 0x20)
#define DOEPCTL(n)		(0xB00 + (n) * 0x20)
#define DOEPINT(n)		(0xB08 + (n) * 0x20)
#define DOEPTSIZ(n)		(0xB10 + (n) * 0x20)
#define PCGCCTL			0xE00
#define DFIFO(n)		(0x1000 + (n) * 0x1000)

#define GAHBCFG_GLBLINTRMSK	(1u << 0)
#define GAHBCFG_TXFEMPLVL	(1u << 7)
#define GUSBCFG_FORCEDEVMODE	(1u << 30)
#define GUSBCFG_PHYIF16		(1u << 3)
#define GUSBCFG_TRDTIM(x)	((x) << 10)
#define GUSBCFG_TOUTCAL(x)	(x)
#define GRSTCTL_CSFTRST		(1u << 0)
#define GRSTCTL_RXFFLSH		(1u << 4)
#define GRSTCTL_TXFFLSH		(1u << 5)
#define GRSTCTL_TXFNUM(x)	((x) << 6)
#define GRSTCTL_AHBIDLE		(1u << 31)

#define GINT_RXFLVL		(1u << 4)
#define GINT_USBSUSP		(1u << 11)
#define GINT_USBRST		(1u << 12)
#define GINT_ENUMDONE		(1u << 13)
#define GINT_IEPINT		(1u << 18)
#define GINT_OEPINT		(1u << 19)
#define GINT_WKUPINT		(1u << 31)
#define GINT_DEVICE_MASK	(GINT_RXFLVL | GINT_USBSUSP | GINT_USBRST | \
				 GINT_ENUMDONE | GINT_IEPINT | GINT_OEPINT | \
				 GINT_WKUPINT)

#define GRXSTS_EPNUM(x)		((x) & 0xF)
#define GRXSTS_BCNT(x)		(((x) >> 4) & 0x7FF)
#define GRXSTS_PKTSTS(x)	(((x) >> 17) & 0xF)
#define PKTSTS_OUT_DATA		2
#define PKTSTS_SETUP_DATA	6

#define DCFG_DEVADDR_MASK	(0x7Fu << 4)
#define DCFG_DEVADDR(x)		((x) << 4)
#define DCTL_SFTDISCON		(1u << 1)
#define DCTL_CGNPINNAK		(1u << 8)
#define DSTS_ENUMSPD(x)		(((x) >> 1) & 0x3)

#define DEPCTL_MPS_MASK		0x7FF
#define DEPCTL_USBACTEP		(1u << 15)
#define DEPCTL_EPTYPE(x)	((x) << 18)
#define DEPCTL_STALL		(1u << 21)
#define DEPCTL_TXFNUM(x)	((x) << 22)
#define DEPCTL_CNAK		(1u << 26)
#define DEPCTL_SNAK		(1u << 27)
#define DEPCTL_SETD0PID		(1u << 28)
#define DEPCTL_EPDIS		(1u << 30)
#define DEPCTL_EPENA		(1u << 31)

#define DEPINT_XFERCOMPL	(1u << 0)
#define DOEPINT_SETUP		(1u << 3)
#define DIEPINT_TXFE		(1u << 7)

#define DEPTSIZ_PKTCNT(x)	((x) << 19)
#define DOEPTSIZ0_SUPCNT(x)	((x) << 29)

#define RX_FIFO_WORDS		512
#define EP0_TXF_WORDS		64
#define EPN_TXF_WORDS		256

#define MAX_EPS			4	/* EP0 + 1..3 per direction */
#define EP0_MPS			64
#define MAX_PKTCNT		1023

/* ---- state ------------------------------------------------------------ */

struct udc_endpoint {
	unsigned num;
	bool in;
	unsigned maxpkt;		/* high-speed value from the gadget */
	unsigned type;			/* USB endpoint type: 2 = bulk, 3 = intr */
	struct udc_request *req;	/* in flight */
	unsigned done;			/* bytes moved */
	unsigned chunk;			/* OUT: bytes armed in this hw transfer */
	unsigned last_pkt;		/* OUT: size of last packet received */
};

struct ep0_xfer {
	uint8_t buf[256];
	unsigned len, done, queued;
	bool zlp;
	bool active;
};

static struct udc_device *dev_info;
static struct udc_gadget *the_gadget;
static struct udc_endpoint *in_ep[MAX_EPS], *out_ep[MAX_EPS];
static unsigned next_in = 1, next_out = 1;
static struct ep0_xfer ep0in;
static uint32_t setup_words[2];
static uint8_t configuration;
static bool online, high_speed = true;

static inline unsigned ep_mps(struct udc_endpoint *ept)
{
	return high_speed ? ept->maxpkt : 64;
}

static bool wait_clear(uint32_t reg, uint32_t mask)
{
	unsigned i;

	for (i = 0; i < 10000; i++) {
		if (!(readl(R(reg)) & mask))
			return true;
		udelay(10);
	}
	return false;
}

static void flush_fifos(void)
{
	writel(GRSTCTL_TXFFLSH | GRSTCTL_TXFNUM(0x10), R(GRSTCTL));
	wait_clear(GRSTCTL, GRSTCTL_TXFFLSH);
	writel(GRSTCTL_RXFFLSH, R(GRSTCTL));
	wait_clear(GRSTCTL, GRSTCTL_RXFFLSH);
}

/* ---- FIFO helpers ----------------------------------------------------- */

static void fifo_write(unsigned ep, const uint8_t *src, unsigned len)
{
	while (len) {
		uint32_t w = 0;
		unsigned n = len < 4 ? len : 4;

		memcpy(&w, src, n);
		writel(w, R(DFIFO(ep)));
		src += n;
		len -= n;
	}
}

static void fifo_read(uint8_t *dst, unsigned len, unsigned keep)
{
	unsigned i;

	/* the whole packet must be popped, only 'keep' bytes are stored */
	for (i = 0; i < len; i += 4) {
		uint32_t w = readl(R(DFIFO(0)));

		if (i < keep) {
			unsigned n = keep - i < 4 ? keep - i : 4;
			memcpy(dst + i, &w, n);
		}
	}
}

/* ---- EP0 -------------------------------------------------------------- */

static void ep0_arm_out(void)
{
	writel(DOEPTSIZ0_SUPCNT(3) | DEPTSIZ_PKTCNT(1) | EP0_MPS, R(DOEPTSIZ(0)));
	writel(readl(R(DOEPCTL(0))) | DEPCTL_EPENA | DEPCTL_CNAK, R(DOEPCTL(0)));
}

static void ep0_start_in(void)
{
	unsigned len = ep0in.len - ep0in.done;

	if (len > EP0_MPS)
		len = EP0_MPS;
	ep0in.queued = len;
	writel(DEPTSIZ_PKTCNT(1) | len, R(DIEPTSIZ(0)));
	writel(readl(R(DIEPCTL(0))) | DEPCTL_EPENA | DEPCTL_CNAK, R(DIEPCTL(0)));
	if (len)
		fifo_write(0, ep0in.buf + ep0in.done, len);
}

static void ep0_reply(const void *data, unsigned len, unsigned wlength)
{
	if (len > wlength)
		len = wlength;
	if (len > sizeof(ep0in.buf))
		len = sizeof(ep0in.buf);
	if (len)
		memcpy(ep0in.buf, data, len);
	ep0in.len = len;
	ep0in.done = 0;
	ep0in.zlp = len && len < wlength && !(len % EP0_MPS);
	ep0in.active = true;
	ep0_start_in();
}

static void ep0_status(void)
{
	ep0_reply(NULL, 0, 0);
}

static void ep0_stall(void)
{
	writel(readl(R(DIEPCTL(0))) | DEPCTL_STALL, R(DIEPCTL(0)));
	writel(readl(R(DOEPCTL(0))) | DEPCTL_STALL, R(DOEPCTL(0)));
}

/* ---- descriptors ------------------------------------------------------ */

static unsigned build_string(uint8_t *buf, const char *s)
{
	unsigned n = 2;

	while (s && *s && n < 254) {
		buf[n++] = *s++;
		buf[n++] = 0;
	}
	buf[0] = n;
	buf[1] = TYPE_STRING;
	return n;
}

static unsigned build_config(uint8_t *b)
{
	unsigned n = 9, i;
	unsigned neps = the_gadget ? the_gadget->ifc_endpoints : 0;

	/* interface */
	b[n++] = 9; b[n++] = TYPE_INTERFACE; b[n++] = 0; b[n++] = 0;
	b[n++] = neps;
	b[n++] = the_gadget ? the_gadget->ifc_class : 0xFF;
	b[n++] = the_gadget ? the_gadget->ifc_subclass : 0;
	b[n++] = the_gadget ? the_gadget->ifc_protocol : 0;
	b[n++] = 4;

	for (i = 0; i < neps; i++) {
		struct udc_endpoint *e = the_gadget->ept[i];
		unsigned mps = ep_mps(e);

		b[n++] = 7; b[n++] = TYPE_ENDPOINT;
		b[n++] = e->num | (e->in ? 0x80 : 0);
		b[n++] = e->type;
		b[n++] = mps & 0xFF; b[n++] = mps >> 8;
		b[n++] = e->type == 3 ? 1 : 0;
	}

	b[0] = 9; b[1] = TYPE_CONFIGURATION;
	b[2] = n & 0xFF; b[3] = n >> 8;
	b[4] = 1;		/* interfaces */
	b[5] = 1;		/* configuration value */
	b[6] = 0;
	b[7] = 0x80;		/* bus powered */
	b[8] = 250;		/* 500 mA */
	return n;
}

static void get_descriptor(unsigned value, unsigned wlength)
{
	uint8_t buf[256];
	unsigned len;

	switch (value >> 8) {
	case TYPE_DEVICE:
		memset(buf, 0, 18);
		buf[0] = 18; buf[1] = TYPE_DEVICE;
		buf[2] = 0x00; buf[3] = 0x02;		/* USB 2.0 */
		buf[7] = EP0_MPS;
		buf[8] = dev_info->vendor_id & 0xFF;  buf[9] = dev_info->vendor_id >> 8;
		buf[10] = dev_info->product_id & 0xFF; buf[11] = dev_info->product_id >> 8;
		buf[12] = dev_info->version_id & 0xFF; buf[13] = dev_info->version_id >> 8;
		buf[14] = 1; buf[15] = 2; buf[16] = 3;	/* strings */
		buf[17] = 1;				/* configurations */
		ep0_reply(buf, 18, wlength);
		return;
	case TYPE_CONFIGURATION:
		len = build_config(buf);
		ep0_reply(buf, len, wlength);
		return;
	case TYPE_STRING:
		switch (value & 0xFF) {
		case 0:
			buf[0] = 4; buf[1] = TYPE_STRING; buf[2] = 0x09; buf[3] = 0x04;
			len = 4;
			break;
		case 1: len = build_string(buf, dev_info->manufacturer); break;
		case 2: len = build_string(buf, dev_info->product); break;
		case 3: len = build_string(buf, dev_info->serialno); break;
		case 4: len = build_string(buf, the_gadget ? the_gadget->ifc_string : ""); break;
		default:
			ep0_stall();
			return;
		}
		ep0_reply(buf, len, wlength);
		return;
	default:
		/* device qualifier / other speed: not dual-speed capable */
		ep0_stall();
		return;
	}
}

/* ---- bulk transfers --------------------------------------------------- */

static void complete_req(struct udc_endpoint *ept, int status)
{
	struct udc_request *req = ept->req;

	/*
	 * PIO wrote OUT data through the cache, but aboot's hsusb_usb_read()
	 * invalidates the buffer afterwards (it assumes DMA): push the data
	 * to RAM first so that invalidate cannot discard it.
	 */
	if (req && !ept->in && ept->done)
		arch_clean_cache_range((addr_t)req->buf,
				       ROUNDUP(ept->done, CACHE_LINE));

	ept->req = NULL;
	if (req && req->complete)
		req->complete(req, ept->done, status);
}

static void out_arm(struct udc_endpoint *ept)
{
	unsigned mps = ep_mps(ept);
	unsigned left = ept->req->length - ept->done;
	unsigned pkts = (left + mps - 1) / mps;

	if (pkts == 0)
		pkts = 1;
	if (pkts > MAX_PKTCNT)
		pkts = MAX_PKTCNT;
	ept->chunk = pkts * mps;
	ept->last_pkt = mps;
	writel(DEPTSIZ_PKTCNT(pkts) | ept->chunk, R(DOEPTSIZ(ept->num)));
	writel(readl(R(DOEPCTL(ept->num))) | DEPCTL_EPENA | DEPCTL_CNAK,
	       R(DOEPCTL(ept->num)));
}

static void in_fill(struct udc_endpoint *ept)
{
	struct udc_request *req = ept->req;
	unsigned ep = ept->num;

	while (req && ept->done < req->length) {
		unsigned space = (readl(R(DTXFSTS(ep))) & 0xFFFF) * 4;
		unsigned n = req->length - ept->done;

		if (n > space)
			n = space;
		if (!n)
			break;
		fifo_write(ep, (uint8_t *)req->buf + ept->done, n);
		ept->done += n;
	}

	if (req && ept->done < req->length)
		writel(readl(R(DIEPEMPMSK)) | (1u << ep), R(DIEPEMPMSK));
	else
		writel(readl(R(DIEPEMPMSK)) & ~(1u << ep), R(DIEPEMPMSK));
}

static void in_start(struct udc_endpoint *ept)
{
	unsigned mps = ep_mps(ept), len = ept->req->length;
	unsigned pkts = len ? (len + mps - 1) / mps : 1;

	ept->done = 0;
	writel(DEPTSIZ_PKTCNT(pkts) | len, R(DIEPTSIZ(ept->num)));
	writel(readl(R(DIEPCTL(ept->num))) | DEPCTL_EPENA | DEPCTL_CNAK,
	       R(DIEPCTL(ept->num)));
	in_fill(ept);
}

static void activate_endpoints(void)
{
	unsigned i;

	for (i = 1; i < MAX_EPS; i++) {
		struct udc_endpoint *e;
		uint32_t ctl;

		if ((e = in_ep[i])) {
			ctl = DEPCTL_USBACTEP | DEPCTL_SETD0PID | DEPCTL_SNAK |
			      DEPCTL_EPTYPE(e->type) | ep_mps(e) | DEPCTL_TXFNUM(i);
			writel(ctl, R(DIEPCTL(i)));
			writel(readl(R(DAINTMSK)) | (1u << i), R(DAINTMSK));
		}
		if ((e = out_ep[i])) {
			ctl = DEPCTL_USBACTEP | DEPCTL_SETD0PID | DEPCTL_SNAK |
			      DEPCTL_EPTYPE(e->type) | ep_mps(e);
			writel(ctl, R(DOEPCTL(i)));
			writel(readl(R(DAINTMSK)) | (1u << (16 + i)), R(DAINTMSK));
		}
	}
}

static void fail_all(void)
{
	unsigned i;

	for (i = 1; i < MAX_EPS; i++) {
		if (in_ep[i] && in_ep[i]->req)
			complete_req(in_ep[i], -1);
		if (out_ep[i] && out_ep[i]->req)
			complete_req(out_ep[i], -1);
	}
}

/* ---- control requests ------------------------------------------------- */

static void ep0_setup(void)
{
	uint8_t type = setup_words[0] & 0xFF;
	uint8_t request = (setup_words[0] >> 8) & 0xFF;
	uint16_t value = setup_words[0] >> 16;
	uint16_t index = setup_words[1] & 0xFFFF;
	uint16_t length = setup_words[1] >> 16;
	uint16_t status = 0;

	ep0in.active = false;

	if ((type & 0x60) != 0) {	/* class / vendor: nothing to offer */
		ep0_stall();
		return;
	}

	switch (request) {
	case SET_ADDRESS:
		/* DWC2 takes the new address before the status stage */
		writel((readl(R(DCFG)) & ~DCFG_DEVADDR_MASK) |
		       DCFG_DEVADDR(value & 0x7F), R(DCFG));
		ep0_status();
		break;
	case GET_DESCRIPTOR:
		get_descriptor(value, length);
		break;
	case SET_CONFIGURATION:
		configuration = value;
		if (value) {
			activate_endpoints();
			if (!online) {
				online = true;
				if (the_gadget && the_gadget->notify)
					the_gadget->notify(the_gadget, UDC_EVENT_ONLINE);
			}
		}
		ep0_status();
		break;
	case GET_CONFIGURATION:
		ep0_reply(&configuration, 1, length);
		break;
	case GET_STATUS:
		if ((type & 0x1F) == 2) {
			unsigned ep = index & 0xF;
			uint32_t ctl = (index & 0x80) ? DIEPCTL(ep) : DOEPCTL(ep);
			if (ep < MAX_EPS && (readl(R(ctl)) & DEPCTL_STALL))
				status = 1;
		}
		ep0_reply(&status, 2, length);
		break;
	case CLEAR_FEATURE:
	case SET_FEATURE:
		if ((type & 0x1F) == 2 && value == 0) {
			unsigned ep = index & 0xF;
			uint32_t ctl = (index & 0x80) ? DIEPCTL(ep) : DOEPCTL(ep);
			if (ep < MAX_EPS) {
				if (request == SET_FEATURE)
					writel(readl(R(ctl)) | DEPCTL_STALL, R(ctl));
				else
					writel((readl(R(ctl)) & ~DEPCTL_STALL) |
					       (ep ? DEPCTL_SETD0PID : 0), R(ctl));
			}
		}
		ep0_status();
		break;
	case SET_INTERFACE:
		ep0_status();
		break;
	default:
		ep0_stall();
		break;
	}
}

/* ---- interrupt -------------------------------------------------------- */

static void bus_reset(void)
{
	unsigned i;

	for (i = 0; i < MAX_EPS; i++) {
		writel(readl(R(DOEPCTL(i))) | DEPCTL_SNAK, R(DOEPCTL(i)));
		if (i) {
			writel(0, R(DIEPCTL(i)));
			writel(0, R(DOEPCTL(i)));
		}
	}
	flush_fifos();
	writel(readl(R(DCFG)) & ~DCFG_DEVADDR_MASK, R(DCFG));
	writel((1u << 0) | (1u << 16), R(DAINTMSK));
	writel(0, R(DIEPEMPMSK));
	configuration = 0;
	ep0in.active = false;

	if (online) {
		online = false;
		fail_all();
		if (the_gadget && the_gadget->notify)
			the_gadget->notify(the_gadget, UDC_EVENT_OFFLINE);
	}
	ep0_arm_out();
}

static void rx_pop(void)
{
	uint32_t sts = readl(R(GRXSTSP));
	unsigned ep = GRXSTS_EPNUM(sts), cnt = GRXSTS_BCNT(sts);
	struct udc_endpoint *e;

	switch (GRXSTS_PKTSTS(sts)) {
	case PKTSTS_SETUP_DATA:
		setup_words[0] = readl(R(DFIFO(0)));
		setup_words[1] = readl(R(DFIFO(0)));
		break;
	case PKTSTS_OUT_DATA:
		e = ep < MAX_EPS ? out_ep[ep] : NULL;
		if (e && e->req) {
			unsigned room = e->req->length - e->done;
			unsigned keep = cnt < room ? cnt : room;

			fifo_read((uint8_t *)e->req->buf + e->done, cnt, keep);
			e->done += keep;
			e->last_pkt = cnt;
		} else {
			fifo_read(NULL, cnt, 0);	/* EP0 status ZLP / no request */
		}
		break;
	default:
		break;
	}
}

static enum handler_return udc_irq(void *arg)
{
	uint32_t sts = readl(R(GINTSTS)) & readl(R(GINTMSK));
	enum handler_return ret = INT_NO_RESCHEDULE;
	unsigned ep;

	if (sts & GINT_USBRST) {
		writel(GINT_USBRST, R(GINTSTS));
		bus_reset();
		ret = INT_RESCHEDULE;
	}
	if (sts & GINT_ENUMDONE) {
		writel(GINT_ENUMDONE, R(GINTSTS));
		high_speed = DSTS_ENUMSPD(readl(R(DSTS))) == 0;
		writel(readl(R(DIEPCTL(0))) & ~DEPCTL_MPS_MASK, R(DIEPCTL(0)));
		writel(readl(R(DCTL)) | DCTL_CGNPINNAK, R(DCTL));
	}
	if (sts & GINT_USBSUSP)
		writel(GINT_USBSUSP, R(GINTSTS));
	if (sts & GINT_WKUPINT)
		writel(GINT_WKUPINT, R(GINTSTS));

	/* RxFLvl is a level: drain before looking at XferCompl */
	while (readl(R(GINTSTS)) & GINT_RXFLVL)
		rx_pop();

	if (sts & (GINT_OEPINT | GINT_IEPINT)) {
		uint32_t daint = readl(R(DAINT)) & readl(R(DAINTMSK));

		for (ep = 0; ep < MAX_EPS; ep++) {
			uint32_t i;

			if (daint & (1u << (16 + ep))) {
				i = readl(R(DOEPINT(ep)));
				writel(i, R(DOEPINT(ep)));
				if (ep == 0) {
					if (i & DOEPINT_SETUP)
						ep0_setup();
					ep0_arm_out();
				} else if ((i & DEPINT_XFERCOMPL) && out_ep[ep] &&
					   out_ep[ep]->req) {
					struct udc_endpoint *e = out_ep[ep];
					unsigned mps = ep_mps(e);

					/* full chunk and more wanted: re-arm */
					if (e->done < e->req->length &&
					    e->last_pkt == mps &&
					    !(e->done % mps)) {
						out_arm(e);
					} else {
						complete_req(e, 0);
						ret = INT_RESCHEDULE;
					}
				}
			}

			if (daint & (1u << ep)) {
				i = readl(R(DIEPINT(ep)));
				if (!(readl(R(DIEPEMPMSK)) & (1u << ep)))
					i &= ~DIEPINT_TXFE;
				writel(i & ~DIEPINT_TXFE, R(DIEPINT(ep)));

				if (ep == 0) {
					if ((i & DEPINT_XFERCOMPL) && ep0in.active) {
						ep0in.done += ep0in.queued;
						if (ep0in.done < ep0in.len) {
							ep0_start_in();
						} else if (ep0in.zlp) {
							ep0in.zlp = false;
							ep0_start_in();
						} else {
							ep0in.active = false;
						}
					}
					continue;
				}
				if ((i & DIEPINT_TXFE) && in_ep[ep])
					in_fill(in_ep[ep]);
				if ((i & DEPINT_XFERCOMPL) && in_ep[ep] && in_ep[ep]->req) {
					complete_req(in_ep[ep], 0);
					ret = INT_RESCHEDULE;
				}
			}
		}
	}
	return ret;
}

/* ---- udc API ---------------------------------------------------------- */

struct udc_request *udc_request_alloc(void)
{
	return calloc(1, sizeof(struct udc_request));
}

void udc_request_free(struct udc_request *req)
{
	free(req);
}

struct udc_endpoint *udc_endpoint_alloc(unsigned type, unsigned maxpkt)
{
	struct udc_endpoint *e;
	bool in = type == UDC_TYPE_BULK_IN || type == UDC_TYPE_INTR_IN;
	unsigned *next = in ? &next_in : &next_out;

	if (*next >= MAX_EPS)
		return NULL;
	e = calloc(1, sizeof(*e));
	if (!e)
		return NULL;
	e->num = (*next)++;
	e->in = in;
	e->maxpkt = maxpkt;
	e->type = (type == UDC_TYPE_INTR_IN || type == UDC_TYPE_INTR_OUT) ? 3 : 2;
	if (in)
		in_ep[e->num] = e;
	else
		out_ep[e->num] = e;
	return e;
}

void udc_endpoint_free(struct udc_endpoint *ept)
{
	if (ept->in)
		in_ep[ept->num] = NULL;
	else
		out_ep[ept->num] = NULL;
	free(ept);
}

int udc_request_queue(struct udc_endpoint *ept, struct udc_request *req)
{
	enter_critical_section();
	if (!online || ept->req) {
		exit_critical_section();
		return -1;
	}
	ept->req = req;
	ept->done = 0;
	if (ept->in)
		in_start(ept);
	else
		out_arm(ept);
	exit_critical_section();
	return 0;
}

int udc_request_cancel(struct udc_endpoint *ept, struct udc_request *req)
{
	enter_critical_section();
	if (ept->req == req)
		ept->req = NULL;
	exit_critical_section();
	return 0;
}

/*
 * aboot's fastboot_init() passes pointers into its own stack frame (the
 * serial number buffer): copy everything the descriptors need now.
 */
static struct udc_device dev_copy;
static char str_manufacturer[64], str_product[64], str_serial[64];

int udc_init(struct udc_device *devinfo)
{
	unsigned i, depth, start;

	dev_copy = *devinfo;
	strlcpy(str_manufacturer, devinfo->manufacturer ?: "", sizeof(str_manufacturer));
	strlcpy(str_product, devinfo->product ?: "", sizeof(str_product));
	strlcpy(str_serial, devinfo->serialno ?: "", sizeof(str_serial));
	dev_copy.manufacturer = str_manufacturer;
	dev_copy.product = str_product;
	dev_copy.serialno = str_serial;
	dev_info = &dev_copy;

	usb_route_port();

	/* Linux dwc2 may leave the PHY clock stopped / power gated: the core
	 * soft reset never completes in that state, so ungate first. */
	writel(0, R(PCGCCTL));
	usb_phy_init();

	for (i = 0; i < 10000 && !(readl(R(GRSTCTL)) & GRSTCTL_AHBIDLE); i++)
		udelay(10);
	writel(GRSTCTL_CSFTRST, R(GRSTCTL));
	if (!wait_clear(GRSTCTL, GRSTCTL_CSFTRST)) {
		dprintf(CRITICAL, "udc: core soft reset stuck (GRSTCTL 0x%08x)\n",
			readl(R(GRSTCTL)));
		return -1;
	}

	/* No VBUS sensing wired to the core here, and Linux may have left a
	 * B-session override at "invalid": force B-session valid. */
	writel((readl(R(GOTGCTL)) & ~(0xFu << 4)) | (0x3u << 6), R(GOTGCTL));

	/* Exynos4210: 16-bit UTMI+, turnaround 5; forced device mode */
	writel(GUSBCFG_FORCEDEVMODE | GUSBCFG_TRDTIM(5) | GUSBCFG_PHYIF16 |
	       GUSBCFG_TOUTCAL(7), R(GUSBCFG));
	mdelay(25);

	writel(DCTL_SFTDISCON, R(DCTL));
	writel(0, R(DCFG));		/* high speed */
	writel(0, R(PCGCCTL));

	depth = readl(R(GHWCFG3)) >> 16;
	writel(RX_FIFO_WORDS, R(GRXFSIZ));
	writel((EP0_TXF_WORDS << 16) | RX_FIFO_WORDS, R(GNPTXFSIZ));
	start = RX_FIFO_WORDS + EP0_TXF_WORDS;
	for (i = 1; i < MAX_EPS; i++) {
		writel((EPN_TXF_WORDS << 16) | start, R(DIEPTXF(i)));
		start += EPN_TXF_WORDS;
	}
	flush_fifos();

	writel(DEPINT_XFERCOMPL, R(DIEPMSK));
	writel(DEPINT_XFERCOMPL | DOEPINT_SETUP, R(DOEPMSK));
	writel((1u << 0) | (1u << 16), R(DAINTMSK));
	writel(0, R(DIEPEMPMSK));
	writel(0xFFFFFFFF, R(GINTSTS));
	writel(GINT_DEVICE_MASK, R(GINTMSK));
	writel(GAHBCFG_GLBLINTRMSK | GAHBCFG_TXFEMPLVL, R(GAHBCFG));

	dprintf(INFO, "udc: DWC2 %08x, FIFO %u words (using %u)\n",
		readl(R(GSNPSID)), depth, start);
	return 0;
}

int udc_register_gadget(struct udc_gadget *gadget)
{
	if (the_gadget) {
		dprintf(CRITICAL, "udc: only one gadget supported\n");
		return -1;
	}
	the_gadget = gadget;
	return 0;
}

int udc_start(void)
{
	register_int_handler(EXYNOS4_IRQ_USB_OTG, udc_irq, NULL);
	unmask_interrupt(EXYNOS4_IRQ_USB_OTG);
	ep0_arm_out();
	writel(readl(R(DCTL)) & ~DCTL_SFTDISCON, R(DCTL));	/* D+ pull-up */
	dprintf(INFO, "udc: connected\n");
	return 0;
}

int udc_stop(void)
{
	writel(readl(R(DCTL)) | DCTL_SFTDISCON, R(DCTL));
	mask_interrupt(EXYNOS4_IRQ_USB_OTG);
	writel(0, R(GAHBCFG));
	return 0;
}
