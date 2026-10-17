/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Generic input event subsystem
 *
 * A tiny event bus for human-input devices (buttons, keypads, ...),
 * modeled after Zephyr's input subsystem but scaled down to the
 * kernel primitives this RTOS has (tick timers, static listener
 * slots):
 *
 *   - Input drivers (e.g. the gpio-keys one) sample the hardware,
 *     debounce it, and report state changes with input_report().
 *   - Consumers register a listener with input_listener_register()
 *     and receive every event as a synchronous callback in the
 *     reporting driver's context -- with gpio-keys that is the
 *     kernel workqueue thread (listeners may block, though that
 *     delays every other queued work).
 *
 * Events are plain (device, code, value) triples.  A button driver
 * reports one event per state change: @p value 1 on press, 0 on
 * release, @p code being the driver's per-button index.
 */

#ifndef EAS_INPUT_H
#define EAS_INPUT_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Input event types (@c input_event.type). */
#define INPUT_EV_KEY 1u /**< Key / button: value 1 = pressed, 0 = released. */
#define INPUT_EV_ABS 3u /**< Absolute axis (Linux-style): value is the position. */

/** Event codes for INPUT_EV_ABS (coordinates in display pixels). */
#define INPUT_ABS_X 0u
#define INPUT_ABS_Y 1u

/** INPUT_EV_KEY code: touchpad / touchscreen contact (1 = touching). */
#define INPUT_BTN_TOUCH 0x100u

/** One input event. */
struct input_event {
	/** Device that generated the event (never NULL for built-ins). */
	const struct device *dev;
	/** Event type (INPUT_EV_*). */
	uint8_t type;
	/** Per-driver event code (button index for gpio-keys, INPUT_ABS_*
	 * for axes). */
	uint16_t code;
	/** Event value: 1/0 for keys, the axis position for INPUT_EV_ABS
	 * (needs more than the +/-1 a button carries, hence int16_t). */
	int16_t value;
};

/** Listener callback: runs synchronously in the reporting
 *  driver's context (gpio-keys: the kernel workqueue thread). */
typedef void (*input_listener_fn)(const struct input_event *evt, void *user_data);

/** One registered listener (bounded by CONFIG_INPUT_MAX_LISTENERS). */
struct input_listener {
	input_listener_fn fn;
	void *user_data;
};

/**
 * Driver ops table for input devices.  The generic wrapper starts
 * the driver's own polling/debounce timer; there is no I/O through
 * this table beyond enabling.
 */
struct input_driver_ops {
	/** @brief Start the device's scan/debounce timer. */
	int (*enable)(const struct device *dev);
};

/** Fetch the input ops table attached to a device (NULL-safe). */
static inline const struct input_driver_ops *input_ops(const struct device *dev)
{
	return dev ? (const struct input_driver_ops *)dev->api : NULL;
}

/**
 * @brief Report one input event to every registered listener.
 *
 * Called by input drivers; listeners run synchronously in the
 * caller's context.  With gpio-keys that is the kernel workqueue
 * thread, so listeners may block -- but blocking delays every
 * other queued work.
 *
 * @return The number of listeners notified, or -ENOSYS if the input
 *         subsystem is not linked in.
 */
int input_report(const struct device *dev, uint8_t type, uint16_t code, int16_t value);

/**
 * @brief Register an event listener.
 *
 * @return 0, or -ENOSPC when all listener slots are taken.
 */
int input_listener_register(input_listener_fn fn, void *user_data);

/**
 * @brief Remove a previously registered listener.
 *
 * Drops the first slot matching both @p fn and @p user_data.
 *
 * @return 0, or -ENOENT when no matching listener is registered.
 */
int input_listener_unregister(input_listener_fn fn, void *user_data);

/** @brief Start an input device's scan/debounce timer. */
static inline int input_enable(const struct device *dev)
{
	const struct input_driver_ops *ops = input_ops(dev);

	if (ops == NULL || ops->enable == NULL)
		return -ENOSYS;
	return ops->enable(dev);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_INPUT_H */
