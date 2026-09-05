/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief GIC-400 interrupt controller driver
 *
 * Minimal GICv2 programming for a single CPU at EL1:
 *
 *   - GICD_CTLR / GICC_CTLR: enable group 1
 *   - GICC_PMR: allow all priorities
 *   - GICD_ISENABLER<n>: enable the timer PPI and SPI lines
 *   - GICC_IAR / GICC_EOIR: acknowledge and complete
 *
 * The EL1 physical timer (CNTP) arrives as PPI id 30; PL011 arrives
 * as SPI id 33 on QEMU virt.
 */

#include <eas/config.h>
#include "gic.h"
#include "sys_io.h"
#include "arm64_irq.h"
#include <generated/autoconf.h>

#define GICD_BASE CONFIG_GICD_BASE
#define GICC_BASE CONFIG_GICC_BASE

/* Distributor registers. */
#define GICD_CTLR      (GICD_BASE + 0x000)
#define GICD_ISENABLER (GICD_BASE + 0x100)
#define GICD_ICENABLER (GICD_BASE + 0x180)
#define GICD_ITARGETSR (GICD_BASE + 0x800)
#define GICD_ICPENDR   (GICD_BASE + 0x280)

/* CPU interface registers. */
#define GICC_CTLR (GICC_BASE + 0x000)
#define GICC_PMR  (GICC_BASE + 0x004)
#define GICC_IAR  (GICC_BASE + 0x00C)
#define GICC_EOIR (GICC_BASE + 0x010)

/* Enable both group 0 and group 1. */
#define GICD_ENABLE 3u
#define GICC_ENABLE 3u
#define GIC_PMR_ALL 0xFFu

void gic_init(void)
{
	/* CPU interface: accept all priorities, enable groups 0 + 1. */
	sys_write32(GICC_PMR, GIC_PMR_ALL);
	sys_write32(GICC_CTLR, GICC_ENABLE);

	/* Distributor: enable groups 0 + 1. */
	sys_write32(GICD_CTLR, GICD_ENABLE);

	/* Enable the EL1 physical timer PPI (id 30 -> ISENABLER0 bit 30). */
	gic_irq_enable(ARM64_TIMER_PPI_ID);
}

void gic_irq_enable(unsigned int id)
{
	/* Route SPIs to CPU 0 (affinity 0b01).  PPIs (id 16..31) are
	 * per-CPU and ignore ITARGETSR, so skip them. */
	if (id >= ARM64_GIC_SPI_BASE) {
		unsigned int reg = id / 4u;
		unsigned int shift = (id % 4u) * 8u;
		uint32_t val = sys_read32(GICD_ITARGETSR + reg * 4u);
		val = (val & ~(0xffu << shift)) | (0x01u << shift);
		sys_write32(GICD_ITARGETSR + reg * 4u, val);
		/* Clear any pending edge so the enable doesn't fire a
		 * stale interrupt. */
		sys_write32(GICD_ICPENDR + (id / 32u) * 4u, 1u << (id % 32u));
	}
	sys_write32(GICD_ISENABLER + (id / 32u) * 4u, 1u << (id % 32u));
}

void gic_irq_disable(unsigned int id)
{
	sys_write32(GICD_ICENABLER + (id / 32u) * 4u, 1u << (id % 32u));
}

unsigned int gic_ack(void)
{
	return sys_read32(GICC_IAR) & 0x3FFu;
}

void gic_eoi(unsigned int id)
{
	sys_write32(GICC_EOIR, id & 0x3FFu);
}
