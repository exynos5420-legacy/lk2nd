// SPDX-License-Identifier: BSD-3-Clause
/*
 * Exynos5420 internal eMMC on DesignWare MMC channel 0 (dw_mmc @ 0x12200000),
 * as the block backend of the msm mmc_wrapper API (mmc_wrapper.c).
 *
 * Host layer: port of Exynos5420Pkg Drivers/SdCardDxe (Dwmci.c, eMMC board
 * bring-up), which works on the SM-P900.  Differences from Exynos4:
 *   - FIFO PIO does not work on channel 0: data always goes through the
 *     IDMAC (chained descriptors over a bounce buffer), polled.
 *   - eMMCP security unit in front of the FIFO: bypass.
 *   - CLKSEL holds the CIU divider / phases; UHS_REG DDR bit left by sboot.
 *   - commands set USE_HOLD_REG.
 * Card layer (CMD0/1/2/3/9/7, EXT_CSD, 8-bit + HS52) as for the N7000.
 */
#include <debug.h>
#include <reg.h>
#include <string.h>
#include <stdint.h>
#include <malloc.h>
#include <platform.h>
#include <platform/timer.h>
#include <platform/iomap.h>
#include <arch/ops.h>
#include <arch/defines.h>
#include <dt-bindings/lk2nd/gpio-exynos.h>
#include <fastboot.h>
#include <stdlib.h>
#include <stdarg.h>
#include <printf.h>
#include "exynos5420.h"

void exynos_gpio_cfg(uint32_t num, unsigned func, unsigned pud);

#define MSHC_BASE		EXYNOS_MMC0_BASE
#define R(x)			(MSHC_BASE + (x))

#define MSHCI_CTRL		0x00
#define MSHCI_PWREN		0x04
#define MSHCI_CLKDIV		0x08
#define MSHCI_CLKSRC		0x0C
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
#define MSHCI_TCBCNT		0x5C
#define MSHCI_TBBCNT		0x60
#define MSHCI_VERID		0x6C
#define MSHCI_HCON		0x70
#define MSHCI_UHS_REG		0x74
#define MSHCI_BMOD		0x80
#define MSHCI_PLDMND		0x84
#define MSHCI_DBADDR		0x88
#define MSHCI_IDSTS		0x8C
#define MSHCI_IDINTEN		0x90
#define MSHCI_CLKSEL		0x9C
/* eMMCP security unit in front of channel 0/1 */
#define MSHCI_MPSBEGIN0		0x1200
#define MSHCI_MPSEND0		0x1204
#define MSHCI_MPSCTRL0		0x120C
#define MPSCTRL_BYPASS		((1u << 7) | (1u << 6) | (1u << 5) | (1u << 4) | (1u << 0))

#define CTRL_RESET		(1u << 0)
#define CTRL_FIFO_RESET		(1u << 1)
#define CTRL_DMA_RESET		(1u << 2)
#define CTRL_ALL_RESET		(CTRL_RESET | CTRL_FIFO_RESET | CTRL_DMA_RESET)
#define CTRL_INT_ENABLE		(1u << 4)
#define CTRL_USE_IDMAC		(1u << 25)

#define BMOD_SWRESET		(1u << 0)
#define BMOD_FB			(1u << 1)
#define BMOD_ENABLE		(1u << 7)
#define IDSTS_TI		(1u << 0)
#define IDSTS_RI		(1u << 1)
#define IDSTS_FBE		(1u << 2)
#define IDSTS_DU		(1u << 4)
#define IDSTS_CES		(1u << 5)
#define IDSTS_ERR		(IDSTS_FBE | IDSTS_DU | IDSTS_CES)
#define IDSTS_ALL		0x3FF
#define DES0_DIC		(1u << 1)
#define DES0_LD			(1u << 2)
#define DES0_FD			(1u << 3)
#define DES0_CH			(1u << 4)
#define DES0_OWN		(1u << 31)
#define DESC_BUF_BYTES		4096

#define CMD_RESP_EXP		(1u << 6)
#define CMD_RESP_LEN		(1u << 7)
#define CMD_CHECK_CRC		(1u << 8)
#define CMD_DATA_EXP		(1u << 9)
#define CMD_RW			(1u << 10)
#define CMD_WAIT_PRV_DAT	(1u << 13)
#define CMD_STOP_ABORT		(1u << 14)
#define CMD_SEND_INIT		(1u << 15)
#define CMD_SEND_CLK_ONLY	(1u << 21)
#define CMD_USE_HOLD_REG	(1u << 29)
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

#define STATUS_DATA_BUSY	(1u << 9)
#define FIFO_DEPTH		0x40

/* host flags */
#define F_RESP_NONE		0x00
#define F_RESP_SHORT		0x01
#define F_RESP_LONG		0x02
#define F_RESP_BUSY		0x04
#define F_DATA			0x10
#define F_WRITE			0x20
#define F_NO_CRC		0x40

/* clocks: sclk_dwmci0 = CPLL / 1, CIU = sclk / 4 (CLKSEL, pdata sdr_timing) */
#define CLK_CPLL_CON0		(EXYNOS_CMU_BASE + 0x10120)
#define CLK_SRC_FSYS		(EXYNOS_CMU_BASE + 0x10244)
#define CLK_SRC_MASK_FSYS	(EXYNOS_CMU_BASE + 0x10340)
#define CLK_DIV_FSYS1		(EXYNOS_CMU_BASE + 0x1054C)
#define CLK_GATE_IP_FSYS	(EXYNOS_CMU_BASE + 0x10944)
#define CLK0_MUX_SHIFT		8
#define CLK0_DIV_SHIFT		0
#define CLK0_GATE_BIT		12
#define MUX_SRC_CPLL		1
#define CLKSEL_SDR		0x03040000u
#define CLKSEL_CIU_DIV(x)	((((x) >> 24) & 0x7) + 1)
#define XTAL_HZ			24000000u

/* board (exynos_dwmci0_cfg_gpio(8)): CLK/CMD/DAT0-3 = GPC0[0,1,3-6] f2,
 * DAT4-7 = GPC3[0-3] f2, RCLK = GPC0(7) f2 pull-down, GPC0(2) out high;
 * drive LV3.  GPIO block 2 = pinctrl_1 (0x13410000). */
#define GPC0(n)			EXYNOS_GPIO(2, 0x000, n)
#define GPC3(n)			EXYNOS_GPIO(2, 0x060, n)
#define GPC0_DAT		(EXYNOS_GPIO_PART2_BASE + 0x000 + 0x04)
#define GPC0_DRV		(EXYNOS_GPIO_PART2_BASE + 0x000 + 0x0C)
#define GPC3_DRV		(EXYNOS_GPIO_PART2_BASE + 0x060 + 0x0C)
#define DRV_LV3			1

#define BLOCK_SIZE		512
#define TRANSFER_HZ		20000000u
#define MAX_CHUNK		1024		/* blocks per command (512 KiB) */
#define DMA_BYTES		(MAX_CHUNK * BLOCK_SIZE)
#define DESC_COUNT		(DMA_BYTES / DESC_BUF_BYTES)

#define OCR_BUSY		0x80000000u
#define OCR_HCS			0x40000000u
#define OCR_VDD_MMC		0x00FF8080u
#define R1_STATE(r)		(((r) >> 9) & 0xF)

static struct {
	uint32_t sclk;		/* CIU clock after CLKSEL */
	uint16_t rca;
	bool high_capacity;
	uint64_t blocks;
	uint8_t card_type;	/* EXT_CSD[196] */
	unsigned width;
} card;

static uint32_t *dma_desc;	/* DESC_COUNT x 4 words */
static uint8_t *dma_bounce;	/* DMA_BYTES */

/* ---- clocks / board --------------------------------------------------- */

static uint32_t pll_rate(uint32_t con0)
{
	uint32_t v = readl(con0);
	uint32_t m = (v >> 16) & 0x3FF, p = (v >> 8) & 0x3F, s = v & 7;

	if (!(v & (1u << 31)) || !p)
		return 0;
	return (uint32_t)(((uint64_t)XTAL_HZ * m) / (p << s));
}

static uint32_t emmc_clock_init(void)
{
	uint32_t src, div, rate;

	writel(readl(CLK_GATE_IP_FSYS) | (1u << CLK0_GATE_BIT), CLK_GATE_IP_FSYS);
	writel(readl(CLK_SRC_MASK_FSYS) | (1u << CLK0_MUX_SHIFT), CLK_SRC_MASK_FSYS);
	if (pll_rate(CLK_CPLL_CON0)) {
		writel((readl(CLK_SRC_FSYS) & ~(0x7u << CLK0_MUX_SHIFT)) |
		       (MUX_SRC_CPLL << CLK0_MUX_SHIFT), CLK_SRC_FSYS);
		writel(readl(CLK_DIV_FSYS1) & ~(0x3FFu << CLK0_DIV_SHIFT), CLK_DIV_FSYS1);
	}
	src = (readl(CLK_SRC_FSYS) >> CLK0_MUX_SHIFT) & 0x7;
	div = ((readl(CLK_DIV_FSYS1) >> CLK0_DIV_SHIFT) & 0x3FF) + 1;
	rate = src == 0 ? XTAL_HZ : src == MUX_SRC_CPLL ? pll_rate(CLK_CPLL_CON0) : 0;
	if (!rate)
		rate = 666000000;	/* what sboot normally leaves */
	return rate / div / CLKSEL_CIU_DIV(CLKSEL_SDR);
}

static void set_drive(uint32_t reg, unsigned pin, unsigned lv)
{
	writel((readl(reg) & ~(3u << (pin * 2))) | (lv << (pin * 2)), reg);
}

static void emmc_board_init(void)
{
	unsigned pin;

	for (pin = 0; pin <= 6; pin++) {
		if (pin == 2)
			continue;
		exynos_gpio_cfg(GPC0(pin), 2, 0);
		set_drive(GPC0_DRV, pin, DRV_LV3);
	}
	for (pin = 0; pin <= 3; pin++) {
		exynos_gpio_cfg(GPC3(pin), 2, 0);
		set_drive(GPC3_DRV, pin, DRV_LV3);
	}
	exynos_gpio_cfg(GPC0(7), 2, 1);		/* RCLK, pull-down */
	writel(readl(GPC0_DAT) | (1u << 2), GPC0_DAT);
	exynos_gpio_cfg(GPC0(2), 1, 0);		/* output high */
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
	uint32_t reg = cmd | CMD_START | CMD_USE_HOLD_REG, st;
	unsigned i;

	if (wait_cmd_free(1000)) {
		dprintf(CRITICAL, "mshc: CMD_START stuck\n");
		return -1;
	}
	/* after a write / R1b the card holds DAT0 low while it programs and
	 * ignores everything but CMD12/CMD13 */
	/* eMMC internal garbage collection can hold busy for seconds during long
	 * sequential writes (big fastboot images): allow 10 s, not 1 s */
	if (cmd != 0 && cmd != 12 && cmd != 13) {
		for (i = 0; i < 100000 && (readl(R(MSHCI_STATUS)) & STATUS_DATA_BUSY); i++)
			udelay(100);
		if (i == 100000)
			dprintf(CRITICAL, "mshc: cmd%u: DAT0 still busy after 10 s\n", cmd);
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

	for (i = 0; i < 100000; i++) {
		st = readl(R(MSHCI_RINTSTS));
		if (st & INT_ERR) {
			writel(st & (INT_ERR | INT_CDONE), R(MSHCI_RINTSTS));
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
		udelay(10);
	}
	dprintf(CRITICAL, "mshc: cmd%u no CDONE (RINTSTS 0x%x)\n", cmd,
		readl(R(MSHCI_RINTSTS)));
	return -1;
}

/* push the clock registers into the CIU (update-clock pseudo command); a
 * card wedged busy blocks the normal form: reset and push without wait */
static int clock_update(void)
{
	unsigned i;

	writel(CMD_ONLY_CLK, R(MSHCI_CMD));
	if (!wait_cmd_free(500))
		return 0;
	writel(readl(R(MSHCI_CTRL)) | CTRL_ALL_RESET, R(MSHCI_CTRL));
	for (i = 0; i < 1000 && (readl(R(MSHCI_CTRL)) & CTRL_ALL_RESET); i++)
		udelay(10);
	writel(readl(R(MSHCI_CTRL)) | CTRL_INT_ENABLE, R(MSHCI_CTRL));
	writel(CMD_START | CMD_SEND_CLK_ONLY, R(MSHCI_CMD));
	return wait_cmd_free(500);
}

static int set_clock(uint32_t hz)
{
	uint32_t div;

	wait_cmd_free(500);
	writel(0, R(MSHCI_CLKENA));
	if (clock_update())
		return -1;

	div = hz >= card.sclk ? 0 : (card.sclk + 2 * hz - 1) / (2 * hz);
	if (div > 0xFF)
		div = 0xFF;
	writel(0, R(MSHCI_CLKSRC));
	writel(div, R(MSHCI_CLKDIV));
	if (clock_update())
		return -1;
	writel(1, R(MSHCI_CLKENA));
	return clock_update();
}

/* Reset FIFO + IDMAC, build the descriptor chain over the bounce buffer and
 * arm it; the data command that follows starts the transfer. */
static void prepare_data(bool rd, unsigned blocks, const void *buf)
{
	unsigned bytes = blocks * BLOCK_SIZE, n, i, left = bytes;
	uint32_t *d;

	writel(readl(R(MSHCI_CTRL)) | CTRL_FIFO_RESET | CTRL_DMA_RESET, R(MSHCI_CTRL));
	for (i = 0; i < 1000 && (readl(R(MSHCI_CTRL)) & (CTRL_FIFO_RESET | CTRL_DMA_RESET)); i++)
		udelay(10);
	writel(BMOD_SWRESET, R(MSHCI_BMOD));

	if (rd) {
		arch_invalidate_cache_range((addr_t)dma_bounce, ROUNDUP(bytes, CACHE_LINE));
	} else {
		memcpy(dma_bounce, buf, bytes);
		arch_clean_cache_range((addr_t)dma_bounce, ROUNDUP(bytes, CACHE_LINE));
	}

	n = (bytes + DESC_BUF_BYTES - 1) / DESC_BUF_BYTES;
	for (i = 0; i < n; i++) {
		d = dma_desc + i * 4;
		d[0] = DES0_OWN | DES0_DIC | DES0_CH | (i == 0 ? DES0_FD : 0);
		d[1] = left < DESC_BUF_BYTES ? left : DESC_BUF_BYTES;
		d[2] = (uint32_t)dma_bounce + i * DESC_BUF_BYTES;
		d[3] = (uint32_t)(dma_desc + (i + 1) * 4);
		left -= d[1];
	}
	d = dma_desc + (n - 1) * 4;
	d[0] = (d[0] & ~(DES0_CH | DES0_DIC)) | DES0_LD;
	d[3] = 0;
	arch_clean_cache_range((addr_t)dma_desc, ROUNDUP(n * 16, CACHE_LINE));

	writel(IDSTS_ALL, R(MSHCI_IDSTS));
	writel(0, R(MSHCI_IDINTEN));
	writel((uint32_t)dma_desc, R(MSHCI_DBADDR));
	writel(0xFFFFFFFF, R(MSHCI_TMOUT));
	writel(BLOCK_SIZE, R(MSHCI_BLKSIZ));
	writel((2u << 28) | ((FIFO_DEPTH / 2 - 1) << 16) | (FIFO_DEPTH / 2), R(MSHCI_FIFOTH));
	writel(bytes, R(MSHCI_BYTCNT));
	writel(readl(R(MSHCI_CTRL)) | CTRL_USE_IDMAC, R(MSHCI_CTRL));
	writel(BMOD_ENABLE | BMOD_FB, R(MSHCI_BMOD));
	writel(1, R(MSHCI_PLDMND));
}

static void stop_dma(void)
{
	writel(readl(R(MSHCI_CTRL)) & ~CTRL_USE_IDMAC, R(MSHCI_CTRL));
	writel(0, R(MSHCI_BMOD));
	writel(IDSTS_ALL, R(MSHCI_IDSTS));
}

/* wait for DTO + the IDMAC handing the last descriptor back */
static int xfer_data(bool rd, unsigned blocks, void *buf)
{
	unsigned bytes = blocks * BLOCK_SIZE, i;
	volatile uint32_t *last = dma_desc + ((bytes + DESC_BUF_BYTES - 1) / DESC_BUF_BYTES - 1) * 4;
	uint32_t st = 0, ids = 0;
	bool dma_done = false;

	for (i = 0; i < 500000; i++) {
		st = readl(R(MSHCI_RINTSTS));
		ids = readl(R(MSHCI_IDSTS));
		if ((st & INT_ERR) || (ids & IDSTS_ERR))
			break;
		if (st & INT_DTO) {
			arch_invalidate_cache_range((addr_t)last & ~(CACHE_LINE - 1), CACHE_LINE);
			dma_done = (ids & (rd ? IDSTS_RI : IDSTS_TI)) || !(last[0] & DES0_OWN);
			if (dma_done)
				break;
		}
		udelay(10);
	}
	writel(st, R(MSHCI_RINTSTS));
	stop_dma();

	if ((st & INT_ERR) || (ids & IDSTS_ERR) || !(st & INT_DTO) || !dma_done) {
		dprintf(CRITICAL, "mshc: %s x%u failed RINT %x IDSTS %x TCB %u TBB %u\n",
			rd ? "read" : "write", blocks, st, ids,
			readl(R(MSHCI_TCBCNT)), readl(R(MSHCI_TBBCNT)));
		return -1;
	}
	if (rd) {
		arch_invalidate_cache_range((addr_t)dma_bounce, ROUNDUP(bytes, CACHE_LINE));
		memcpy(buf, dma_bounce, bytes);
	}
	return 0;
}

/* ---- card ------------------------------------------------------------- */

static int wait_tran(void)
{
	uint32_t r[4] = { 0 };
	unsigned i;

	/* programming after a write: normally < 100 ms, but GC on long sequential
	 * writes can take several seconds (1 s here used to fail big flashes) */
	for (i = 0; i < 15000; i++) {
		if (!send_cmd(13, (uint32_t)card.rca << 16, F_RESP_SHORT, r) &&
		    R1_STATE(r[0]) == 4) {
			if (i >= 1000)
				dprintf(INFO, "mshc: card busy %u ms\n", i);
			return 0;
		}
		mdelay(1);
	}
	dprintf(CRITICAL, "mshc: card not in tran after 15 s (0x%x)\n", r[0]);
	return -1;
}

static int read_ext_csd(void)
{
	static uint32_t ext[BLOCK_SIZE / 4];
	uint32_t r[4];
	uint8_t *b = (uint8_t *)ext;

	prepare_data(true, 1, NULL);
	if (send_cmd(8, 0, F_RESP_SHORT | F_DATA, r) || xfer_data(true, 1, ext))
		return -1;

	card.blocks = b[212] | (b[213] << 8) | (b[214] << 16) | ((uint32_t)b[215] << 24);
	card.card_type = b[196];
	dprintf(INFO, "mshc: EXT_CSD rev %u, %llu sectors\n", b[192], card.blocks);
	return card.blocks ? 0 : -1;
}

/*
 * 8-bit bus + high-speed timing.  CMD6 SWITCH only writes EXT_CSD mode
 * bytes (no erase).  Verified by re-reading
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
		/* not expected on a 32 GB eMMC */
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

	if (!dma_desc) {
		dma_desc = memalign(4096, 4096);
		dma_bounce = memalign(4096, DMA_BYTES);
		if (!dma_desc || !dma_bounce)
			return -1;
	}

	card.sclk = emmc_clock_init();

	writel(CTRL_ALL_RESET, R(MSHCI_CTRL));
	for (i = 0; i < 1000 && (readl(R(MSHCI_CTRL)) & CTRL_ALL_RESET); i++)
		udelay(100);
	if (readl(R(MSHCI_CTRL)) & CTRL_ALL_RESET)
		return -1;

	writel(BMOD_SWRESET, R(MSHCI_BMOD));	/* IDMAC off until a data cmd */
	writel(0, R(MSHCI_BMOD));

	writel(0, R(MSHCI_MPSBEGIN0));		/* eMMCP SMU: bypass */
	writel(0xFFFFFFFF, R(MSHCI_MPSEND0));
	writel(MPSCTRL_BYPASS, R(MSHCI_MPSCTRL0));

	/* sboot leaves the DDR bit set; it survives the reset and halves
	 * every 4/8-bit read */
	writel(0, R(MSHCI_UHS_REG));
	writel(CLKSEL_SDR, R(MSHCI_CLKSEL));
	writel((2u << 28) | ((FIFO_DEPTH / 2 - 1) << 16) | (FIFO_DEPTH / 2), R(MSHCI_FIFOTH));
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

		prepare_data(rd, chunk, buf);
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

/*
 * fastboot erase: CMD35/36/38 with TRIM (arg 1), which works on single
 * write blocks.  A plain ERASE (arg 0) rounds to whole erase groups and
 * would hit neighbouring partitions (lk2nd/boot split inside BOOT).
 * The SM-P900 eMMC (BWBC3R) is not a brick-bug part; never enable this
 * on the N7000 moviNAND.
 */
static int mshc_erase(uint64_t addr, uint64_t len)
{
	uint32_t r[4] = { 0 };
	uint32_t start, end;
	unsigned i;

	if (!len || (addr | len) % BLOCK_SIZE)
		return -1;
	start = addr / BLOCK_SIZE;
	end = start + len / BLOCK_SIZE - 1;
	if (!card.high_capacity) {
		start *= BLOCK_SIZE;
		end *= BLOCK_SIZE;
	}

	if (wait_tran() ||
	    send_cmd(35, start, F_RESP_SHORT, r) ||
	    send_cmd(36, end, F_RESP_SHORT, r) ||
	    send_cmd(38, 1, F_RESP_BUSY, r)) {
		dprintf(CRITICAL, "mshc: trim %u-%u failed\n", start, end);
		return -1;
	}

	/* up to 60 s for big partitions */
	for (i = 0; i < 60000; i++) {
		if (!(readl(R(MSHCI_STATUS)) & STATUS_DATA_BUSY) &&
		    !send_cmd(13, (uint32_t)card.rca << 16, F_RESP_SHORT, r) &&
		    R1_STATE(r[0]) == 4)
			return 0;
		mdelay(1);
	}
	dprintf(CRITICAL, "mshc: trim timeout (0x%x)\n", r[0]);
	return -1;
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
	.name = "eMMC (dw_mmc0)",
	.block_size = mshc_block_size,
	.capacity = mshc_capacity,
	.read = mshc_read,
	.write = mshc_write,
	.erase = mshc_erase,
};

void exynos_mshc_init(void)
{
	unsigned attempt;
	time_t t0 = current_time();

	for (attempt = 0; attempt < 2; attempt++) {
		emmc_board_init();
		if (host_init()) {
			dprintf(CRITICAL, "mshc: host init failed\n");
			continue;
		}
		if (card_init()) {
			dprintf(CRITICAL, "mshc: card init attempt %u failed\n", attempt);
			continue;
		}
		dprintf(INFO, "mshc: eMMC ready in %u ms (ciu %u Hz, %u-bit, CLKDIV %u)\n",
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
