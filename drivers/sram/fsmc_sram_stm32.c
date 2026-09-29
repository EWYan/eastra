/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief STM32 FSMC NORSRAM driver
 *
 * Maps one bank of the F4 FSMC NORSRAM interface as flat linear
 * memory (RM0090 ch. 36), plugged into the generic @ref
 * sram_driver_ops abstraction.  The external SRAM on the ALIENTEK
 * Explorer board (ISP SDRAM... a 1 MB 16-bit IS62WV51216 behind
 * FSMC_NE3 at 0x68000000) becomes ordinary read/write memory.
 *
 * Register walkthrough (bank N control block, byte offsets from
 * 0xA0000000 + 0x8 * (bank - 1)):
 *
 *   BCR   +0x00  chip select configuration (memory type, width,
 *                write enable, ...).
 *   BTR   +0x04  read timing: ADDSET[3:0] address setup,
 *                DATAST[7:0] data setup, in HCLK cycles.
 *
 * With 16-bit memory the FSMC divides the HCLK window in halfwords;
 * ADDSET=2 / DATAST=8 (~60 ns cycles) matches the ALIENTEK
 * reference settings for the 10 ns IS62WV51216.
 *
 * Board bring-up contract: RCC gates (FSMC + the GPIO banks) and
 * the pin muxing belong to the board; the bank number, the CPU
 * window and the timings are DT properties.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/sram.h>
#include <eas/drivers/stm32f4_rcc.h>
#include <sys_io.h>

#include "fsmc_sram_stm32_prv.h"

/* ---------------- register map ------------------------------------ */

/* Bank N: BCR at 0xA0000000 + 0x8*(N-1), BTR 4 bytes later. */
#define FSMC_Bank1_R_BASE 0xA0000000u

#define FSMC_BCR_MWID_16 (1u << 4)  /* 16-bit memory bus           */
#define FSMC_BCR_WREN    (1u << 12) /* write enable                */
#define FSMC_BCR_MBKEN   (1u << 0)  /* bank enable                 */

/* BTR: ADDSET[3:0] address setup, DATAST[15:8] data setup, both in
 * HCLK cycles. */
#define FSMC_BTR_ADDSET_m 0xFu
#define FSMC_BTR_DATAST_m 0xFFu

/* ---------------- accessors --------------------------------------- */

static inline const struct fsmc_sram_config *cfg_of(const struct device *dev)
{
	return (const struct fsmc_sram_config *)dev->config;
}

/* ---------------- ops --------------------------------------------- */

static int fsmc_sram_enable(const struct device *dev)
{
	const struct fsmc_sram_config *cfg = cfg_of(dev);
	uintptr_t bcr = FSMC_Bank1_R_BASE + 0x8u * (cfg->bank - 1u);
	uintptr_t btr = bcr + 0x4u;
	uint32_t bcrv;

	if (cfg->bank == 0 || cfg->bank > 4u)
		return -EINVAL;

	/* Keep MBKEN clear while reprogramming the bank (RM0090).
	 * BCR: write enable + 16-bit memory, the reset defaults cover
	 * the rest (SRAM type, no mux, async mode A).  BTR: the DT
	 * addset/datast HCLK-cycle timings. */
	bcrv = FSMC_BCR_MWID_16 | FSMC_BCR_WREN;
	sys_write32(bcr, bcrv);
	sys_write32(btr, ((uint32_t)(cfg->addset & FSMC_BTR_ADDSET_m) << 0) |
				 ((uint32_t)(cfg->datast & FSMC_BTR_DATAST_m) << 8));
	sys_write32(bcr, bcrv | FSMC_BCR_MBKEN);
	return 0;
}

/* ---------------- init -------------------------------------------- */

int fsmc_sram_device_init(struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL || cfg_of(dev)->base == 0 || cfg_of(dev)->size == 0)
		return -1;
	if (cfg_of(dev)->bank == 0 || cfg_of(dev)->bank > 4u)
		return -1;

	/* Own RCC gate: the FSMC register block (cfg->base is the
	 * memory window, not the controller). */
	{
		int rc = stm32f4_rcc_enable(FSMC_Bank1_R_BASE);

		if (rc != 0)
			return rc;
	}

	/* Mux the DT pin children: every FSMC signal is AF12, and
	 * the 16-bit SRAM wants the byte-lane pulls up. */
	for (unsigned int i = 0; i < cfg_of(dev)->num_pins; i++) {
		const struct fsmc_sram_pin *p = &cfg_of(dev)->pins[i];

		gpio_config(p->bank, p->pin, GPIO_ALT(12), GPIO_PULL_UP);
	}

	/* Program the bank timing right here: after DT_x_INIT() the
	 * controller is fully usable -- memory-mapped .ext_ram
	 * buffers need no runtime enable from anyone.  The .enable
	 * op re-runs the same programming for callers that want it. */
	int rc = fsmc_sram_enable(dev);

	if (rc != 0)
		return rc;

	dev->state = EAS_DEVICE_STATE_READY;
	return 0;
}

/* ---------------- ops table --------------------------------------- */

const struct sram_driver_ops fsmc_sram_driver_ops = {
	.enable = fsmc_sram_enable,
};
