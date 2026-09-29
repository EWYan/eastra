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
#define RCC_APB2ENR (RCC_BASE + 0x44u) /* USART1 (console path)          */

#define RCC_CR_HSEON  (1u << 16)
#define RCC_CR_HSERDY (1u << 17)
#define RCC_CR_PLLON  (1u << 24)
#define RCC_CR_PLLRDY (1u << 25)

#define RCC_AHB1ENR_GPIOA  (1u << 0)
#define RCC_AHB1ENR_GPIOB  (1u << 1)
#define RCC_AHB1ENR_GPIOC  (1u << 2)
#define RCC_AHB1ENR_GPIOD  (1u << 3)
#define RCC_AHB1ENR_GPIOE  (1u << 4)
#define RCC_AHB1ENR_GPIOF  (1u << 5)
#define RCC_AHB1ENR_GPIOG  (1u << 6)
#define RCC_AHB1ENR_PWR    (1u << 28)
#define RCC_APB2ENR_USART1 (1u << 4)

/* PWR clock control: VOS (RM0090 5.4.1) selects the main regulator
 * output.  Scale 1 (VOS=1, the F407 reset default) is required for
 * HCLK 168 MHz -- set it explicitly rather than trusting the
 * clone's reset value. */
#define PWR_BASE   0x40007000u
#define PWR_CR     (PWR_BASE + 0x00u)
#define PWR_CR_VOS (1u << 14)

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

/* ---- Flash latency + caches (RM0090, ACR) -------------------------- */

#define FLASH_ACR             (0x40023C00u + 0x00u)
#define FLASH_ACR_LATENCY_5WS 5u
#define FLASH_ACR_PRFTEN      (1u << 8)  /* prefetch buffer            */
#define FLASH_ACR_ICEN        (1u << 9)  /* instruction cache          */
#define FLASH_ACR_DCEN        (1u << 10) /* data cache                */

/* ---- GPIO / USART pinout (RM0090) --------------------------------- */

static void clock_init(void)
{
	uint32_t cfgr;

	/* Regulator Scale 1 before the PLL rise (RM0090 5.4.1): the
	 * VOS=1 setting that 168 MHz requires.  The PWR block needs
	 * its AHB1 gate open first. */
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_PWR);
	sys_set_bits(PWR_CR, PWR_CR_VOS);

	/* Start the external crystal and wait for it to stabilise.
	 * The 8 MHz crystal is soldered on the board, so an
	 * unconditional wait matches the ST reference bring-up. */
	sys_set_bits(RCC_CR, RCC_CR_HSEON);
	while ((sys_read32(RCC_CR) & RCC_CR_HSERDY) == 0)
		;

	/* Flash: 5 wait states for the 168 MHz rise, and the prefetch
	 * buffer + I/D caches on (RM0090 3.7.1) -- code runs from
	 * flash, so without the caches every fetch eats the wait
	 * states.  One write sets all four fields. */
	sys_write32(FLASH_ACR,
		    FLASH_ACR_LATENCY_5WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN);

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

	/* Peripheral clock gates for everything the board uses:
	 * every later pin/peripheral write needs its gate open --
	 * writes to an unclocked block are silently dropped on the
	 * bus.  GPIOA carries the console pins, GPIOB the bit-bang
	 * I2C pins, GPIOC/GPIOG the Ethernet RMII pins, GPIOF the
	 * user LEDs, USART1 the console stream. */
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_GPIOA | RCC_AHB1ENR_GPIOB | RCC_AHB1ENR_GPIOC |
					  RCC_AHB1ENR_GPIOD | RCC_AHB1ENR_GPIOE |
					  RCC_AHB1ENR_GPIOF | RCC_AHB1ENR_GPIOG);
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_USART1);
}

/* ---- Per-driver bring-up -------------------------------------------
 *
 * Drivers own their RCC gates and their DT-described pins now;
 * what is left here is board policy: the console path order, the
 * PHY hard reset and the DT instance checklist.
 */

static void board_console_init(void)
{
	/* USART1 on PA9/PA10 (AF7) via the onboard CH340 USB-serial
	 * bridge through the P6 jumpers; pins are DT children muxed
	 * by the driver, the USART1 clock is the console-path gate
	 * clock_init() opened. */
	DT_USART1_INIT();
	uart_console_set(DT_CONSOLE);
	printk("\n[eastra] stm32f407zg-explorer boot\n");
	console_init(DT_CONSOLE);
}

#ifdef CONFIG_ETH_STM32

/** PHY hard-reset assert (the only Ethernet bit that is board
 *  policy): the YT8512C (PD3, active low, external 4.7K pull-up
 *  + 100 nF) comes out of the board power ramp wedged more often
 *  than not, so it is held cleanly in reset until main.c releases
 *  it from thread context -- eas_board_init() predates the kernel
 *  tick, where the only delay primitive would be an uncalibrated
 *  busy-wait loop.  RMII selection, MAC clocks and pin muxing are
 *  the driver's. */
static void board_phy_reset_assert(void)
{
	gpio_config(DT_GPIOD, 3u, GPIO_DIR_OUTPUT, GPIO_PULL_NONE);
	gpio_set(DT_GPIOD, 3u, false);
}

#endif /* CONFIG_ETH_STM32 */

#ifdef CONFIG_I2S_STM32

/** I2S2: pins and clock are DT children / the driver's own gate. */
static void board_i2s_init(void)
{
	DT_I2S2_INIT();
}

#endif /* CONFIG_I2S_STM32 */

#ifdef CONFIG_FSMC_SRAM_STM32

/** SRAM: pins (AF12, pull-ups) and the FSMC gate are the driver's
 *  own now, from the DT pin children. */
static void board_sram_init(void)
{
	DT_SRAM1_INIT();
	/* The driver's init programs the FSMC bank timing, so the
	 * whole window is memory-mapped from here on (.ext_ram). */
}

#endif /* CONFIG_FSMC_SRAM_STM32 */

#ifdef CONFIG_ADC_STM32

/** ADC1: gate and converter are the driver's own now (the analog
 *  pin -- the RP1 potentiometer on PA5 -- is DT-described). */
static void board_adc_init(void)
{
	DT_ADC1_INIT();
}

#endif /* CONFIG_ADC_STM32 */

#ifdef CONFIG_DAC_STM32

/** DAC1: gate and channel are the driver's own now (the output
 *  pin -- the header's DAC1_OUT1 on PA4 -- is DT-described). */
static void board_dac_init(void)
{
	DT_DAC1_INIT();
}

#endif /* CONFIG_DAC_STM32 */

#ifdef CONFIG_TIMER_STM32

/** TIM2/TIM3/TIM14/TIM9: gates are the driver's own now; the PWM
 *  and capture pins are DT-described and configured by it. */
static void board_timer_init(void)
{
	DT_TIM2_INIT();
	DT_TIM3_INIT();
	DT_TIM14_INIT();
	DT_TIM9_INIT();
}

#endif /* CONFIG_TIMER_STM32 */

#if defined(CONFIG_SD_SPI) || defined(CONFIG_SDIO_STM32)

/** SD card slot: one slot, two hosts wired on the same pins
 *  (sdcard0 = bit-banged SPI mode, sdcard1 = the native SDIO
 *  controller).  Both device inits are registration only -- each
 *  host claims the bus pins per session (through its first
 *  set_clock), so either can run at any time.  (The SDIO clock
 *  gate opens in its driver's init now.) */
static void board_sdio_init(void)
{
#ifdef CONFIG_SDIO_STM32
	DT_ALIAS_SDCARD1_INIT();
#endif
#ifdef CONFIG_SD_SPI
	DT_ALIAS_SDCARD0_INIT();
#endif
}

#endif /* CONFIG_SD_SPI || CONFIG_SDIO_STM32 */

#ifdef CONFIG_DMA_STM32

/** DMA controllers: DT instances (the AHB1 gates open in the
 *  driver's init now).  Stream IRQs are attached by the driver. */
static void board_dma_init(void)
{
	DT_DMA1_INIT();
	DT_DMA2_INIT();
}

#endif /* CONFIG_DMA_STM32 */

void eas_board_init(void)
{
	clock_init();

	board_console_init();

#ifdef CONFIG_ETH_STM32
	board_phy_reset_assert();
#endif

/* Soft-I2C1 bus (PB8/PB9): carries the codec control port, the
 * EEPROM and the sensors.  Independent of the I2S audio path --
 * guarding it there instead would break the link when the codec
 * bus is enabled without I2S and skip the bus entirely the other
 * way round. */
#ifdef CONFIG_I2C_STM32_SOFT
	DT_I2C1_INIT();
#endif

#ifdef CONFIG_I2S_STM32
	board_i2s_init();
#endif

#ifdef CONFIG_ES8388
	DT_ES8388_INIT();
#endif

#ifdef CONFIG_AUDIO_CARD
	DT_SOUND_INIT();
#endif

#ifdef CONFIG_FSMC_SRAM_STM32
	board_sram_init();
#endif

#ifdef CONFIG_ADC_STM32
	board_adc_init();
#endif

#ifdef CONFIG_DAC_STM32
	board_dac_init();
#endif

#ifdef CONFIG_TIMER_STM32
	board_timer_init();
#endif

#if defined(CONFIG_SD_SPI) || defined(CONFIG_SDIO_STM32)
	board_sdio_init();
#endif

#ifdef CONFIG_DMA_STM32
	board_dma_init();
#endif
}
