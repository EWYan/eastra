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
#include <eas/drivers/i2s.h>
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

/* ---------------- DMA (DMA1 Stream4 TX, Stream3 RX) ---------------- */

/* Stream register block base: 0x10 + 0x18 * (stream - 1). */
#define DMA1_BASE 0x40026000u

#define DMA_SxCR   0x00
#define DMA_SxNDTR 0x04
#define DMA_SxPAR  0x08
#define DMA_SxM0AR 0x0C
#define DMA_SxM1AR 0x10

/* CR fields. */
#define DMA_CR_EN       (1u << 0)
#define DMA_CR_TCIE     (1u << 4)
#define DMA_CR_DIR_M2P  (1u << 6) /* memory -> peripheral      */
#define DMA_CR_DIR_P2M  (0u << 6) /* peripheral -> memory      */
#define DMA_CR_CIRC     (1u << 8)
#define DMA_CR_MINC     (1u << 10)
#define DMA_CR_PSIZE_16 (1u << 11)
#define DMA_CR_MSIZE_16 (1u << 13)
#define DMA_CR_DBM      (1u << 18)
#define DMA_CR_CT       (1u << 19) /* current target (ro)       */

/* DMA1 interrupt status/clear registers (RM0090 10.3): streams 0..3
 * report through the low word (LISR/LIFCR), streams 4..7 through the
 * high word (HISR/HIFCR). */
#define DMA1_LISR  0x40026000u /* +0x00: low interrupt status   */
#define DMA1_HISR  0x40026004u /* +0x04: high interrupt status  */
#define DMA1_LIFCR 0x40026008u /* +0x08: low flag clear (W1C)    */
#define DMA1_HIFCR 0x4002600Cu /* +0x0C: high flag clear (W1C)   */
/* RM0090: stream4 clear bits in the high word (all W1C): CTCIF4=5,
 * CHTIF4=4, CTEIF4=3, CDMEIF4=2, CFEIF4=0.  Every interrupt-capable
 * stream4 flag is cleared together so no stale source can keep the
 * NVIC line re-pending. */
#define DMA_HIFCR_STREAM4_ALL ((1u << 5) | (1u << 4) | (1u << 3) | (1u << 2) | (1u << 0))
/* RM0090 10.3: stream3 flags live in the low word (all W1C clear bits
 * in LIFCR): CTCIF3=27, CHTIF3=26, CTEIF3=25, CDMEIF3=24, CFEIF3=22.
 * Every interrupt-capable stream3 flag is cleared together so no
 * stale source can keep the NVIC line re-pending. */
#define DMA_LIFCR_STREAM3_ALL ((1u << 27) | (1u << 26) | (1u << 25) | (1u << 24) | (1u << 22))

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

/** DMA stream register block base for this instance.
 *  RM0090: DMA1_StreamN registers start at 0x10 + 0x18*N
 *  (Stream3 = 0x58, Stream4 = 0x70). */
static inline uintptr_t dma_base(const struct device *dev)
{
	return DMA1_BASE + 0x10u + 0x18u * cfg_of(dev)->tx_stream;
}

/* ---------------- runtime state ----------------------------------- */

static i2s_refill_fn g_refill;
static i2s_drain_fn g_drain;
static bool g_playing;
static bool g_capturing;

static void i2s_dma_irq_entry(int irq, void *arg)
{
	(void)irq;
	(void)arg;

	/* Stream4 TCIF4 (HISR bit 5): one of the two buffers
	 * completed.  Refill the one that just finished (the NOT
	 * currently-targeted one) and sweep every stream4 flag so
	 * nothing stale re-pends the line. */
	if ((sys_read32(DMA1_HISR) & (1u << 5)) == 0)
		return;
	sys_write32(DMA1_HIFCR, DMA_HIFCR_STREAM4_ALL);

	if (g_refill != NULL)
		g_refill(arg);
}

static void i2s_dma_rx_irq_entry(int irq, void *arg)
{
	(void)irq;
	(void)arg;

	/* Stream3 TCIF3 (LISR bit 27): one of the two capture buffers
	 * filled.  Hand out the one that just completed and sweep
	 * every stream3 flag so nothing stale re-pends the line. */
	if ((sys_read32(DMA1_LISR) & (1u << 27)) == 0)
		return;
	sys_write32(DMA1_LIFCR, DMA_LIFCR_STREAM3_ALL);

	if (g_drain != NULL)
		g_drain(arg);
}

/* ---------------- init -------------------------------------------- */

int i2s_stm32_device_init(const struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL || cfg_of(dev)->base == 0)
		return -1;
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
	if (cfg_of(dev)->rx_stream != 0 && cfg_of(dev)->rx_irq == 0)
		return -1;

	((struct device *)dev)->state = EAS_DEVICE_STATE_READY;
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
	uintptr_t dma = dma_base(dev);
	int16_t *b0 = buf0;
	int16_t *b1 = buf1;

	if (buf0 == NULL || buf1 == NULL || frames == 0)
		return -EINVAL;
	if (g_playing)
		return -EBUSY;

	/* Register the DMA completion interrupt only when the caller
	 * actually wants refills: without a handler the TC interrupt
	 * would fire with nobody to clear it and starve the CPU. */
	if (refill != NULL) {
		g_refill = refill;
		eas_irq_connect(cfg->tx_irq, 2, i2s_dma_irq_entry, NULL);
	}

	/* I2S block: master TX, Philips, 16-bit; keep I2SE off while
	 * configuring (RM0090: registers are programmed with the
	 * peripheral disabled), then enable. */
	wr(dev, REG_CR1, 0);
	wr(dev, REG_I2SPR, rd(dev, REG_I2SPR) | I2SPR_MCKOE);
	wr(dev, REG_I2SCFGR, I2SCFGR_I2SMOD | I2SCFGR_I2SCFG_MTX);
	wr(dev, REG_I2SCFGR, rd(dev, REG_I2SCFGR) | I2SCFGR_I2SE);
	wr(dev, REG_CR2, CR2_TXDMAEN);

	/* DMA stream: circular double-buffer, 16-bit mem/periph,
	 * memory increment, memory->periph, completion IRQ. */
	uintptr_t cr = dma + DMA_SxCR;

	sys_write32(cr, 0); /* disable while configuring */
	sys_write32(dma + DMA_SxPAR, cfg_of(dev)->base + REG_DR);
	sys_write32(dma + DMA_SxM0AR, (uintptr_t)b0);
	sys_write32(dma + DMA_SxM1AR, (uintptr_t)b1);
	sys_write32(dma + DMA_SxNDTR, (uint32_t)(frames * 2u)); /* 16-bit units */

	/* TCIE gated on the refill handler: see play_start. */
	uint32_t dmacr = DMA_CR_DBM | DMA_CR_CIRC | DMA_CR_DIR_M2P | DMA_CR_MINC | DMA_CR_PSIZE_16 |
			 DMA_CR_MSIZE_16 | ((uint32_t)cfg->tx_channel << 25);

	if (refill != NULL)
		dmacr |= DMA_CR_TCIE;

	/* Channel selection first, then arm with double-buffering. */
	sys_write32(cr, dmacr);
	sys_write32(cr, dmacr | DMA_CR_EN);

	g_playing = true;
	return 0;
}

static int i2s_stm32_play_stop(const struct device *dev)
{
	const struct i2s_stm32_config *cfg = cfg_of(dev);
	uintptr_t dma = dma_base(dev);
	unsigned int t;

	/* Mask the completion line first: after EN drops no new flag
	 * can arrive, and a masked line cannot tail-chain even if a
	 * transfer was mid-flight. */
	if (g_refill != NULL)
		eas_irq_disconnect(cfg->tx_irq);

	/* Stop taking new data: RM0090 requires EN=0 and the stream
	 * finishing its current transfer before any other CR access.
	 * EN self-clears at the end of the in-flight item. */
	sys_write32(dma + DMA_SxCR, sys_read32(dma + DMA_SxCR) & ~DMA_CR_EN);
	for (t = 0; t < 100000u; t++) {
		if ((sys_read32(dma + DMA_SxCR) & DMA_CR_EN) == 0)
			break;
	}

	/* Sweep every stream4 flag: nothing may survive to re-pend. */
	sys_write32(DMA1_HIFCR, DMA_HIFCR_STREAM4_ALL);

	wr(dev, REG_CR2, rd(dev, REG_CR2) & ~CR2_TXDMAEN);
	wr(dev, REG_I2SCFGR, rd(dev, REG_I2SCFGR) & ~I2SCFGR_I2SE);
	g_playing = false;
	g_refill = NULL;
	return 0;
}

/* ---------------- capture (I2Sxext slave RX) ----------------------- */

/** Register block base for RX DMA stream N (DT value, DMA1_StreamN). */
static inline uintptr_t rx_dma_base(const struct device *dev)
{
	return DMA1_BASE + 0x10u + 0x18u * cfg_of(dev)->rx_stream;
}

static int i2s_stm32_capture_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				   i2s_drain_fn drain)
{
	const struct i2s_stm32_config *cfg = cfg_of(dev);
	uintptr_t ext = cfg->ext_base;
	uintptr_t dma = rx_dma_base(dev);
	int16_t *b0 = buf0;
	int16_t *b1 = buf1;

	if (cfg->rx_stream == 0)
		return -ENOSYS;
	if (buf0 == NULL || buf1 == NULL || frames == 0)
		return -EINVAL;
	if (g_capturing)
		return -EBUSY;

	/* Register the DMA completion interrupt. */
	if (drain == NULL)
		return -EINVAL;
	g_drain = drain;
	eas_irq_connect(cfg->rx_irq, 2, i2s_dma_rx_irq_entry, NULL);

	/* Companion I2Sxext block: slave RX, Philips, 16-bit.  It
	 * rides on the master block's BCLK/LRCK, so playback (or any
	 * other master TX) must be running for data to move. */
	sys_write32(ext + REG_I2SCFGR, I2SCFGR_I2SMOD | I2SCFGR_I2SCFG_SRX);
	sys_write32(ext + REG_I2SCFGR, sys_read32(ext + REG_I2SCFGR) | I2SCFGR_I2SE);
	sys_write32(ext + REG_CR2, CR2_RXDMAEN);

	/* RX DMA stream: circular double-buffer, 16-bit mem/periph,
	 * memory increment, peripheral->memory, completion IRQ. */
	uintptr_t cr = dma + DMA_SxCR;

	sys_write32(cr, 0); /* disable while configuring */
	sys_write32(dma + DMA_SxPAR, ext + REG_DR);
	sys_write32(dma + DMA_SxM0AR, (uintptr_t)b0);
	sys_write32(dma + DMA_SxM1AR, (uintptr_t)b1);
	sys_write32(dma + DMA_SxNDTR, (uint32_t)(frames * 2u)); /* 16-bit units */

	uint32_t dmacr = DMA_CR_DBM | DMA_CR_CIRC | DMA_CR_DIR_P2M | DMA_CR_MINC | DMA_CR_PSIZE_16 |
			 DMA_CR_MSIZE_16 | DMA_CR_TCIE | ((uint32_t)cfg->rx_channel << 25);

	/* Channel selection first, then arm with double-buffering. */
	sys_write32(cr, dmacr);
	sys_write32(cr, dmacr | DMA_CR_EN);

	g_capturing = true;
	return 0;
}

static int i2s_stm32_capture_stop(const struct device *dev)
{
	const struct i2s_stm32_config *cfg = cfg_of(dev);

	if (cfg->rx_stream == 0)
		return -ENOSYS;

	uintptr_t ext = cfg->ext_base;
	uintptr_t dma = rx_dma_base(dev);
	unsigned int t;

	/* Mask the completion line first: after EN drops no new flag
	 * can arrive, and a masked line cannot tail-chain even if a
	 * transfer was mid-flight. */
	eas_irq_disconnect(cfg->rx_irq);

	/* Stop taking new data: RM0090 requires EN=0 and the stream
	 * finishing its current transfer before any other CR access.
	 * EN self-clears at the end of the in-flight item. */
	sys_write32(dma + DMA_SxCR, sys_read32(dma + DMA_SxCR) & ~DMA_CR_EN);
	for (t = 0; t < 100000u; t++) {
		if ((sys_read32(dma + DMA_SxCR) & DMA_CR_EN) == 0)
			break;
	}

	/* Sweep every stream3 flag: nothing may survive to re-pend. */
	sys_write32(DMA1_LIFCR, DMA_LIFCR_STREAM3_ALL);

	sys_write32(ext + REG_CR2, sys_read32(ext + REG_CR2) & ~CR2_RXDMAEN);
	sys_write32(ext + REG_I2SCFGR, sys_read32(ext + REG_I2SCFGR) & ~I2SCFGR_I2SE);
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
