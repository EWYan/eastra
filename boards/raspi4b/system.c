/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Raspberry Pi 4B board initialization
 *
 * Board hook called by eas_boot() (kernel/init.c) after BSS is
 * cleared and the boot stack is set up.  Muxes GPIO14/15 to the PL011
 * (real silicon boots the pins as inputs; QEMU wires them to the UART
 * already), initializes the GIC, console UART (PL011) and the
 * interrupt-driven console stream.  The kernel heap and kernel
 * objects are initialized by eas_boot() after this hook returns.
 * Interrupts are left disabled here; the first eret into the initial
 * thread enables them.
 */

#include <eas/config.h>
#include "board.h"

/* GIC bring-up (arch-private; declared here to keep the board from
 * reaching into the arch include tree). */
void gic_init(void);

#include <generated/dt_devices.h>
#include <eas/console.h>
#include <eas/drivers/uart.h>
#include <eas/arch.h>
#include <eas/sys/printk.h>
#include <sys_io.h>

extern char __isr_stack_bottom__[];
extern char __isr_stack_top__[];

/* GPIO controller (BCM2711): select the PL011 for the header pins.
 * GPFSEL1 covers GPIO10-19, three bits per pin: pin14 in bits [14:12],
 * pin15 in bits [17:15].  ALT0 (0b100) routes UART0_TXD/RXD. */
#define GPIO_GPFSEL1          0xfe200004UL
#define GPFSEL1_PIN14_15_MASK (0x3fu << 12)
#define GPFSEL1_ALT0_UART0    (0x24u << 12)

static void board_uart_pins_init(void)
{
	uint32_t val = sys_read32(GPIO_GPFSEL1);

	val &= ~GPFSEL1_PIN14_15_MASK;
	val |= GPFSEL1_ALT0_UART0;
	sys_write32(GPIO_GPFSEL1, val);
}

void eas_board_init(void)
{
	board_uart_pins_init();

	gic_init();

	DT_ALIAS_serial0_INIT();
	uart_console_set(&DT_CONSOLE);
	printk("\n[eastra] raspi4b boot\n");

	/* Bring up the BSC I2C controllers and SPI0 (the GPIO bank
	 * needs no init). */
	DT_NODE_i2c0_INIT();
	DT_NODE_i2c1_INIT();
	DT_NODE_spi0_INIT();

	console_init(&DT_CONSOLE);
}
