/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief GPIO keys (push buttons) input driver
 *
 * Polling gpio-keys driver modeled after Zephyr's input_gpio_keys,
 * scaled down to this kernel's primitives: a periodic eas_timer
 * samples every configured pin every CONFIG_INPUT_POLL_MS ticks.
 * A sampled level that differs from the debounced one enters a
 * pending state; the next poll re-reads the pin and only a matching
 * second sample is reported -- two consecutive agrees = stable, so
 * every bounce shorter than one poll interval is filtered and the
 * reported level is always a confirmed steady state.
 *
 * Buttons are described in the device tree as one gpio-keys instance
 * with per-button child nodes (see gpio_keys.dt.jinja2); the driver
 * is hardware-independent -- it only speaks the generic gpio_* API.
 */

#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/gpio.h>
#include <eas/input.h>
#include <eas/timer.h>
#include <stddef.h>
#include <stdint.h>

#include "gpio_keys_prv.h"

static inline const struct gpio_keys_config *cfg_of(const struct device *dev)
{
	return (const struct gpio_keys_config *)dev->config;
}

/** Runtime state: one self-rearming timer for the instance and
 *  per-button debounce state. */
struct gpio_keys_data {
	struct eas_timer timer;
	/** Confirmed (debounced, normalized) level: 0 or 1. */
	int8_t level[CONFIG_GPIO_KEYS_MAX_BUTTONS];
	/** Raw level sampled at the previous poll: 0/1, or -1 when
	 *  the previous sample agreed with @c level (no pending
	 *  change).  A sample differing from @c level parks its
	 *  value here; the NEXT poll confirms or rejects it. */
	int8_t pending[CONFIG_GPIO_KEYS_MAX_BUTTONS];
};

/** Sample one button and normalize for polarity.  @return 0/1, or
 *  -1 on a read error. */
static int gpio_keys_sample(const struct gpio_keys_button *b)
{
	int level = gpio_get(b->port, b->pin);

	if (level < 0)
		return -1;
	return b->active_low ? !level : level;
}

/** One poll over all buttons: sample, debounce, report confirmed
 *  changes.  Runs in the kernel timer (interrupt) context.  The
 *  timer is one-shot: this callback re-arms itself at the end
 *  (remove before the callback runs, re-insert on re-arm -- the
 *  standard wdog pattern, safe because ktimer_process re-reads the
 *  list head every iteration). */
static void gpio_keys_scan(void *arg)
{
	const struct device *dev = arg;
	const struct gpio_keys_config *cfg = cfg_of(dev);
	struct gpio_keys_data *data = dev->data;

	for (unsigned int i = 0; i < cfg->num_buttons; i++) {
		int level = gpio_keys_sample(&cfg->buttons[i]);

		if (level < 0)
			continue;

		if (level == data->level[i]) {
			/* Agrees with the debounced level: any pending
			 * observation was a bounce. */
			data->pending[i] = -1;
			continue;
		}

		if (level == data->pending[i]) {
			/* Same raw level as last poll: two consecutive
			 * samples agree -- the change is real. */
			data->level[i] = (int8_t)level;
			data->pending[i] = -1;
			input_report(dev, INPUT_EV_KEY, (uint16_t)i, (int8_t)level);
			continue;
		}

		/* First divergent sample: park it, wait one poll for
		 * confirmation. */
		data->pending[i] = (int8_t)level;
	}

	/* Re-arm: eas_timer is one-shot. */
	eas_timer_start(&data->timer, CONFIG_INPUT_POLL_MS);
}

static int gpio_keys_enable(const struct device *dev)
{
	struct gpio_keys_data *data = dev->data;

	eas_timer_start(&data->timer, CONFIG_INPUT_POLL_MS);
	return 0;
}

int gpio_keys_device_init(const struct device *dev)
{
	const struct gpio_keys_config *cfg = cfg_of(dev);
	struct gpio_keys_data *data = dev->data;

	if (dev == NULL || cfg == NULL || cfg->num_buttons == 0 ||
	    cfg->num_buttons > CONFIG_GPIO_KEYS_MAX_BUTTONS)
		return -1;

	if (((struct device *)dev)->state == EAS_DEVICE_STATE_READY)
		return 0;

	for (unsigned int i = 0; i < cfg->num_buttons; i++) {
		/* Button pins: GPIO input with the wiring's pull
		 * (active-low buttons need the pull-up). */
		const struct gpio_keys_button *b = &cfg->buttons[i];

		gpio_config(b->port, b->pin, GPIO_DIR_INPUT,
			    b->active_low ? GPIO_PULL_UP : GPIO_PULL_DOWN);

		int level = gpio_keys_sample(b);

		if (level < 0)
			return -1;
		data->level[i] = (int8_t)level;
		data->pending[i] = -1;
	}

	eas_timer_init(&data->timer, gpio_keys_scan, (void *)dev);
	((struct device *)dev)->state = EAS_DEVICE_STATE_READY;
	return 0;
}

const struct input_driver_ops gpio_keys_driver_ops = {
	.enable = gpio_keys_enable,
};
