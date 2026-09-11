/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ALIENTEK Explorer STM32F407ZGT6 board initialization
 *
 * Board hook called by eas_boot() (kernel/init.c) after the reset
 * handler has copied .data and cleared .bss.  Brings up the clock
 * tree, then the console path out of reset: peripheral clocks in
 * RCC, pin muxing on GPIOA, then the DT-generated USART instance
 * and the console stream.
 *
 * Clock tree (RM0090): the 8 MHz HSE crystal feeds the main PLL
 * (M = 8, N = 336, P = 2) for a 168 MHz HCLK; APB1 runs at 42 MHz
 * (HCLK/4) and APB2 at 84 MHz (HCLK/2), which is where USART1
 * hangs.  Flash runs 5 wait states (168 MHz at 3.3 V).  SysTick
 * counts against HCLK (CONFIG_ARM_SYSTICK_HZ).
 */

#include <eas/config.h>
#include "board.h"

#include <generated/dt_devices.h>
#include <eas/console.h>
#include <eas/drivers/uart.h>
#include <eas/arch.h>
#include <eas/sys/printk.h>
#include <sys_io.h>

/* ---- STM32F4 RCC / Flash (reset tree; see RM0090) ----------------- */

#define RCC_BASE    0x40023800u
#define RCC_CR      (RCC_BASE + 0x00u) /* clock control                  */
#define RCC_PLLCFGR (RCC_BASE + 0x04u) /* PLL configuration              */
#define RCC_CFGR    (RCC_BASE + 0x08u) /* clock configuration            */
#define RCC_AHB1ENR (RCC_BASE + 0x30u) /* GPIO clocks                    */
#define RCC_APB2ENR (RCC_BASE + 0x44u) /* USART1 (bit 4)                 */

#define RCC_CR_HSEON   (1u << 16)
#define RCC_CR_HSERDY  (1u << 17)
#define RCC_CR_PLLON   (1u << 24)
#define RCC_CR_PLLRDY  (1u << 25)

#define RCC_AHB1ENR_GPIOA (1u << 0)
#define RCC_AHB1ENR_GPIOF (1u << 5)
#define RCC_APB2ENR_USART1 (1u << 4)

/* CFGR bus prescalers: AHB /1, APB1 /4 (42 MHz), APB2 /2 (84 MHz). */
#define RCC_CFGR_HPRE_DIV1   (0u << 4)
#define RCC_CFGR_PPRE1_DIV4  (5u << 10)
#define RCC_CFGR_PPRE2_DIV2  (4u << 13)
#define RCC_CFGR_SW_PLL      2u
#define RCC_CFGR_SWS_PLL     (2u << 2)

/* Main PLL from the 8 MHz HSE crystal: VCO in 1 MHz, VCO 336 MHz,
 * SYSCLK 168 MHz; Q = 7 keeps the 48 MHz peripheral clock exact
 * (USB/SDIO, unused for now). */
#define RCC_PLLCFGR_HSE_PLL168                                             \
	(8u /* M */ | (336u << 6) /* N */ | (0u << 16) /* P: /2 */         \
	 | (1u << 22) /* source: HSE */ | (7u << 24) /* Q: 48 MHz */)

/* ---- Flash latency (RM0090, ACR) ---------------------------------- */

#define FLASH_ACR (0x40023C00u + 0x00u)
#define FLASH_ACR_LATENCY_5WS 5u

/* ---- GPIO (AHB1; bases at 0x40020000 + port * 0x400) -------------- */

#define GPIOA_BASE 0x40020000u
#define GPIOF_BASE 0x40021400u

#define GPIO_MODER(base) ((base) + 0x00u)
#define GPIO_OTYPER(base) ((base) + 0x04u)
#define GPIO_OSPEEDR(base) ((base) + 0x08u)
#define GPIO_ODR(base) ((base) + 0x14u)
#define GPIO_AFRL(base) ((base) + 0x20u)

/* Alternate function 7 = USART1/2/3 on STM32F4. */
#define GPIO_AF7 7u

/* Explorer user LEDs: PF9 (LED0) / PF10 (LED1), active low. */
#define LED0_PIN 9u
#define LED1_PIN 10u

/* Program one pin's mode (00 input, 01 output, 10 alternate) and,
 * for the alternate mode, the AF number.
 */
static void gpio_pin_cfg(uintptr_t port, unsigned pin, uint32_t mode, unsigned af)
{
	uint32_t val;

	val = sys_read32(GPIO_MODER(port));
	val &= ~(0x3u << (pin * 2u));
	val |= mode << (pin * 2u);
	sys_write32(GPIO_MODER(port), val);

	if (mode == 2u) {
		uint32_t afr = sys_read32(pin < 8u ? GPIO_AFRL(port) : GPIO_AFRL(port) + 4u);
		uint32_t shift = (pin % 8u) * 4u;

		afr &= ~(0xFu << shift);
		afr |= af << shift;
		sys_write32(pin < 8u ? GPIO_AFRL(port) : GPIO_AFRL(port) + 4u, afr);
	}
}

static void clock_init(void)
{
	uint32_t cfgr;

	/* Start the external crystal and wait for it to stabilise.
	 * The 8 MHz crystal is soldered on the board, so an
	 * unconditional wait matches the ST reference bring-up. */
	sys_set_bits(RCC_CR, RCC_CR_HSEON);
	while ((sys_read32(RCC_CR) & RCC_CR_HSERDY) == 0)
		;

	/* Flash: 5 wait states before the bus clock rises. */
	sys_write32(FLASH_ACR, FLASH_ACR_LATENCY_5WS);

	/* Bus prescalers, then the main PLL. */
	cfgr = sys_read32(RCC_CFGR);
	cfgr &= ~((0xFu << 4) | (0x7u << 10) | (0x7u << 13));
	cfgr |= RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;
	sys_write32(RCC_CFGR, cfgr);
	sys_write32(RCC_PLLCFGR, RCC_PLLCFGR_HSE_PLL168);
	sys_set_bits(RCC_CR, RCC_CR_PLLON);
	while ((sys_read32(RCC_CR) & RCC_CR_PLLRDY) == 0)
		;

	/* Switch SYSCLK to the PLL and wait for the handover. */
	cfgr = sys_read32(RCC_CFGR);
	cfgr = (cfgr & ~0x3u) | RCC_CFGR_SW_PLL;
	sys_write32(RCC_CFGR, cfgr);
	while ((sys_read32(RCC_CFGR) & 0xCu) != RCC_CFGR_SWS_PLL)
		;
}

static void board_console_pins_init(void)
{
	/* Peripheral clocks: GPIOA for the console pins, GPIOF for
	 * the user LEDs, USART1 on APB2. */
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_GPIOA);
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_GPIOF);
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_USART1);

	/* USART1 on PA9/PA10 (AF7), routed to the onboard CH340
	 * USB-serial bridge through the P6 jumpers. */
	gpio_pin_cfg(GPIOA_BASE, 9u, 2u, GPIO_AF7);
	gpio_pin_cfg(GPIOA_BASE, 10u, 2u, GPIO_AF7);
}

static void board_leds_init(void)
{
	/* Output, push-pull, active low: drive both high (dark). */
	gpio_pin_cfg(GPIOF_BASE, LED0_PIN, 1u, 0);
	gpio_pin_cfg(GPIOF_BASE, LED1_PIN, 1u, 0);
	sys_set_bits(GPIO_ODR(GPIOF_BASE), (1u << LED0_PIN) | (1u << LED1_PIN));
}

void board_led_set(unsigned led, int on)
{
	uint32_t pin = led == BOARD_LED_0 ? LED0_PIN : LED1_PIN;
	uint32_t mask = 1u << pin;

	if (on)
		sys_clear_bits(GPIO_ODR(GPIOF_BASE), mask);
	else
		sys_set_bits(GPIO_ODR(GPIOF_BASE), mask);
}

void eas_board_init(void)
{
	clock_init();

	board_leds_init();
	board_console_pins_init();

	DT_NODE_usart1_INIT();
	uart_console_set(&DT_CONSOLE);
	printk("\n[eastra] stm32f407zg-explorer boot\n");

	console_init(&DT_CONSOLE);
}
