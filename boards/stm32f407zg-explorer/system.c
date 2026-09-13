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
#include <eas/drivers/gpio.h>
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

/* ---- GPIO / USART pinout (RM0090) --------------------------------- */

/* Explorer user LEDs: PF9 (LED0) / PF10 (LED1), active low. */
#define LED0_PIN 9u
#define LED1_PIN 10u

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

static void board_rcc_init(void)
{
	/* Peripheral clocks first: every later pin/peripheral write
	 * needs its RCC gate open -- writes to an unclocked block are
	 * silently dropped on the bus.  GPIOA carries the console
	 * pins, GPIOF the user LEDs, USART1 the console stream. */
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_GPIOA);
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_GPIOF);
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_USART1);
}

static void board_console_pins_init(void)
{
	/* USART1 on PA9/PA10 (AF7), routed to the onboard CH340
	 * USB-serial bridge through the P6 jumpers.  The GPIO driver
	 * leaves the RCC gates to the board, like the USART driver. */
	gpio_config(&DT_NODE_gpioa, 9u, GPIO_ALT(7), GPIO_PULL_NONE);
	gpio_config(&DT_NODE_gpioa, 10u, GPIO_ALT(7), GPIO_PULL_NONE);
}

static void board_leds_init(void)
{
	/* Output, push-pull, active low: drive both high (dark). */
	gpio_config(&DT_NODE_gpiof, LED0_PIN, GPIO_DIR_OUTPUT, GPIO_PULL_NONE);
	gpio_config(&DT_NODE_gpiof, LED1_PIN, GPIO_DIR_OUTPUT, GPIO_PULL_NONE);
	gpio_set(&DT_NODE_gpiof, LED0_PIN, false);
	gpio_set(&DT_NODE_gpiof, LED1_PIN, false);
}

void board_led_set(unsigned led, int on)
{
	unsigned pin = led == BOARD_LED_0 ? LED0_PIN : LED1_PIN;

	gpio_set(&DT_NODE_gpiof, pin, on != 0);
}

void eas_board_init(void)
{
	clock_init();

	board_rcc_init();
	board_leds_init();
	board_console_pins_init();

	DT_NODE_usart1_INIT();
	uart_console_set(&DT_CONSOLE);
	printk("\n[eastra] stm32f407zg-explorer boot\n");

	console_init(&DT_CONSOLE);
}
