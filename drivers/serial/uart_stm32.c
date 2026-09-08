/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 USART driver
 *
 * A small, self-contained driver for the STM32 USART block (L4/F4
 * generation: CR1/ISR/RDR/TDR register set) that plugs into the
 * generic @ref uart_driver_ops abstraction defined in
 * @c <eas/drivers/uart.h>.
 *
 * The peripheral clock (RCC) and the pin mux belong to board-level
 * bring-up and must already be running when the device.init hook
 * programs the line -- QEMU's RCC model gates the USART behind its
 * enable bit exactly like the silicon does.
 *
 * The driver registers its ISR inside the device.init hook (the ISR
 * receives the device pointer).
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
#include <sys_io.h>

#include "uart_stm32_prv.h"

/* ---------------- STM32 USART register map (byte offsets) -------- */
/* (L4 generation; the legacy SR/DR pair became ISR/RDR/TDR)       */

#define REG_CR1 0x00 /* RW: control 1                                  */
#define REG_CR2 0x04 /* RW: control 2                                  */
#define REG_CR3 0x08 /* RW: control 3                                  */
#define REG_BRR 0x0C /* RW: baud rate                                  */
#define REG_ISR 0x1C /* R:  interrupt & status                         */
#define REG_ICR 0x20 /* W:  interrupt flag clear                       */
#define REG_RDR 0x24 /* R:  receive data                               */
#define REG_TDR 0x28 /* W:  transmit data                              */

/* CR1 bits */
#define CR1_UE     (1u << 0) /* usart enable                          */
#define CR1_RE     (1u << 2) /* receiver enable                       */
#define CR1_TE     (1u << 3) /* transmitter enable                    */
#define CR1_RXNEIE (1u << 5) /* rx-not-empty interrupt enable        */
#define CR1_TXEIE  (1u << 7) /* tx-empty interrupt enable             */

/* ISR bits */
#define ISR_PE   (1u << 0) /* parity error                             */
#define ISR_FE   (1u << 1) /* framing error                            */
#define ISR_ORE  (1u << 3) /* overrun                                  */
#define ISR_RXNE (1u << 5) /* rx data register not empty             */
#define ISR_TC   (1u << 6) /* transmission complete                    */
#define ISR_TXE  (1u << 7) /* tx data register empty                   */

/* ---------------- accessors --------------------------------------- */

static inline const struct uart_stm32_config *cfg_of(const struct device *dev)
{
	return (const struct uart_stm32_config *)dev->config;
}

static inline struct uart_stm32_data *data_of(const struct device *dev)
{
	return (struct uart_stm32_data *)dev->data;
}

static inline uint32_t rd(const struct device *dev, unsigned reg)
{
	return sys_read32(cfg_of(dev)->base + reg);
}

static inline void wr(const struct device *dev, unsigned reg, uint32_t v)
{
	sys_write32(cfg_of(dev)->base + reg, v);
}

/* ---------------- ops --------------------------------------------- */

static void uart_stm32_irq_entry(int irq, void *arg);

int uart_stm32_device_init(const struct device *dev)
{
	const struct uart_stm32_config *cfg = cfg_of(dev);
	uint32_t brr;

	if (dev == NULL || cfg == NULL || cfg->base == 0 || cfg->clk_hz == 0 || cfg->baudrate == 0)
		return -1;

	/* BRR = PCLK / baud (oversampling by 16); rounded. */
	brr = (cfg->clk_hz + cfg->baudrate / 2u) / cfg->baudrate;
	if (brr == 0)
		brr = 1;

	/* Disable while programming. */
	wr(dev, REG_CR1, 0);

	wr(dev, REG_CR2, 0); /* 8N1 defaults */
	wr(dev, REG_CR3, 0);
	wr(dev, REG_BRR, brr);

	/* Clear latched error flags. */
	wr(dev, REG_ICR, ISR_PE | ISR_FE | ISR_ORE);

	/* Enable the USART, TX and RX. */
	wr(dev, REG_CR1, CR1_UE | CR1_TE | CR1_RE);

	((struct device *)dev)->state = EAS_DEVICE_STATE_READY;

	/* Register the ISR with the kernel IRQ table if the instance
	 * has an interrupt line.  The handler receives the device
	 * pointer. */
	if (cfg->irq != 0)
		eas_irq_connect(cfg->irq, 1, uart_stm32_irq_entry, (void *)dev);

	return 0;
}

static void uart_stm32_poll_send(const struct device *dev, unsigned char c)
{
	while ((rd(dev, REG_ISR) & ISR_TXE) == 0)
		;
	wr(dev, REG_TDR, c);
}

static int uart_stm32_poll_recv(const struct device *dev, unsigned char *c)
{
	if ((rd(dev, REG_ISR) & ISR_RXNE) == 0)
		return -1;
	*c = (unsigned char)rd(dev, REG_RDR);
	return 0;
}

static int uart_stm32_irq_sendbuf(const struct device *dev, const uint8_t *tx, int size)
{
	int i;
	for (i = 0; i < size; i++) {
		if ((rd(dev, REG_ISR) & ISR_TXE) == 0)
			break;
		wr(dev, REG_TDR, tx[i]);
	}
	return i;
}

static int uart_stm32_irq_recvbuf(const struct device *dev, uint8_t *rx, int size)
{
	int i;
	for (i = 0; i < size; i++) {
		if ((rd(dev, REG_ISR) & ISR_RXNE) == 0)
			break;
		rx[i] = (uint8_t)rd(dev, REG_RDR);
	}
	return i;
}

static void uart_stm32_irq_tx_enable(const struct device *dev, bool enable)
{
	uint32_t cr1 = rd(dev, REG_CR1);
	cr1 = enable ? (cr1 | CR1_TXEIE) : (cr1 & ~CR1_TXEIE);
	wr(dev, REG_CR1, cr1);
}

static int uart_stm32_irq_tx_ready(const struct device *dev)
{
	return (rd(dev, REG_ISR) & ISR_TXE) ? 1 : 0;
}

static void uart_stm32_irq_rx_enable(const struct device *dev, bool enable)
{
	uint32_t cr1 = rd(dev, REG_CR1);
	cr1 = enable ? (cr1 | CR1_RXNEIE) : (cr1 & ~CR1_RXNEIE);
	wr(dev, REG_CR1, cr1);
}

static int uart_stm32_irq_rx_ready(const struct device *dev)
{
	return (rd(dev, REG_ISR) & ISR_RXNE) ? 1 : 0;
}

static void uart_stm32_irq_update(const struct device *dev)
{
	/* Latch the current status; flags clear through ICR in the
	 * ISR entry after the callback drained the data. */
	(void)rd(dev, REG_ISR);
}

static int uart_stm32_irq_callback_set(const struct device *dev, uart_irq_callback_t cb,
				       void *user_data)
{
	struct uart_stm32_data *d = data_of(dev);
	if (d == NULL)
		return -ENOSYS;
	d->cb = cb;
	d->user_data = user_data;
	return 0;
}

/* ---------------- ops table --------------------------------------- */

const struct uart_driver_ops uart_stm32_driver_ops = {
	.poll_send = uart_stm32_poll_send,
	.poll_recv = uart_stm32_poll_recv,
	.irq_sendbuf = uart_stm32_irq_sendbuf,
	.irq_recvbuf = uart_stm32_irq_recvbuf,
	.irq_tx_enable = uart_stm32_irq_tx_enable,
	.irq_tx_ready = uart_stm32_irq_tx_ready,
	.irq_rx_enable = uart_stm32_irq_rx_enable,
	.irq_rx_ready = uart_stm32_irq_rx_ready,
	.irq_update = uart_stm32_irq_update,
	.irq_callback_set = uart_stm32_irq_callback_set,
};

/* ---------------- IRQ entry --------------------------------------- */

static void uart_stm32_irq_entry(int irq, void *arg)
{
	const struct device *dev = arg;

	(void)irq;
	if (dev == NULL)
		return;

	struct uart_stm32_data *d = data_of(dev);
	if (d && d->cb)
		d->cb(dev, d->user_data);

	/* Clear error flags after the callback has drained the data.
	 * RXNE clears by reading RDR and TXE by writing TDR, both done
	 * inside the callback; only the sticky error flags need ICR. */
	wr(dev, REG_ICR, ISR_PE | ISR_FE | ISR_ORE);
}
