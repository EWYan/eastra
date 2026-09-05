/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARM PL011 UART driver (polling + interrupt driven)
 *
 * Minimal PrimeCell PL011 (ARM DDI 0183) driver behind the generic
 * uart device framework.  Phase 1 for the aarch64 port: QEMU virt's
 * PL011 at 0x09000000 with GIC id 33.
 *
 * The driver registers its ISR inside the device.init hook (the ISR
 * receives the device pointer) and serves the console stream's TX/RX
 * callbacks, mirroring uart_16550.c.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/arch.h>
#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/uart.h>
#include <eas/irq.h>
#include "sys_io.h"

#define REG_DR    0x000
#define REG_FR    0x018
#define REG_IBRD  0x024
#define REG_FBRD  0x028
#define REG_LCR   0x02c
#define REG_CR    0x030
#define REG_IMSC  0x038
#define REG_MIS   0x040
#define REG_ICR   0x044

#define FR_TXFF (1u << 5)
#define FR_RXFE (1u << 4)

#define LCR_FEN    (1u << 4)
#define LCR_8BITS  (3u << 5)

#define CR_UARTEN  (1u << 0)
#define CR_TXE     (1u << 8)
#define CR_RXE     (1u << 9)

#define IMSC_RX (1u << 4) /* RX interrupt              */
#define IMSC_RT (1u << 6) /* receive timeout interrupt */

#define MIS_RX (1u << 4)
#define MIS_RT (1u << 6)

struct pl011_config {
	uintptr_t base;
	unsigned int irq;
	unsigned int clk_hz;
	unsigned int baudrate;
};

struct pl011_data {
	uart_irq_callback_t cb;
	void *user_data;
};

static const struct pl011_config pl0110_config = {
	.base = CONFIG_PL0110_BASE,
	.irq = CONFIG_PL0110_IRQ,
	.clk_hz = CONFIG_PL0110_CLK_HZ,
	.baudrate = 115200,
};

static struct pl011_data pl0110_data;

static inline uintptr_t base_of(const struct device *dev)
{
	return ((const struct pl011_config *)dev->config)->base;
}

static inline uint32_t rd(const struct device *dev, unsigned reg)
{
	return sys_read32(base_of(dev) + reg);
}

static inline void wr(const struct device *dev, unsigned reg, uint32_t v)
{
	sys_write32(base_of(dev) + reg, v);
}

/* ---- interrupt handling --------------------------------------------------*/

static void pl011_irq_entry(int irq, void *arg)
{
	(void)irq;
	const struct device *dev = arg;

	uint32_t mis = rd(dev, REG_MIS);
	if (mis & (MIS_RX | MIS_RT)) {
		const struct uart_driver_ops *ops = uart_ops(dev);
		if (ops != NULL && ops->irq_callback_set != NULL) {
			struct pl011_data *data = (struct pl011_data *)dev->data;
			if (data->cb != NULL)
				data->cb(dev, data->user_data);
		}
	}
}

/* ---- framework ops --------------------------------------------------------*/

static void pl011_poll_send(const struct device *dev, unsigned char c)
{
	while (rd(dev, REG_FR) & FR_TXFF)
		;
	wr(dev, REG_DR, c);
}

static int pl011_poll_recv(const struct device *dev, unsigned char *c)
{
	if (rd(dev, REG_FR) & FR_RXFE)
		return -1;
	*c = (unsigned char)rd(dev, REG_DR);
	return 0;
}

static int pl011_irq_sendbuf(const struct device *dev, const uint8_t *tx, int size)
{
	for (int i = 0; i < size; i++)
		pl011_poll_send(dev, tx[i]);
	return size;
}

static int pl011_irq_recvbuf(const struct device *dev, uint8_t *rx, int size)
{
	int n = 0;
	while (n < size && !(rd(dev, REG_FR) & FR_RXFE)) {
		rx[n++] = (uint8_t)rd(dev, REG_DR);
	}
	return n;
}

static void pl011_irq_tx_enable(const struct device *dev, bool enable)
{
	uint32_t imsc = rd(dev, REG_IMSC);
	/* TX interrupt drives the drain loop; the port transmits slowly
	 * enough that polling + RX interrupts cover the console. */
	wr(dev, REG_IMSC, enable ? (imsc | (1u << 5)) : (imsc & ~(1u << 5)));
	(void)imsc;
}

static int pl011_irq_tx_ready(const struct device *dev)
{
	return (rd(dev, REG_FR) & FR_TXFF) == 0;
}

static void pl011_irq_rx_enable(const struct device *dev, bool enable)
{
	uint32_t imsc = rd(dev, REG_IMSC);
	uint32_t mask = IMSC_RX | IMSC_RT;
	wr(dev, REG_IMSC, enable ? (imsc | mask) : (imsc & ~mask));
}

static int pl011_irq_rx_ready(const struct device *dev)
{
	return (rd(dev, REG_FR) & FR_RXFE) == 0;
}

static void pl011_irq_update(const struct device *dev)
{
	(void)dev;
}

static int pl011_irq_callback_set(const struct device *dev, uart_irq_callback_t cb,
				  void *user_data)
{
	struct pl011_data *data = (struct pl011_data *)dev->data;
	data->cb = cb;
	data->user_data = user_data;
	return 0;
}

static const struct uart_driver_ops pl011_ops = {
	.poll_send = pl011_poll_send,
	.poll_recv = pl011_poll_recv,
	.irq_sendbuf = pl011_irq_sendbuf,
	.irq_recvbuf = pl011_irq_recvbuf,
	.irq_tx_enable = pl011_irq_tx_enable,
	.irq_tx_ready = pl011_irq_tx_ready,
	.irq_rx_enable = pl011_irq_rx_enable,
	.irq_rx_ready = pl011_irq_rx_ready,
	.irq_update = pl011_irq_update,
	.irq_callback_set = pl011_irq_callback_set,
};

/* ---- device init -----------------------------------------------------------*/

int pl0110_device_init(const struct device *dev)
{
	const struct pl011_config *cfg = (const struct pl011_config *)dev->config;

	/* Disable while programming. */
	wr(dev, REG_CR, 0);

	/* Divisor for 115200 from cfg->clk_hz (QEMU ignores this; real
	 * hardware needs the firmware-configured UARTCLK). */
	uint32_t divisor = (cfg->clk_hz + (8u * cfg->baudrate)) / (16u * cfg->baudrate);
	wr(dev, REG_IBRD, divisor >> 6);
	wr(dev, REG_FBRD, divisor & 0x3Fu);

	/* 8N1, enable FIFOs. */
	wr(dev, REG_LCR, LCR_FEN | LCR_8BITS);

	/* Mask all interrupt sources; console_init enables what it needs. */
	wr(dev, REG_IMSC, 0);

	/* Clear pending interrupts. */
	wr(dev, REG_ICR, 0x7FF);

	/* Enable the UART, TX and RX. */
	wr(dev, REG_CR, CR_UARTEN | CR_TXE | CR_RXE);

	((struct device *)dev)->state = EAS_DEVICE_STATE_READY;

	/* Register the ISR with the kernel IRQ table (the handler
	 * receives the device pointer and serves the console stream). */
	if (cfg->irq != 0)
		eas_irq_connect(cfg->irq, 1, pl011_irq_entry, (void *)dev);

	return 0;
}

const struct device pl0110 = {
	.name = "pl0110",
	.config = &pl0110_config,
	.api = &pl011_ops,
	.data = &pl0110_data,
	.init = pl0110_device_init,
};
