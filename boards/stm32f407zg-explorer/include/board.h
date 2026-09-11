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

/** Heap region: from the end of the kernel image to the top of RAM
 *  (linker script symbols). */
extern char __heap_start__[];
extern char __heap_end__[];

/*
 * User LEDs (active low, PF9/PF10; see boards/stm32f407zg-explorer
 * system.c for the pin bring-up).
 */
#define BOARD_LED_0 0u
#define BOARD_LED_1 1u

/**
 * @brief Drive one of the user LEDs.
 *
 * @param led BOARD_LED_0 or BOARD_LED_1.
 * @param on  1 lit, 0 dark.
 */
void board_led_set(unsigned led, int on);

#endif /* EAS_BOARD_STM32F407ZG_EXPLORER_BOARD_H */
