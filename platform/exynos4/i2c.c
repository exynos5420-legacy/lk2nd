// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos4 (s3c2410-style) I2C master, polled.  Port of Exynos441xPkg
 * I2CDxe, itself following u-boot drivers/i2c/s3c24x0_i2c.c.  Controllers
 * at 0x13860000 + bus * 0x10000, clocked by ACLK_100.
 */
#include <debug.h>
#include <reg.h>
#include <stdint.h>
#include <platform/timer.h>
#include "exynos4.h"

#define I2C_BASE(bus)		(0x13860000 + (bus) * 0x10000)
#define CLKGATE_IP_PERIL	0x1003C950

#define IICCON		0x00
#define IICSTAT		0x04
#define IICADD		0x08
#define IICDS		0x0C

#define IICCON_ACKEN	(1u << 7)
#define IICCON_TXDIV	(1u << 6)
#define IICCON_IRQEN	(1u << 5)
#define IICCON_IRQPEND	(1u << 4)
#define IICSTAT_RX	(2u << 6)
#define IICSTAT_TX	(3u << 6)
#define IICSTAT_START	(1u << 5)
#define IICSTAT_BSY	(1u << 5)
#define IICSTAT_TXRXEN	(1u << 4)
#define IICSTAT_NACK	(1u << 0)

#define I2C_IN_HZ	100000000
#define I2C_BUS_HZ	100000
#define I2C_TIMEOUT_US	10000

static void i2c_init(uint32_t base)
{
	uint32_t pres = 16, div = 0, con;

	if (I2C_IN_HZ / pres / 17 > I2C_BUS_HZ)
		pres = 512;
	while (I2C_IN_HZ / pres / (div + 1) > I2C_BUS_HZ)
		div++;

	con = (div & 0xF) | IICCON_ACKEN | IICCON_IRQEN;
	if (pres == 512)
		con |= IICCON_TXDIV;
	writel(con, base + IICCON);
	writel(0, base + IICSTAT);
	writel(0, base + IICADD);
	writel(IICSTAT_TX | IICSTAT_TXRXEN, base + IICSTAT);
}

/* 0 = done, 1 = NACK, 2 = timeout */
static int i2c_wait(uint32_t base)
{
	unsigned t;

	for (t = 0; t < I2C_TIMEOUT_US; t++) {
		if (readl(base + IICCON) & IICCON_IRQPEND)
			return (readl(base + IICSTAT) & IICSTAT_NACK) ? 1 : 0;
		udelay(1);
	}
	return 2;
}

static void i2c_next(uint32_t base)
{
	writel(readl(base + IICCON) & ~IICCON_IRQPEND, base + IICCON);
}

static int i2c_msg(uint32_t base, uint8_t chip, uint8_t *buf, unsigned len,
		   int rd, int seq)
{
	uint32_t mode = rd ? IICSTAT_RX : IICSTAT_TX;
	unsigned i;
	int ret;

	writel(readl(base + IICCON) | IICCON_ACKEN, base + IICCON);
	writel(IICSTAT_TXRXEN | mode, base + IICSTAT);
	writel((chip << 1) | (rd ? 1 : 0), base + IICDS);
	udelay(1);
	writel(IICSTAT_TXRXEN | IICSTAT_START | mode, base + IICSTAT);
	if (seq)
		i2c_next(base);

	ret = i2c_wait(base);
	if (ret)
		return ret;

	for (i = 0; !ret && i < len; i++) {
		if (rd) {
			if (i == len - 1)
				writel(readl(base + IICCON) & ~IICCON_ACKEN, base + IICCON);
			i2c_next(base);
			ret = i2c_wait(base);
			buf[i] = readl(base + IICDS);
		} else {
			writel(buf[i], base + IICDS);
			i2c_next(base);
			ret = i2c_wait(base);
		}
	}
	if (rd && ret == 1)
		ret = 0;	/* NACK after the last byte read is normal */
	return ret;
}

/* Write wlen bytes, then (repeated start) read rlen bytes. 0 on success. */
int exynos_i2c_xfer(unsigned bus, uint8_t chip, uint8_t *wbuf, unsigned wlen,
		    uint8_t *rbuf, unsigned rlen)
{
	uint32_t base = I2C_BASE(bus);
	unsigned t;
	int ret = 0, rd_last = 0;

	writel(readl(CLKGATE_IP_PERIL) | (1u << (6 + bus)), CLKGATE_IP_PERIL);
	i2c_init(base);

	for (t = 0; readl(base + IICSTAT) & IICSTAT_BSY; t++) {
		if (t >= I2C_TIMEOUT_US) {
			dprintf(CRITICAL, "i2c%u: bus busy\n", bus);
			return -1;
		}
		udelay(1);
	}

	if (wlen)
		ret = i2c_msg(base, chip, wbuf, wlen, 0, 0);
	if (!ret && rlen) {
		ret = i2c_msg(base, chip, rbuf, rlen, 1, wlen != 0);
		rd_last = 1;
	}

	/* STOP */
	writel(IICSTAT_TXRXEN | (rd_last ? IICSTAT_RX : IICSTAT_TX), base + IICSTAT);
	i2c_next(base);

	if (ret)
		dprintf(CRITICAL, "i2c%u: chip 0x%02x %s\n", bus, chip,
			ret == 1 ? "NACK" : "timeout");
	return ret ? -1 : 0;
}
