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
#define RCC_AHB1ENR_GPIOE  (1u << 4)
#define RCC_AHB1ENR_GPIOF  (1u << 5)
#define RCC_AHB1ENR_GPIOG  (1u << 6)
#define RCC_APB1ENR_I2C1   (1u << 21)
#define RCC_APB1ENR_TIM2   (1u << 0)
#define RCC_APB1ENR_TIM3   (1u << 1)
#define RCC_APB1ENR_TIM14  (1u << 8)
#define RCC_APB2ENR_USART1 (1u << 4)
#define RCC_APB2ENR_ADC1   (1u << 8)
#define RCC_APB2ENR_SDIO   (1u << 11)
#define RCC_APB2ENR_TIM9   (1u << 16)
#define RCC_APB1ENR_DAC    (1u << 29)

/* Ethernet MAC + DMA (AHB1) and SYSCFG (APB2). */
#define RCC_AHB1ENR_ETHMAC (1u << 25)
#define RCC_AHB1ENR_ENTX   (1u << 26)
#define RCC_AHB1ENR_ENRX   (1u << 27)
#define RCC_APB2ENR_SYSCFG (1u << 14)

/* Audio: DMA1 (AHB1) for the I2S stream, SPI2 (APB1) for I2S2. */
#define RCC_AHB1ENR_DMA1 (1u << 21)
#define RCC_AHB1ENR_DMA2 (1u << 22)
#define RCC_APB1ENR_SPI2 (1u << 14)

/* External SRAM: the FSMC hangs on AHB3, not AHB1. */
#define RCC_AHB1ENR_PWR  (1u << 28)
#define RCC_AHB3ENR      (RCC_BASE + 0x38u)
#define RCC_AHB3ENR_FSMC (1u << 0)

/* PWR clock control: VOS (RM0090 5.4.1) selects the main regulator
 * output.  Scale 1 (VOS=1, the F407 reset default) is required for
 * HCLK 168 MHz -- set it explicitly rather than trusting the
 * clone's reset value. */
#define PWR_BASE   0x40007000u
#define PWR_CR     (PWR_BASE + 0x00u)
#define PWR_CR_VOS (1u << 14)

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
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_USART1 | RCC_APB2ENR_SYSCFG);
}

/* ---- Per-driver bring-up -------------------------------------------
 *
 * One function per peripheral, each owning everything its hardware
 * needs before the driver's DT instance init runs: RCC gates, the
 * SYSCFG selections and the pin muxing.  eas_board_init() then
 * reads as a plain checklist.
 */

static void board_console_init(void)
{
	/* USART1 on PA9/PA10 (AF7), routed to the onboard CH340
	 * USB-serial bridge through the P6 jumpers.  The GPIO driver
	 * leaves the RCC gates to the board, like the USART driver. */
	gpio_config(DT_GPIOA, 9u, GPIO_ALT(7), GPIO_PULL_NONE);
	gpio_config(DT_GPIOA, 10u, GPIO_ALT(7), GPIO_PULL_NONE);

	DT_USART1_INIT();
	uart_console_set(DT_CONSOLE);
	printk("\n[eastra] stm32f407zg-explorer boot\n");
	console_init(DT_CONSOLE);
}

#ifdef CONFIG_ETH_STM32

/** All pre-scheduler Ethernet hardware bring-up.
 *
 * RMII pin muxing -- the Explorer board maps the TX signals to
 * GPIOG (not the PB11/12/13 generic ST RMII map), AF11:
 *   PA1 REF_CLK  PA2 MDIO  PA7 CRS_DV
 *   PC1 MDC      PC4 RXD0  PC5 RXD1
 *   PG11 TX_EN   PG13 TXD0 PG14 TXD1
 *
 * The PHY reset line (YT8512C on PD3, active low, external 4.7K
 * pull-up + 100 nF) is configured and ASSERTED here: the PHY comes
 * out of the board power ramp in a wedged state more often than
 * not, so it is held cleanly in reset until main.c releases it
 * from thread context -- eas_board_init() predates the kernel
 * tick, where the only delay primitive would be an uncalibrated
 * busy-wait loop. */
static void board_eth_init(void)
{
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

	/* RMII pins (AF11). */
	gpio_config(DT_GPIOA, 1u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOA, 2u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOA, 7u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOG, 11u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOG, 13u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOG, 14u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 1u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 4u, GPIO_ALT(11), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 5u, GPIO_ALT(11), GPIO_PULL_NONE);

	/* Assert the PHY hard reset. */
	gpio_config(DT_GPIOD, 3u, GPIO_DIR_OUTPUT, GPIO_PULL_NONE);
	gpio_set(DT_GPIOD, 3u, false);
}

#endif /* CONFIG_ETH_STM32 */

#ifdef CONFIG_I2S_STM32

/** All audio bring-up: DMA1/SPI2 gates, pins, and the DT instance
 *  for the I2S2 controller.
 *
 * I2S2 audio pins to the ES8388 codec (ALIENTEK Explorer mapping):
 * LRCK PB12, SCLK PB13, SD PC3, MCLK PC6 -- all AF5; PC2 (AF6) is
 * the I2S2ext data pin (codec ADC -> MCU, used for recording). */
static void board_i2s_init(void)
{
	/* DMA1 (AHB1) carries the I2S streams, SPI2 (APB1) hosts
	 * the I2S2 block. */
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_DMA1);
	sys_set_bits(RCC_APB1ENR, RCC_APB1ENR_SPI2);

	gpio_config(DT_GPIOB, 12u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOB, 13u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 3u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 6u, GPIO_ALT(5), GPIO_PULL_NONE);
	gpio_config(DT_GPIOC, 2u, GPIO_ALT(6), GPIO_PULL_NONE);

	DT_I2S2_INIT();
}

#endif /* CONFIG_I2S_STM32 */

#ifdef CONFIG_FSMC_SRAM_STM32

/* FSMC pins for the external SRAM on NE3 -- the ALIENTEK Explorer
 * wiring, all AF12 (RM0090 AF12 table; matches the ALIENTEK
 * sram_init() list exactly):
 *   CS  PG10 (NE3), NOE PD4, NWE PD5
 *   A0..A5    PF0..PF5
 *   A6..A9    PF12..PF15
 *   A10..A15  PG0..PG5
 *   A16..A18  PD11..PD13
 *   NBL0/1    PE0/PE1    (byte lanes -- without these the SRAM
 *                         never latches anything)
 *   D0..D3    PD14, PD15, PD0, PD1
 *   D4..D12   PE7..PE15
 *   D13..D15  PD8..PD10 */
static const struct {
	const struct device *port;
	unsigned int pin;
} fsmc_pins[] = {
	/* control lines */
	{DT_GPIOG, 10u},
	{DT_GPIOD, 4u},
	{DT_GPIOD, 5u},
	/* A0..A5 */
	{DT_GPIOF, 0u},
	{DT_GPIOF, 1u},
	{DT_GPIOF, 2u},
	{DT_GPIOF, 3u},
	{DT_GPIOF, 4u},
	{DT_GPIOF, 5u},
	/* A6..A9 */
	{DT_GPIOF, 12u},
	{DT_GPIOF, 13u},
	{DT_GPIOF, 14u},
	{DT_GPIOF, 15u},
	/* A10..A15 */
	{DT_GPIOG, 0u},
	{DT_GPIOG, 1u},
	{DT_GPIOG, 2u},
	{DT_GPIOG, 3u},
	{DT_GPIOG, 4u},
	{DT_GPIOG, 5u},
	/* A16..A18 */
	{DT_GPIOD, 11u},
	{DT_GPIOD, 12u},
	{DT_GPIOD, 13u},
	/* NBL0/NBL1 */
	{DT_GPIOE, 0u},
	{DT_GPIOE, 1u},
	/* D0..D3 */
	{DT_GPIOD, 14u},
	{DT_GPIOD, 15u},
	{DT_GPIOD, 0u},
	{DT_GPIOD, 1u},
	/* D4..D12 */
	{DT_GPIOE, 7u},
	{DT_GPIOE, 8u},
	{DT_GPIOE, 9u},
	{DT_GPIOE, 10u},
	{DT_GPIOE, 11u},
	{DT_GPIOE, 12u},
	{DT_GPIOE, 13u},
	{DT_GPIOE, 14u},
	{DT_GPIOE, 15u},
	/* D13..D15 */
	{DT_GPIOD, 8u},
	{DT_GPIOD, 9u},
	{DT_GPIOD, 10u},
};

/** All pre-scheduler SRAM bring-up: FSMC gate, pins, DT init. */
static void board_sram_init(void)
{
	sys_set_bits(RCC_AHB3ENR, RCC_AHB3ENR_FSMC);

	for (unsigned int i = 0; i < sizeof(fsmc_pins) / sizeof(fsmc_pins[0]); i++)
		gpio_config(fsmc_pins[i].port, fsmc_pins[i].pin, GPIO_ALT(12), GPIO_PULL_UP);

	DT_SRAM1_INIT();
	/* The driver's init programs the FSMC bank timing, so the
	 * whole window is memory-mapped from here on (.ext_ram). */
}

#endif /* CONFIG_FSMC_SRAM_STM32 */

#ifdef CONFIG_ADC_STM32

/** ADC1: the board owes the block only its APB2 gate -- the analog
 *  pin (the RP1 potentiometer on PA5) and the converter are
 *  configured by the driver from the devicetree. */
static void board_adc_init(void)
{
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_ADC1);

	DT_ADC1_INIT();
}

#endif /* CONFIG_ADC_STM32 */

#ifdef CONFIG_DAC_STM32

/** DAC1: the board owes the block only its APB1 gate -- the output
 *  pin (the header's DAC1_OUT1 on PA4) and the channel are
 *  configured by the driver from the devicetree. */
static void board_dac_init(void)
{
	sys_set_bits(RCC_APB1ENR, RCC_APB1ENR_DAC);

	DT_DAC1_INIT();
}

#endif /* CONFIG_DAC_STM32 */

#ifdef CONFIG_TIMER_STM32

/** TIM2/TIM3/TIM14: the board owes the blocks only their APB1
 *  gates -- the PWM pin (PF9/LED0, TIM14_CH1), the WK_UP capture
 *  pin (PA0, TIM2_CH1) and the update interrupts are configured by
 *  the driver from the devicetree.  TIM9 (APB2) is the PWM DAC
 *  pin (PA3, TIM9_CH2). */
static void board_timer_init(void)
{
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_TIM9);
	sys_set_bits(RCC_APB1ENR, RCC_APB1ENR_TIM2 | RCC_APB1ENR_TIM3 | RCC_APB1ENR_TIM14);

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
 *  set_clock), so either can run at any time.  The native host
 *  also needs its APB2 gate (SDIOCLK itself is the 48 MHz PLLQ
 *  output the PLL bring-up produces). */
static void board_sdio_init(void)
{
#ifdef CONFIG_SDIO_STM32
	sys_set_bits(RCC_APB2ENR, RCC_APB2ENR_SDIO);
	DT_ALIAS_SDCARD1_INIT();
#endif
#ifdef CONFIG_SD_SPI
	DT_ALIAS_SDCARD0_INIT();
#endif
}

#endif /* CONFIG_SD_SPI || CONFIG_SDIO_STM32 */

#ifdef CONFIG_DMA_STM32

/** DMA controllers: AHB1 gates plus the DT instances (the audio
 *  path gates DMA1 again under CONFIG_I2S_STM32 -- set_bits is
 *  idempotent).  Stream IRQs are attached by the driver. */
static void board_dma_init(void)
{
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_DMA1);
	sys_set_bits(RCC_AHB1ENR, RCC_AHB1ENR_DMA2);

	DT_DMA1_INIT();
	DT_DMA2_INIT();
}

#endif /* CONFIG_DMA_STM32 */

void eas_board_init(void)
{
	clock_init();

	board_console_init();

#ifdef CONFIG_ETH_STM32
	board_eth_init();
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
