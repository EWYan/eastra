/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ALIENTEK Explorer STM32F407ZGT6 board configuration
 */

#ifndef EAS_BOARD_STM32F407ZG_EXPLORER_BOARD_H
#define EAS_BOARD_STM32F407ZG_EXPLORER_BOARD_H

#include <eas/config.h>
#include <generated/dt_devices.h>

/** Heap region: from the end of the kernel image to the top of RAM
 *  (linker script symbols). */
extern char __heap_start__[];
extern char __heap_end__[];

/*
 * User LEDs (active low, PF9/PF10 on the GPIOF bank).  Driven
 * through the generic GPIO API; the RCC clock gate lives in
 * system.c (board_rcc_init()).
 */
#define BOARD_LED_GPIO_DEV DT_GPIOF
#define BOARD_LED_0_PIN    9u
#define BOARD_LED_1_PIN    10u

#ifdef CONFIG_ETH_STM32
/*
 * Ethernet PHY (YT8512C) hard-reset line on PD3, active low.
 * eas_board_init() only configures the pin and HOLDS the PHY in
 * reset; board_eth_phy_release() must be called from thread
 * context (main_entry) to run the release timing through the
 * kernel tick -- eas_board_init() runs before the scheduler, where
 * eas_thread_sleep() is unavailable.
 */
void board_eth_phy_hold_reset(void);
void board_eth_phy_release(void);
#endif

#endif /* EAS_BOARD_STM32F407ZG_EXPLORER_BOARD_H */
