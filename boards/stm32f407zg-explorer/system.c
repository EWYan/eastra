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
#define RCC_APB1ENR (RCC_BASE + 0x40u) /* SPI2 (bit 14)                  */
#define RCC_APB2ENR (RCC_BASE + 0x44u) /* USART1 (bit 4)                 */

#define RCC_CR_HSEON  (1u << 16)
#define RCC_CR_HSERDY (1u << 17)
#define RCC_CR_PLLON  (1u << 24)
#define RCC_CR_PLLRDY (1u << 25)

#define RCC_AHB1ENR_GPIOA  (1u << 0)
#define RCC_AHB1ENR_GPIOB  (1u << 1)
#define RCC_AHB1ENR_GPIOC  (1u << 2)
#define RCC_AHB1ENR_GPIOD  (1u << 3)
#define RCC_AHB1ENR_GPIOF  (1u << 5)
#define RCC_AHB1ENR_GPIOG  (1u << 6)
#define RCC_APB1ENR_I2C1   (1u << 21)
#define RCC_APB2ENR_USART1 (1u << 4)

/* Ethernet MAC + DMA (AHB1) and SYSCFG (APB2). */
#define RCC_AHB1ENR_ETHMAC (1u << 25)
#define RCC_AHB1ENR_ENTX   (1u << 26)
#define RCC_AHB1ENR_ENRX   (1u << 27)
#define RCC_APB2ENR_SYSCFG (1u << 14)

/* Audio: DMA1 (AHB1) for the I2S stream, SPI2 (APB1) for I2S2. */
#define RCC_AHB1ENR_DMA1 (1u << 21)
#define RCC_APB1ENR_SPI2 (1u << 14)

/* SYSCFG memory remap / PMC block: the RMII selection lives in
 * SYSCFG_PMC at +0x04 (bit 23).  Must be programmed before the
 * Ethernet MAC clocks are enabled (RM0090 8.5.5). */
#define SYSCFG_BASE     0x40013800u
#define SYSCFG_PMC      (SYSCFG_BASE + 0x04u)
#define SYSCFG_PMC_RMII (1u << 23)

/* CFGR bus prescalers: AHB /1, APB1 /4 (42 MHz), APB2 /2 (84 MHz). */
#define RCC_CFGR_HPRE_DIV1  (0u << 4)
#define RCC_CFGR_PPRE1_DIV4 (5u << 10)
#define RCC_CFGR_PPRE2_DIV2 (4u << 13)
#define RCC_CFGR_SW_PLL     2u
#define RCC_CFGR_SWS_PLL    (2u << 2)

/* Main PLL from the 8 MHz HSE crystal: VCO in 1 MHz, VCO 336 MHz,
 * SYSCLK 168 MHz; Q = 7 keeps the 48 MHz peripheral clock exact
 * (USB/SDIO, unused for now). */
#define RCC_PLLCFGR_HSE_PLL168                                     \
	(8u /* M */ | (336u << 6) /* N */ | (0u << 16) /* P: /2 */ \
	 | (1u << 22) /* source: HSE */ | (7u << 24) /* Q: 48 MHz */)

/* ---- Flash latency (RM0090, ACR) ---------------------------------- */

#define FLASH_ACR             (0x40023C00u + 0x00u)
#define FLASH_ACR_LATENCY_5WS 5u

/* ---- GPIO / USART pinout (RM0090) --------------------------------- */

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
	 * pins, GPIOB the bit-bang I2C pins, GPIOC/GPIOG the
	 * Ethernet RMII pins, GPIOF the user LEDs, USART1 the
	 * console stream. */
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_GPIOA | RCC_AHB1ENR_GPIOB | RCC_AHB1ENR_GPIOC |
					  RCC_AHB1ENR_GPIOD | RCC_AHB1ENR_GPIOF |
					  RCC_AHB1ENR_GPIOG);
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_USART1 | RCC_APB2ENR_SYSCFG);

#ifdef CONFIG_ETH_STM32
	/* Select RMII before the MAC clocks go live (RM0090 8.5.5).
	 * Give the freshly gated SYSCFG clock a beat to spin up
	 * before the selection write, and write it twice -- on the
	 * F407-compatible clone populating this board the first
	 * write right behind the gate gets dropped. */
	for (volatile uint32_t i = 0; i < 200u; i++)
		;
	sys_set_bits(SYSCFG_PMC, SYSCFG_PMC_RMII);
	sys_set_bits(SYSCFG_PMC, SYSCFG_PMC_RMII);
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_ETHMAC | RCC_AHB1ENR_ENTX | RCC_AHB1ENR_ENRX);
#endif
}

static void board_console_pins_init(void)
{
	/* USART1 on PA9/PA10 (AF7), routed to the onboard CH340
	 * USB-serial bridge through the P6 jumpers.  The GPIO driver
	 * leaves the RCC gates to the board, like the USART driver. */
	gpio_config(DT_GPIOA, 9u, GPIO_ALT(7), GPIO_PULL_NONE);
	gpio_config(DT_GPIOA, 10u, GPIO_ALT(7), GPIO_PULL_NONE);
}

#ifdef CONFIG_ETH_STM32

/*
 * RMII pin muxing -- the Explorer board maps the TX signals to
 * GPIOG (not the PB11/12/13 generic ST RMII map), AF11:
 *   PA1 REF_CLK  PA2 MDIO  PA7 CRS_DV
 *   PC1 MDC      PC4 RXD0  PC5 RXD1
 *   PG11 TX_EN   PG13 TXD0 PG14 TXD1
 */
static void board_eth_pins_init(void)
{
	gpio_config(DT_GPIOA, 1u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOA, 2u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOA, 7u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOG, 11u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOG, 13u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOG, 14u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 1u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 4u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 5u, GPIO_ALT(11), GPIO_PULL_NONE);
}

/* YT8512C reset: PD3, active low (external 4.7K pull-up + 100 nF).
 * The PHY comes out of the board power ramp in a wedged state more
 * often than not, so give it a clean hard reset and settle time
 * before the first MDIO access. */
static void board_eth_phy_reset(void)
{
	gpio_config(DT_GPIOD, 3u, GPIO_DIR_OUTPUT, GPIO_PULL_NONE);
	gpio_set(DT_GPIOD, 3u, false);
	for (volatile uint32_t i = 0; i < 2000000u; i++)
		; /* ~20 ms at 168 MHz */
	gpio_set(DT_GPIOD, 3u, true);
	for (volatile uint32_t i = 0; i < 10000000u; i++)
		; /* ~100 ms for the PHY to come alive */
}

#endif /* CONFIG_ETH_STM32 */

#ifdef CONFIG_I2S_STM32

/* I2S2 audio pins to the ES8388 codec (ALIENTEK Explorer mapping):
 * LRCK PB12, SCLK PB13, SD PC3, MCLK PC6 -- all AF5; PC2 (AF6) is
 * the I2S2ext data pin (codec ADC -> MCU, used for recording). */
static void board_i2s_pins_init(void)
{
	gpio_config(DT_GPIOB, 12u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOB, 13u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 3u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 6u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 2u, GPIO_ALT(6), GPIO_PULL_NONE);
}

#endif /* CONFIG_I2S_STM32 */

void eas_board_init(void)
{
	clock_init();

	board_rcc_init();

#ifdef CONFIG_ETH_STM32
	board_eth_phy_reset();
	board_eth_pins_init();
#endif

#ifdef CONFIG_I2S_STM32
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_DMA1);
	sys_set_bits(RCC_APB1ENR, RCC_APB1ENR_SPI2);
	board_i2s_pins_init();
#endif

	board_console_pins_init();

	DT_USART1_INIT();
#ifdef CONFIG_I2C_STM32_SOFT
	DT_I2C1_INIT();
#endif
#ifdef CONFIG_I2S_STM32
	DT_I2S2_INIT();
#endif
#ifdef CONFIG_ES8388
	DT_ES8388_INIT();
#endif
	uart_console_set(DT_CONSOLE);
	printk("\n[eastra] stm32f407zg-explorer boot\n");

	console_init(DT_CONSOLE);
}
