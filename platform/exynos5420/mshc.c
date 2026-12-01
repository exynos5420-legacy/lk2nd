// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos4210 internal eMMC on the DesignWare MSHC ("dwmci") at 0x12550000,
 * PIO, as the block backend of the msm mmc_wrapper API (mmc_wrapper.c).
 *
 * Port of Exynos441xPkg Drivers/SdCardDxe (Mshci.c, MmcCore.c, eMMC board
 * bring-up), which works on the GT-N7000.  Like there: 1-bit bus, <= 20 MHz.
 *
 * The GT-N7000 moviNAND (VYL00M) has the Samsung eMMC "brick bug": this
 * driver never issues ERASE/TRIM/secure-erase (no erase backend at all).
 */
#include <debug.h>
#include <reg.h>
#include <string.h>
#include <stdint.h>
#include <platform.h>
#include <platform/timer.h>
#include <dt-bindings/lk2nd/gpio-exynos.h>
#include <fastboot.h>
#include <stdlib.h>
#include <stdarg.h>
#include <printf.h>
#include "exynos5420.h"

void exynos_gpio_cfg(uint32_t num, unsigned func, unsigned pud);

#define MSHC_BASE		0x12550000
#define R(x)			(MSHC_BASE + (x))

#define MSHCI_CTRL		0x00
#define MSHCI_PWREN		0x04
#define MSHCI_CLKDIV		0x08
#define MSHCI_CLKENA		0x10
#define MSHCI_TMOUT		0x14
#define MSHCI_CTYPE		0x18
#define MSHCI_BLKSIZ		0x1C
#define MSHCI_BYTCNT		0x20
#define MSHCI_INTMSK		0x24
#define MSHCI_CMDARG		0x28
#define MSHCI_CMD		0x2C
#define MSHCI_RESP0		0x30
#define MSHCI_RINTSTS		0x44
#define MSHCI_STATUS		0x48
#define MSHCI_FIFOTH		0x4C
#define MSHCI_VERID		0x6C
#define MSHCI_HCON		0x70
#define MSHCI_BMOD		0x80
#define MSHCI_FIFODAT		0x100

#define CTRL_RESET		(1u << 0)
#define CTRL_FIFO_RESET		(1u << 1)
#define CTRL_DMA_RESET		(1u << 2)
#define CTRL_ALL_RESET		(CTRL_RESET | CTRL_FIFO_RESET | CTRL_DMA_RESET)
#define CTRL_INT_ENABLE		(1u << 4)

#define CMD_RESP_EXP		(1u << 6)
#define CMD_RESP_LEN		(1u << 7)
#define CMD_CHECK_CRC		(1u << 8)
#define CMD_DATA_EXP		(1u << 9)
#define CMD_RW			(1u << 10)
#define CMD_WAIT_PRV_DAT	(1u << 13)
#define CMD_STOP_ABORT		(1u << 14)
#define CMD_SEND_INIT		(1u << 15)
#define CMD_SEND_CLK_ONLY	(1u << 21)
#define CMD_START		(1u << 31)
#define CMD_ONLY_CLK		(CMD_START | CMD_SEND_CLK_ONLY | CMD_WAIT_PRV_DAT)

#define INT_RE			(1u << 1)
#define INT_CDONE		(1u << 2)
#define INT_DTO			(1u << 3)
#define INT_RCRC		(1u << 6)
#define INT_DCRC		(1u << 7)
#define INT_RTO			(1u << 8)
#define INT_DRTO		(1u << 9)
#define INT_HTO			(1u << 10)
#define INT_HLE			(1u << 12)
#define INT_SBE			(1u << 13)
#define INT_EBE			(1u << 15)
#define INT_ERR			(INT_RE | INT_RCRC | INT_DCRC | INT_RTO | INT_DRTO | \
				 INT_HTO | INT_HLE | INT_SBE | INT_EBE)

#define STATUS_FIFO_COUNT(s)	(((s) >> 17) & 0x1FFF)
/* 32 words: FIFOTH watermarks from sboot are 16/16 (depth / 2); the
 * downstream platform data value 0x80 overflows the FIFO on writes */
#define FIFO_DEPTH		0x20

/* host flags */
#define F_RESP_NONE		0x00
#define F_RESP_SHORT		0x01
#define F_RESP_LONG		0x02
#define F_RESP_BUSY		0x04
#define F_DATA			0x10
#define F_WRITE			0x20
#define F_NO_CRC		0x40

/* clocks (EDK2 ClockDxe) */
#define CMU_BASE		0x10030000
#define CLKSRC_FSYS		(CMU_BASE + 0xC240)
#define CLKSRC_MASK_FSYS	(CMU_BASE + 0xC340)
#define CLKDIV_FSYS3		(CMU_BASE + 0xC54C)
#define CLKGATE_IP_FSYS		(CMU_BASE + 0xC940)
#define MPLL_CON0		(CMU_BASE + 0x14108)
#define XTAL_HZ			24000000u

/* board: eMMC_EN = GPK0(2); CLK/CMD/DAT0-3 = GPK0 func 3; DAT4-7 = GPK1[3:6] f4 */
#define GPK0(n)			EXYNOS_GPIO(2, 0x040, n)
#define GPK1(n)			EXYNOS_GPIO(2, 0x060, n)
#define GPK0DAT			0x11000044
#define GPK0DRV			0x1100004C
#define GPK1DRV			0x1100006C

#define BLOCK_SIZE		512
#define TRANSFER_HZ		20000000u
#define MAX_CHUNK		1024

#define OCR_BUSY		0x80000000u
#define OCR_HCS			0x40000000u
#define OCR_VDD_MMC		0x00FF8080u
#define R1_STATE(r)		(((r) >> 9) & 0xF)

static struct {
	uint32_t sclk;
	uint16_t rca;
	bool high_capacity;
	uint64_t blocks;
	uint8_t card_type;	/* EXT_CSD[196] */
	unsigned width;
} card;

/* ---- clocks / board --------------------------------------------------- */

static uint32_t mpll_rate(void)
{
	uint32_t con = readl(MPLL_CON0);
	uint32_t m = (con >> 16) & 0x3FF, p = (con >> 8) & 0x3F, s = con & 7;

	if (!p)
		return 0;
	return (uint32_t)(((uint64_t)XTAL_HZ * m) / (p << (s ? s - 1 : 0)));
}

static uint32_t sclk_dwmci_rate(void)
{
	uint32_t mux = (readl(CLKSRC_FSYS) >> 16) & 0xF;
	uint32_t div = readl(CLKDIV_FSYS3);
	uint32_t parent = (mux == 6) ? mpll_rate() : (mux <= 1 ? XTAL_HZ : 0);

	if (!parent)
		return 80000000;
	return parent / (((div >> 0) & 0xF) + 1) / (((div >> 8) & 0xFF) + 1);
}

static void emmc_board_init(unsigned off_us)
{
	unsigned pin;

	/* eMMC_EN low, bus pins inputs: card fully unpowered */
	writel(readl(GPK0DAT) & ~(1u << 2), GPK0DAT);
	exynos_gpio_cfg(GPK0(2), 1, 0);
	for (pin = 0; pin <= 6; pin++)
		if (pin != 2)
			exynos_gpio_cfg(GPK0(pin), 0, 0);
	for (pin = 3; pin <= 6; pin++)
		exynos_gpio_cfg(GPK1(pin), 0, 0);
	udelay(off_us);

	for (pin = 0; pin <= 6; pin++)
		if (pin != 2)
			exynos_gpio_cfg(GPK0(pin), 3, 0);
	for (pin = 3; pin <= 6; pin++)
		exynos_gpio_cfg(GPK1(pin), 4, 0);
	writel(0x2AAA, GPK0DRV);
	writel(0x2AAA, GPK1DRV);

	writel(readl(GPK0DAT) | (1u << 2), GPK0DAT);
	mdelay(30);
}

/* ---- host ------------------------------------------------------------- */

static int wait_cmd_free(unsigned ms)
{
	while (ms--) {
		if (!(readl(R(MSHCI_CMD)) & CMD_START))
			return 0;
		mdelay(1);
	}
	return -1;
}

static int send_cmd(unsigned cmd, uint32_t arg, unsigned flags, uint32_t *resp)
{
	uint32_t reg = cmd | CMD_START, st;
	unsigned i;

	if (wait_cmd_free(1000)) {
		dprintf(CRITICAL, "mshc: CMD_START stuck\n");
		return -1;
	}
	writel(0xFFFFFFFF, R(MSHCI_RINTSTS));
	writel(arg, R(MSHCI_CMDARG));

	if (cmd == 0)
		reg |= CMD_SEND_INIT;
	else if (cmd == 12)
		reg |= CMD_STOP_ABORT;
	else if (flags & F_DATA)
		reg |= CMD_WAIT_PRV_DAT;
	if (!(flags & F_NO_CRC))
		reg |= CMD_CHECK_CRC;
	if (flags & F_DATA) {
		reg |= CMD_DATA_EXP;
		if (flags & F_WRITE)
			reg |= CMD_RW;
	}
	if (flags & F_RESP_LONG)
		reg |= CMD_RESP_EXP | CMD_RESP_LEN;
	else if (flags & (F_RESP_SHORT | F_RESP_BUSY))
		reg |= CMD_RESP_EXP;

	writel(reg, R(MSHCI_CMD));

	for (i = 0; i < 5000; i++) {
		st = readl(R(MSHCI_RINTSTS));
		if (st & INT_ERR) {
			writel(st, R(MSHCI_RINTSTS));
			if (cmd != 1)	/* CMD1 polling may time out benignly */
				dprintf(INFO, "mshc: cmd%u err 0x%x\n", cmd, st);
			return -1;
		}
		if (st & INT_CDONE) {
			writel(INT_CDONE, R(MSHCI_RINTSTS));
			if (resp) {
				resp[0] = readl(R(MSHCI_RESP0));
				resp[1] = readl(R(MSHCI_RESP0 + 4));
				resp[2] = readl(R(MSHCI_RESP0 + 8));
				resp[3] = readl(R(MSHCI_RESP0 + 12));
			}
			return 0;
		}
		udelay(200);
	}
	dprintf(CRITICAL, "mshc: cmd%u no CDONE (RINTSTS 0x%x)\n", cmd,
		readl(R(MSHCI_RINTSTS)));
	return -1;
}

static int set_clock(uint32_t hz)
{
	uint32_t div;

	wait_cmd_free(1000);
	writel(0, R(MSHCI_CLKENA));
	writel(CMD_ONLY_CLK, R(MSHCI_CMD));
	if (wait_cmd_free(1000))
		return -1;

	div = hz >= card.sclk ? 0 : (card.sclk + 2 * hz - 1) / (2 * hz);
	if (div > 0xFF)
		div = 0xFF;
	writel(div, R(MSHCI_CLKDIV));
	writel(1, R(MSHCI_CLKENA));
	writel(CMD_ONLY_CLK, R(MSHCI_CMD));
	return wait_cmd_free(1000);
}

static void prepare_data(unsigned blocks)
{
	unsigned i;

	writel(readl(R(MSHCI_CTRL)) | CTRL_FIFO_RESET, R(MSHCI_CTRL));
	for (i = 0; i < 1000 && (readl(R(MSHCI_CTRL)) & CTRL_FIFO_RESET); i++)
		udelay(10);
	writel(0xFFFFFFFF, R(MSHCI_TMOUT));
	writel(BLOCK_SIZE, R(MSHCI_BLKSIZ));
	writel(blocks * BLOCK_SIZE, R(MSHCI_BYTCNT));
}

/* buf must be 4-byte aligned */
static int xfer_data(bool rd, unsigned blocks, uint32_t *buf)
{
	unsigned total = blocks * BLOCK_SIZE / 4, done = 0, idle = 0, cnt;
	uint32_t st;

	while (done < total) {
		st = readl(R(MSHCI_RINTSTS));
		if (st & INT_ERR) {
			writel(st, R(MSHCI_RINTSTS));
			dprintf(CRITICAL, "mshc: data err 0x%x after %u words\n", st, done);
			return -1;
		}
		cnt = STATUS_FIFO_COUNT(readl(R(MSHCI_STATUS)));
		if (!rd)
			cnt = FIFO_DEPTH - cnt;
		if (!cnt) {
			if (++idle > 500000) {
				dprintf(CRITICAL, "mshc: FIFO stalled after %u words\n", done);
				return -1;
			}
			udelay(1);
			continue;
		}
		idle = 0;
		for (; cnt && done < total; cnt--, done++) {
			if (rd)
				buf[done] = readl(R(MSHCI_FIFODAT));
			else
				writel(buf[done], R(MSHCI_FIFODAT));
		}
	}

	for (idle = 0; idle < 500000; idle++) {
		st = readl(R(MSHCI_RINTSTS));
		if (st & INT_ERR) {
			writel(st, R(MSHCI_RINTSTS));
			return -1;
		}
		if (st & INT_DTO) {
			writel(st, R(MSHCI_RINTSTS));
			return 0;
		}
		udelay(1);
	}
	return -1;
}

/* ---- card ------------------------------------------------------------- */

static int wait_tran(void)
{
	uint32_t r[4] = { 0 };
	unsigned i;

	for (i = 0; i < 1000; i++) {
		if (!send_cmd(13, (uint32_t)card.rca << 16, F_RESP_SHORT, r) &&
		    R1_STATE(r[0]) == 4)
			return 0;
		mdelay(1);
	}
	dprintf(CRITICAL, "mshc: card not in tran (0x%x)\n", r[0]);
	return -1;
}

static int read_ext_csd(void)
{
	static uint32_t ext[BLOCK_SIZE / 4];
	uint32_t r[4];
	uint8_t *b = (uint8_t *)ext;

	prepare_data(1);
	if (send_cmd(8, 0, F_RESP_SHORT | F_DATA, r) || xfer_data(true, 1, ext))
		return -1;

	card.blocks = b[212] | (b[213] << 8) | (b[214] << 16) | ((uint32_t)b[215] << 24);
	card.card_type = b[196];
	dprintf(INFO, "mshc: EXT_CSD rev %u, %llu sectors\n", b[192], card.blocks);
	return card.blocks ? 0 : -1;
}

/*
 * 8-bit bus + high-speed timing.  CMD6 SWITCH only writes EXT_CSD mode
 * bytes (no erase: safe with the VYL00M brick bug).  Verified by re-reading
 * EXT_CSD; on any failure we drop back to 1-bit @ TRANSFER_HZ.
 */
#define EXT_CSD_BUS_WIDTH	183
#define EXT_CSD_HS_TIMING	185
#define HS_HZ			52000000u

static int mmc_switch(unsigned index, unsigned value)
{
	uint32_t r[4];

	if (send_cmd(6, (3u << 24) | (index << 16) | (value << 8), F_RESP_BUSY, r))
		return -1;
	return wait_tran();
}

static void tune_bus(void)
{
	uint64_t blocks = card.blocks;

	if (mmc_switch(EXT_CSD_BUS_WIDTH, 2))
		goto fallback;
	writel(1u << 16, R(MSHCI_CTYPE));	/* 8-bit */
	card.width = 8;

	if (card.card_type & 0x2) {		/* HS 52 MHz supported */
		if (mmc_switch(EXT_CSD_HS_TIMING, 1) || set_clock(HS_HZ))
			goto fallback;
	}
	if (read_ext_csd() || card.blocks != blocks)
		goto fallback;
	return;

fallback:
	dprintf(CRITICAL, "mshc: 8-bit/HS switch failed, staying 1-bit\n");
	mmc_switch(EXT_CSD_HS_TIMING, 0);
	mmc_switch(EXT_CSD_BUS_WIDTH, 0);
	writel(0, R(MSHCI_CTYPE));
	card.width = 1;
	set_clock(TRANSFER_HZ);
	card.blocks = blocks;
}

static int card_init(void)
{
	uint32_t r[4] = { 0 }, ocr = 0;
	unsigned i;

	if (send_cmd(0, 0, F_RESP_NONE | F_NO_CRC, NULL))
		return -1;

	send_cmd(1, 0, F_RESP_SHORT | F_NO_CRC, r);
	for (i = 0; i < 3000; i++) {
		if (send_cmd(1, OCR_HCS | OCR_VDD_MMC, F_RESP_SHORT | F_NO_CRC, r))
			return -1;
		if (r[0] & OCR_BUSY) {
			ocr = r[0];
			break;
		}
		mdelay(1);
	}
	if (!ocr) {
		dprintf(CRITICAL, "mshc: CMD1 busy forever (OCR 0x%x)\n", r[0]);
		return -1;
	}
	card.high_capacity = !!(ocr & OCR_HCS);

	if (send_cmd(2, 0, F_RESP_LONG, r))
		return -1;
	dprintf(INFO, "mshc: CID %08x %08x %08x %08x\n", r[3], r[2], r[1], r[0]);

	card.rca = 1;
	if (send_cmd(3, 1u << 16, F_RESP_SHORT, r))
		return -1;
	if (send_cmd(9, 1u << 16, F_RESP_LONG, r))
		return -1;
	if (send_cmd(7, 1u << 16, F_RESP_BUSY, r))
		return -1;

	if (card.high_capacity) {
		if (read_ext_csd())
			return -1;
	} else {
		/* not expected on a 16 GB moviNAND */
		dprintf(CRITICAL, "mshc: byte-addressed card not supported\n");
		return -1;
	}

	card.width = 1;
	if (set_clock(TRANSFER_HZ))
		return -1;
	tune_bus();
	return 0;
}

static uint32_t fifoth_at_boot;

static int host_init(void)
{
	unsigned i;

	if (!fifoth_at_boot)
		fifoth_at_boot = readl(R(MSHCI_FIFOTH));

	writel(readl(CLKGATE_IP_FSYS) | (1u << 9), CLKGATE_IP_FSYS);
	writel(readl(CLKSRC_MASK_FSYS) | (1u << 16), CLKSRC_MASK_FSYS);
	card.sclk = sclk_dwmci_rate();

	writel(CTRL_ALL_RESET, R(MSHCI_CTRL));
	for (i = 0; i < 1000 && (readl(R(MSHCI_CTRL)) & CTRL_ALL_RESET); i++)
		udelay(100);
	if (readl(R(MSHCI_CTRL)) & CTRL_ALL_RESET)
		return -1;

	writel(1, R(MSHCI_BMOD));	/* IDMAC reset, PIO only */
	writel(0, R(MSHCI_BMOD));
	writel(1, R(MSHCI_PWREN));
	writel(0, R(MSHCI_CTYPE));	/* 1-bit */
	writel(0xFFFFFFFF, R(MSHCI_TMOUT));
	writel(0, R(MSHCI_INTMSK));
	writel(0xFFFFFFFF, R(MSHCI_RINTSTS));
	writel(CTRL_INT_ENABLE, R(MSHCI_CTRL));

	return set_clock(400000);
}

/* ---- block IO --------------------------------------------------------- */

static int xfer_blocks(bool rd, uint32_t lba, unsigned count, uint32_t *buf)
{
	uint32_t r[4];

	while (count) {
		unsigned chunk = count > MAX_CHUNK ? MAX_CHUNK : count;
		unsigned cmd = rd ? (chunk > 1 ? 18 : 17) : (chunk > 1 ? 25 : 24);

		prepare_data(chunk);
		if (send_cmd(cmd, lba, F_RESP_SHORT | F_DATA | (rd ? 0 : F_WRITE), r) ||
		    xfer_data(rd, chunk, buf)) {
			if (chunk > 1)
				send_cmd(12, 0, F_RESP_BUSY, r);
			wait_tran();
			dprintf(CRITICAL, "mshc: %s lba %u x%u failed\n",
				rd ? "read" : "write", lba, chunk);
			return -1;
		}
		if (chunk > 1 && send_cmd(12, 0, F_RESP_BUSY, r))
			return -1;
		if (!rd && wait_tran())	/* writes: wait for programming */
			return -1;

		lba += chunk;
		count -= chunk;
		buf += chunk * BLOCK_SIZE / 4;
	}
	return 0;
}

static uint32_t bounce[BLOCK_SIZE / 4];

static int mshc_rw(bool rd, uint64_t addr, uint8_t *buf, uint32_t len)
{
	uint32_t lba = addr / BLOCK_SIZE, off = addr % BLOCK_SIZE;

	if ((addr + len + BLOCK_SIZE - 1) / BLOCK_SIZE > card.blocks)
		return -1;

	while (len) {
		/* aligned bulk: straight into the caller's buffer */
		if (!off && len >= BLOCK_SIZE && !((uintptr_t)buf & 3)) {
			unsigned n = len / BLOCK_SIZE;

			if (xfer_blocks(rd, lba, n, (uint32_t *)buf))
				return -1;
			lba += n;
			buf += n * BLOCK_SIZE;
			len -= n * BLOCK_SIZE;
			continue;
		}

		/* partial / unaligned block through the bounce buffer */
		{
			unsigned n = BLOCK_SIZE - off;

			if (n > len)
				n = len;
			if (rd) {
				if (xfer_blocks(true, lba, 1, bounce))
					return -1;
				memcpy(buf, (uint8_t *)bounce + off, n);
			} else {
				/* partial block: read-modify-write */
				if ((off || n != BLOCK_SIZE) &&
				    xfer_blocks(true, lba, 1, bounce))
					return -1;
				memcpy((uint8_t *)bounce + off, buf, n);
				if (xfer_blocks(false, lba, 1, bounce))
					return -1;
			}
			lba++;
			buf += n;
			len -= n;
			off = 0;
		}
	}
	return 0;
}

static int mshc_read(uint64_t addr, void *buf, uint32_t len)
{
	return mshc_rw(true, addr, buf, len);
}

static int mshc_write(uint64_t addr, const void *buf, uint32_t len)
{
	return mshc_rw(false, addr, (uint8_t *)buf, len);
}

static uint32_t mshc_block_size(void)
{
	return BLOCK_SIZE;
}

static uint64_t mshc_capacity(void)
{
	return card.blocks * BLOCK_SIZE;
}

static const struct exynos_mmc_ops mshc_ops = {
	.name = "eMMC (DW-MSHC)",
	.block_size = mshc_block_size,
	.capacity = mshc_capacity,
	.read = mshc_read,
	.write = mshc_write,
	.erase = NULL,	/* brick bug: never erase */
};

void exynos_mshc_init(void)
{
	unsigned attempt;
	time_t t0 = current_time();

	for (attempt = 0; attempt < 2; attempt++) {
		emmc_board_init(attempt ? 1000000 : 100000);
		if (host_init()) {
			dprintf(CRITICAL, "mshc: host init failed\n");
			continue;
		}
		if (card_init()) {
			dprintf(CRITICAL, "mshc: card init attempt %u failed\n", attempt);
			continue;
		}
		dprintf(INFO, "mshc: eMMC ready in %u ms (sclk %u Hz, %u-bit, CLKDIV %u)\n",
			(unsigned)(current_time() - t0), card.sclk, card.width,
			readl(R(MSHCI_CLKDIV)));
		exynos_mmc_register(&mshc_ops);
		return;
	}
	dprintf(CRITICAL, "mshc: no eMMC\n");
}

/* ---- fastboot debug: oem mshc regs / oem mshc test <lba> <count> -------- */

static void fb_printf(const char *fmt, ...)
{
	char buf[MAX_RSP_SIZE];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	fastboot_info(buf);
}

static void cmd_oem_mshc_regs(const char *arg, void *data, unsigned sz)
{
	fb_printf("VERID %08x HCON %08x", readl(R(MSHCI_VERID)), readl(R(MSHCI_HCON)));
	fb_printf("FIFOTH %08x (boot %08x)", readl(R(MSHCI_FIFOTH)), fifoth_at_boot);
	fb_printf("CTRL %08x CTYPE %08x", readl(R(MSHCI_CTRL)), readl(R(MSHCI_CTYPE)));
	fb_printf("STATUS %08x RINT %08x", readl(R(MSHCI_STATUS)), readl(R(MSHCI_RINTSTS)));
	fb_printf("CLKDIV %08x sclk %u", readl(R(MSHCI_CLKDIV)), card.sclk);
	fastboot_okay("");
}
FASTBOOT_REGISTER("oem mshc regs", cmd_oem_mshc_regs);

static void cmd_oem_mshc_test(const char *arg, void *data, unsigned sz)
{
	uint32_t lba = 0, n = 1, i, bad = 0;
	uint32_t *w = data, *r;
	char *end;

	lba = strtoul(arg, &end, 0);
	if (*end == ' ')
		n = strtoul(end + 1, NULL, 0);
	if (!lba || !n || n > 4096) {
		fastboot_fail("usage: oem mshc test <lba> <count>");
		return;
	}
	r = w + n * BLOCK_SIZE / 4;

	for (i = 0; i < n * BLOCK_SIZE / 4; i++)
		w[i] = 0xA5000000 | i;
	memset(r, 0x5A, n * BLOCK_SIZE);

	if (xfer_blocks(false, lba, n, w)) {
		fb_printf("write failed, RINT %08x STATUS %08x",
			  readl(R(MSHCI_RINTSTS)), readl(R(MSHCI_STATUS)));
		fastboot_fail("write");
		return;
	}
	if (xfer_blocks(true, lba, n, r)) {
		fastboot_fail("read");
		return;
	}
	for (i = 0; i < n * BLOCK_SIZE / 4; i++) {
		if (r[i] != w[i]) {
			if (bad < 6)
				fb_printf("word %u: got %08x want %08x", i, r[i], w[i]);
			bad++;
		}
	}
	fb_printf("%u blocks @ %u: %u bad words of %u", n, lba, bad,
		  n * BLOCK_SIZE / 4);
	fastboot_okay("");
}
FASTBOOT_REGISTER("oem mshc test", cmd_oem_mshc_test);
