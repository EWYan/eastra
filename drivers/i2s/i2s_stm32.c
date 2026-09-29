/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief STM32 I2S controller driver (master TX, DMA double-buffered)
 *
 * Master-mode playback driver for the SPI-in-I2S-mode block
 * (RM0090 chapter 28) feeding an external codec, plugged into the
 * generic @ref i2s_driver_ops abstraction.  Philips standard,
 * 16-bit stereo, DMA double-buffered circular transfers with a
 * completion callback in interrupt context.
 *
 * Register walkthrough (byte offsets from the SPI/I2S base -- I2S2
 * lives in SPI2 at 0x40003800, on APB1):
 *
 *   CR1      0x00  SPE(6) peripheral enable.
 *   CR2      0x04  TXDMAEN(1) transmit DMA request enable.
 *   SR       0x08  status.
 *   DR       0x0C  data port (DMA target).
 *   I2SCFGR  0x1C  I2SMOD(11) I2S mode, I2SE(10) I2S enable,
 *                  I2SCFG[9:8] direction/role (10 = master TX),
 *                  PCMSYNC(7), I2SSTD[4:3] 00 = Philips,
 *                  DATLEN[2:1] 00 = 16 bit, CHLEN(0).
 *   I2SPR    0x20  MCKOE(9) MCLK output enable, ODD(8),
 *                  I2SDIV[7:0] SCL divider.
 *
 * Clocking: I2SxCLK comes from the dedicated PLLI2S
 * (Fs = I2SxCLK / [256 * (2*I2SDIV + ODD)] in 16-bit stereo, with
 * I2SxCLK = (HSE/pllm) * PLLI2SN / PLLI2SR).  sample_rate_set()
 * picks PLLI2SN/R from a table of standard rates and programs
 * I2SDIV/ODD accordingly; MCLK = 256 * Fs.
 *
 * Board bring-up contract: RCC gates (SPI2, DMA1) and pin muxing
 * belong to the board; the DMA stream/channel are DT properties.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/dma.h>
#include <eas/drivers/gpio.h>
#include <eas/drivers/i2s.h>
#include <eas/drivers/stm32f4_rcc.h>
#include <eas/irq.h>
#include <sys_io.h>

#include "i2s_stm32_prv.h"

/* ---------------- register map (byte offsets) ---------------- */

#define REG_CR1     0x00
#define REG_CR2     0x04
#define REG_DR      0x0C
#define REG_I2SCFGR 0x1C
#define REG_I2SPR   0x20

/* CR1 */
#define CR1_SPE (1u << 6) /* peripheral enable */

/* CR2 */
#define CR2_TXDMAEN (1u << 1) /* transmit DMA request enable */

/* I2SCFGR */
#define I2SCFGR_I2SE       (1u << 10) /* I2S enable          */
#define I2SCFGR_I2SMOD     (1u << 11) /* I2S mode (vs SPI)   */
#define I2SCFGR_I2SCFG_MTX (2u << 8)  /* master transmit     */
#define I2SCFGR_I2SCFG_SRX (1u << 8)  /* slave receive       */

/* CR2 */
#define CR2_RXDMAEN (1u << 0) /* receive DMA request enable */

/* I2SPR */
#define I2SPR_MCKOE (1u << 9) /* MCLK output enable         */
#define I2SPR_ODD   (1u << 8) /* prescaler odd factor       */

/* ---------------- clocking (PLLI2S) ------------------------------ */

#define RCC_CR           0x40023800u
#define RCC_CR_PLLI2SON  (1u << 26)
#define RCC_CR_PLLI2SRDY (1u << 27)
#define RCC_PLLI2SCFGR   0x40023884u /* RM0090: RCC offset 0x84 */

/* Standard-rate table: {rate/10, PLLI2SN, PLLI2SR, I2SDIV, ODD} for
 * pllm = 8, HSE = 8 MHz (VCO input 1 MHz).  From the ALIENTEK
 * Explorer reference audio driver. */
static const uint16_t i2s_psc_tbl[][5] = {
	{800, 256, 5, 12, 1},  /* 8 kHz    */
	{1102, 429, 4, 19, 0}, /* 11.025 kHz */
	{1600, 213, 2, 13, 0}, /* 16 kHz   */
	{2205, 429, 4, 9, 1},  /* 22.05 kHz */
	{3200, 213, 2, 6, 1},  /* 32 kHz   */
	{4410, 271, 2, 6, 0},  /* 44.1 kHz */
	{4800, 258, 3, 3, 1},  /* 48 kHz   */
	{8820, 316, 2, 3, 1},  /* 88.2 kHz */
	{9600, 344, 2, 3, 1},  /* 96 kHz   */
};

/* ---------------- DMA (via the generic dma driver) ----------------- */

/* ---------------- accessors --------------------------------------- */

static inline const struct i2s_stm32_config *cfg_of(const struct device *dev)
{
	return (const struct i2s_stm32_config *)dev->config;
}

static inline uint32_t rd(const struct device *dev, unsigned reg)
{
	return sys_read32(cfg_of(dev)->base + reg);
}

static inline void wr(const struct device *dev, unsigned reg, uint32_t v)
{
	sys_write32(cfg_of(dev)->base + reg, v);
}

/* ---------------- runtime state ----------------------------------- */

static i2s_refill_fn g_refill;
static i2s_drain_fn g_drain;
static bool g_playing;
static bool g_capturing;
static bool g_master_clock; /* master TX up as a clock feed for capture */

/* Capture without playback: the master TX must keep its DR fed or
 * the I2S halts the bus clocks (underrun), so a tiny static
 * silence ring runs through the TX DMA -- the companion block
 * only needs MCLK/BCLK/LRCK to keep shifting mic data in. */
static int16_t g_silence[2][4];

/** TX ring callback (dma driver IRQ context): one of the two
 *  buffers completed -- refill the one that just finished.  Which
 *  one it is stays the caller's toggle (the tone_refill pattern).
 */
static void i2s_tx_dma_cb(const struct device *dma, uint8_t stream, int status, void *user)
{
	(void)dma;
	(void)stream;
	(void)user;

	if (status == 0 && g_refill != NULL)
		g_refill(NULL);
}

/** RX ring callback (dma driver IRQ context): one of the two
 *  capture buffers filled -- hand it to the drain hook. */
static void i2s_rx_dma_cb(const struct device *dma, uint8_t stream, int status, void *user)
{
	(void)dma;
	(void)stream;
	(void)user;

	if (status == 0 && g_drain != NULL)
		g_drain(NULL);
}

/* ---------------- init -------------------------------------------- */

int i2s_stm32_device_init(struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL || cfg_of(dev)->base == 0)
		return -1;
	/* Own RCC gate for the hosting SPI block (the I2S2 gate is the
	 * SPI2 one), straight from the DT reg base.  The DMA side is
	 * the DMA driver's own gate. */
	{
		int rc = stm32f4_rcc_enable((uint32_t)cfg_of(dev)->base);

		if (rc != 0)
			return rc;
	}

	/* Mux the DT pin children (LRCK/SCLK/SD/MCLK, capture SD). */
	for (unsigned int i = 0; i < cfg_of(dev)->num_pins; i++) {
		const struct i2s_stm32_pin *p = &cfg_of(dev)->pins[i];

		gpio_config(p->bank, p->pin, GPIO_ALT(p->af), GPIO_PULL_NONE);
	}
	/* DMA stream numbers are the DT values as-is (DMA1_StreamN):
	 * 1..7 for TX (0 is rejected), 1..7 for RX (0 = no capture).
	 * Stream 8 does not exist -- dma_base() would compute garbage. */
	if (cfg_of(dev)->tx_stream == 0 || cfg_of(dev)->tx_stream > 7u ||
	    cfg_of(dev)->tx_channel > 7u)
		return -1;
	/* Capture is optional: either all RX properties or none. */
	if ((cfg_of(dev)->ext_base == 0) != (cfg_of(dev)->rx_stream == 0))
		return -1;
	if (cfg_of(dev)->rx_stream > 7u || cfg_of(dev)->rx_channel > 7u)
		return -1;

	dev->state = EAS_DEVICE_STATE_READY;
	return 0;
}

/* ---------------- ops --------------------------------------------- */

static int i2s_stm32_sample_rate_set(const struct device *dev, uint32_t hz)
{
	unsigned int n = sizeof(i2s_psc_tbl) / sizeof(i2s_psc_tbl[0]);
	unsigned int i;

	for (i = 0; i < n; i++) {
		if (hz / 10u == i2s_psc_tbl[i][0])
			break;
	}
	if (i == n)
		return -EINVAL;

	/* PLLI2SN[14:6], PLLI2SR[30:28]; then enable and wait ready. */
	uint32_t plli2scfg =
		((uint32_t)i2s_psc_tbl[i][1] << 6) | ((uint32_t)i2s_psc_tbl[i][2] << 28);

	sys_write32(RCC_PLLI2SCFGR, plli2scfg);
	sys_set_bits(RCC_CR, RCC_CR_PLLI2SON);
	while ((sys_read32(RCC_CR) & RCC_CR_PLLI2SRDY) == 0)
		;

	/* I2SPR: SCL divider + odd factor + MCLK output enable. */
	uint32_t spr =
		(uint32_t)i2s_psc_tbl[i][3] | ((uint32_t)i2s_psc_tbl[i][4] << 8) | I2SPR_MCKOE;

	wr(dev, REG_I2SPR, spr);
	return 0;
}

static int i2s_stm32_play_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				i2s_refill_fn refill)
{
	const struct i2s_stm32_config *cfg = cfg_of(dev);
	const struct device *dma = cfg_of(dev)->dma;

	if (buf0 == NULL || buf1 == NULL || frames == 0)
		return -EINVAL;
	if (g_playing)
		return -EBUSY;
	if (dma == NULL)
		return -ENODEV;

	g_refill = refill;

	/* I2S block: master TX, Philips, 16-bit; keep I2SE off while
	 * configuring (RM0090: registers are programmed with the
	 * peripheral disabled), then enable. */
	wr(dev, REG_CR1, 0);
	wr(dev, REG_I2SPR, rd(dev, REG_I2SPR) | I2SPR_MCKOE);
	wr(dev, REG_I2SCFGR, I2SCFGR_I2SMOD | I2SCFGR_I2SCFG_MTX);
	wr(dev, REG_I2SCFGR, rd(dev, REG_I2SCFGR) | I2SCFGR_I2SE);
	wr(dev, REG_CR2, CR2_TXDMAEN);

	/* DMA stream: circular double-buffer ring, 16-bit both sides,
	 * memory increment; the completion callback (refill hook) is
	 * registered only when the caller wants refills -- without
	 * one the dma driver keeps the interrupt sources masked. */
	struct dma_config dma_cfg = {
		.callback = refill != NULL ? i2s_tx_dma_cb : NULL,
		.direction = DMA_MEM_TO_DEV,
		.channel = (uint8_t)cfg->tx_channel,
		.priority = 1,
		.mem_inc = true,
		.dev_inc = false,
		.mem_width = DMA_WIDTH_HALF_WORD,
		.dev_width = DMA_WIDTH_HALF_WORD,
		.circular = true,
	};

	int rc = dma_config(dma, (uint8_t)cfg->tx_stream, &dma_cfg);

	if (rc != 0) {
		g_refill = NULL;
		return rc;
	}

	rc = dma_start_cyclic(dma, (uint8_t)cfg->tx_stream, cfg->base + REG_DR, (uintptr_t)buf0,
			      (uintptr_t)buf1, (uint32_t)(frames * 2u)); /* 16-bit units */
	if (rc != 0) {
		g_refill = NULL;
		return rc;
	}

	g_playing = true;
	return 0;
}

static int i2s_stm32_play_stop(const struct device *dev)
{
	/* dma_stop() masks nothing but clears EN and waits for the
	 * stream to finish the in-flight item, then sweeps every
	 * stream flag; with the callback registered the TC source
	 * fires harmlessly into i2s_tx_dma_cb until the flags are
	 * swept. */
	dma_stop(cfg_of(dev)->dma, (uint8_t)cfg_of(dev)->tx_stream);

	wr(dev, REG_CR2, rd(dev, REG_CR2) & ~CR2_TXDMAEN);
	wr(dev, REG_I2SCFGR, rd(dev, REG_I2SCFGR) & ~I2SCFGR_I2SE);
	g_playing = false;
	/* A playback stream that ran alongside capture owned the
	 * clocks itself; the clock-only role is retired either way. */
	g_master_clock = false;
	g_refill = NULL;
	return 0;
}

/* ---------------- capture (I2Sxext slave RX) ----------------------- */

static int i2s_stm32_capture_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				   i2s_drain_fn drain)
{
	const struct i2s_stm32_config *cfg = cfg_of(dev);
	const struct device *dma = cfg_of(dev)->dma;
	uintptr_t ext = cfg->ext_base;
	int rc = 0;

	if (cfg->rx_stream == 0)
		return -ENOSYS;
	if (buf0 == NULL || buf1 == NULL || frames == 0)
		return -EINVAL;
	if (g_capturing)
		return -EBUSY;
	if (drain == NULL)
		return -EINVAL;
	if (dma == NULL)
		return -ENODEV;

	g_drain = drain;

	/* The companion block rides the master block's BCLK/LRCK, so
	 * something must keep the bus clocked.  With playback not
	 * running, bring the master up as a silence feed: master TX,
	 * TX DMA on a tiny static ring (no callback -- the dma
	 * driver keeps the TC interrupt masked), just so the clocks
	 * never stop. */
	if (!g_playing) {
		wr(dev, REG_CR1, 0);
		wr(dev, REG_I2SPR, rd(dev, REG_I2SPR) | I2SPR_MCKOE);
		wr(dev, REG_I2SCFGR, I2SCFGR_I2SMOD | I2SCFGR_I2SCFG_MTX);
		wr(dev, REG_I2SCFGR, rd(dev, REG_I2SCFGR) | I2SCFGR_I2SE);
		wr(dev, REG_CR2, CR2_TXDMAEN);

		struct dma_config clk_cfg = {
			.direction = DMA_MEM_TO_DEV,
			.channel = (uint8_t)cfg->tx_channel,
			.priority = 1,
			.mem_inc = true,
			.dev_inc = false,
			.mem_width = DMA_WIDTH_HALF_WORD,
			.dev_width = DMA_WIDTH_HALF_WORD,
			.circular = true,
		};

		rc = dma_config(dma, (uint8_t)cfg->tx_stream, &clk_cfg);
		if (rc != 0) {
			g_drain = NULL;
			return rc;
		}

		rc = dma_start_cyclic(dma, (uint8_t)cfg->tx_stream, cfg->base + REG_DR,
				      (uintptr_t)g_silence[0], (uintptr_t)g_silence[1],
				      4u); /* 4 half-words per ring buffer */
		if (rc != 0) {
			g_drain = NULL;
			return rc;
		}

		g_master_clock = true;
	}

	/* Companion I2Sxext block: slave RX, Philips, 16-bit. */
	sys_write32(ext + REG_I2SCFGR, I2SCFGR_I2SMOD | I2SCFGR_I2SCFG_SRX);
	sys_write32(ext + REG_I2SCFGR, sys_read32(ext + REG_I2SCFGR) | I2SCFGR_I2SE);
	sys_write32(ext + REG_CR2, CR2_RXDMAEN);

	/* RX DMA stream: circular double-buffer ring, 16-bit both
	 * sides, memory increment, completion callback = drain. */
	struct dma_config dma_cfg = {
		.callback = i2s_rx_dma_cb,
		.direction = DMA_DEV_TO_MEM,
		.channel = (uint8_t)cfg->rx_channel,
		.priority = 1,
		.mem_inc = true,
		.dev_inc = false,
		.mem_width = DMA_WIDTH_HALF_WORD,
		.dev_width = DMA_WIDTH_HALF_WORD,
		.circular = true,
	};

	rc = dma_config(dma, (uint8_t)cfg->rx_stream, &dma_cfg);

	if (rc != 0) {
		g_drain = NULL;
		return rc;
	}

	rc = dma_start_cyclic(dma, (uint8_t)cfg->rx_stream, ext + REG_DR, (uintptr_t)buf0,
			      (uintptr_t)buf1, (uint32_t)(frames * 2u)); /* 16-bit units */
	if (rc != 0) {
		g_drain = NULL;
		return rc;
	}

	g_capturing = true;
	return 0;
}

static int i2s_stm32_capture_stop(const struct device *dev)
{
	const struct i2s_stm32_config *cfg = cfg_of(dev);

	if (cfg->rx_stream == 0)
		return -ENOSYS;

	uintptr_t ext = cfg->ext_base;

	dma_stop(cfg_of(dev)->dma, (uint8_t)cfg->rx_stream);

	sys_write32(ext + REG_CR2, sys_read32(ext + REG_CR2) & ~CR2_RXDMAEN);
	sys_write32(ext + REG_I2SCFGR, sys_read32(ext + REG_I2SCFGR) & ~I2SCFGR_I2SE);
	/* Drop the silence feed we started for the companion block
	 * (a real playback stream owns the clocks itself). */
	if (g_master_clock && !g_playing) {
		dma_stop(cfg->dma, (uint8_t)cfg->tx_stream);
		wr(dev, REG_CR2, rd(dev, REG_CR2) & ~CR2_TXDMAEN);
		wr(dev, REG_I2SCFGR, rd(dev, REG_I2SCFGR) & ~I2SCFGR_I2SE);
		g_master_clock = false;
	}
	g_capturing = false;
	g_drain = NULL;
	return 0;
}

/* ---------------- ops table --------------------------------------- */

const struct i2s_driver_ops i2s_stm32_driver_ops = {
	.sample_rate_set = i2s_stm32_sample_rate_set,
	.play_start = i2s_stm32_play_start,
	.play_stop = i2s_stm32_play_stop,
	.capture_start = i2s_stm32_capture_start,
	.capture_stop = i2s_stm32_capture_stop,
};
