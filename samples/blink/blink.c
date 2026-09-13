/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief LED blink sample
 *
 * Registers the 'blink' shell command: 'blink on' starts a
 * background thread alternating the board user LEDs every
 * CONFIG_SAMPLE_BLINK_PERIOD_MS milliseconds, 'blink off' stops it
 * and leaves the LEDs dark.  The LEDs are driven straight through
 * the generic GPIO API on the board-defined pins (board.h); the
 * thread is created once on first use and then parks itself while
 * disabled (suspend/resume are not implemented yet).
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <eas/config.h>

#include <eas/drivers/gpio.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>

#include "board.h"

#define EAS_BLINK_PRIORITY 10

/* Explorer LEDs are active low: the lit level drives the pin low. */
#define BLINK_LEVEL_LIT  false
#define BLINK_LEVEL_DARK true

static struct eas_thread blink_thread;
static char blink_stack[CONFIG_SAMPLE_BLINK_STACK_SIZE];

static bool blink_created;
static volatile bool blink_enabled;

/* Light @p lit_led (0/1), or neither when it matches no LED. */
static void blink_leds(unsigned lit_led)
{
	gpio_set(BOARD_LED_GPIO_DEV, BOARD_LED_0_PIN,
		 lit_led == 0u ? BLINK_LEVEL_LIT : BLINK_LEVEL_DARK);
	gpio_set(BOARD_LED_GPIO_DEV, BOARD_LED_1_PIN,
		 lit_led == 1u ? BLINK_LEVEL_LIT : BLINK_LEVEL_DARK);
}

static void blink_entry(void *arg)
{
	unsigned lit_led = 0;

	(void)arg;

	for (;;) {
		if (blink_enabled) {
			/* One LED lit at a time, trading places each period. */
			blink_leds(lit_led);
			lit_led ^= 1u;
		} else {
			/* Parked: keep both LEDs dark. */
			blink_leds(2u);
		}

		eas_thread_sleep(CONFIG_SAMPLE_BLINK_PERIOD_MS);
	}
}

static void blink_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;

	if (argc != 2) {
		printk("usage: blink <on|off>\n");
		return;
	}

	if (strcmp(argv[1], "on") == 0) {
		if (!blink_created) {
			blink_created = true;

			/* One-time pin bring-up: push-pull outputs, no
			 * pull.  The RCC gate already runs from the
			 * board bring-up. */
			gpio_config(BOARD_LED_GPIO_DEV, BOARD_LED_0_PIN, GPIO_DIR_OUTPUT,
				    GPIO_PULL_NONE);
			gpio_config(BOARD_LED_GPIO_DEV, BOARD_LED_1_PIN, GPIO_DIR_OUTPUT,
				    GPIO_PULL_NONE);

			eas_thread_create(&blink_thread, "blink", EAS_BLINK_PRIORITY, blink_stack,
					  sizeof(blink_stack), blink_entry, NULL);
		}
		blink_enabled = true;
		printk("blink: on\n");
	} else if (strcmp(argv[1], "off") == 0) {
		blink_enabled = false;
		printk("blink: off\n");
	} else {
		printk("usage: blink <on|off>\n");
	}
}

EAS_SHELL_CMD_ADD(blink, blink_cmd, "blink <on|off>: LED blink sample");
