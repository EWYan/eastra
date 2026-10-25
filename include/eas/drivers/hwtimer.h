/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Hardware timer driver API
 *
 * One device class for a general-purpose hardware timer, with the
 * capability groups the STM32 families teach (the ALIENTEK
 * basic / general / advanced timer experiments, one each):
 *
 *   - counting: run the counter free-running and get an interrupt
 *     every @p period_us microseconds (the basic-timer heartbeat,
 *     experiment 8/9-1).  The driver picks the prescaler and reload value.
 *   - PWM output: drive a wired channel at a raw tick period and
 *     pulse width (experiment 9-2); @ref timer_pwm_set_hz does the math
 *     from a frequency and a duty percentage.  Requires the
 *     channel in the devicetree.
 *   - input capture: measure external pulses -- the high level
 *     and the period per cycle, single-channel with ISR-side
 *     polarity flip (experiment 9-3), on the wired channel-1 pin.
 *     Requires channel 1 in the devicetree.
 *   - pulse counting: clock the counter from the channel-1 pin
 *     (external clock mode) and read the running count (experiment 9-4).
 *     Requires channel 1 in the devicetree.
 *
 * The groups share the counter: one prescaler, one reload
 * register, one update interrupt.  The prescaler is common, so
 * arming a period re-times any PWM output as well (the PWM group
 * runs the prescaler at zero, so its ticks are input-clock
 * ticks).  Capture and counting own the whole counter exclusively
 * (the wrappers return @c -EBUSY while one of them is active).
 * Callbacks run in interrupt context -- keep them short.
 *
 * (Zephyr splits this hardware into counter and pwm device classes;
 * this kernel's device model exposes a single api table per device,
 * so the groups live in one ops table with optional hooks.  The
 * standalone PWM class contract for non-timer PWM sources lives in
 * <eas/drivers/pwm.h>.)
 */

#ifndef EAS_DRIVERS_HWTIMER_H
#define EAS_DRIVERS_HWTIMER_H

#include <errno.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Update-interval callback: runs in interrupt context on every
 *  counter overflow (the basic-timer heartbeat). */
typedef void (*timer_callback_t)(const struct device *dev, void *user);

/** Measured external pulse: one full period and its high level,
 *  in timer input-clock ticks (divide by @ref timer_freq_get for
 *  seconds). */
struct timer_capture {
	uint32_t period; /**< Ticks between two rising edges. */
	uint32_t high;   /**< Ticks the input stayed high.    */
};

/** Capture-measurement callback (interrupt context). */
typedef void (*timer_capture_cb_t)(const struct device *dev, const struct timer_capture *cap,
				   void *user);

/** Driver ops table.  Hooks may be NULL when the instance (or
 *  driver) lacks a capability; the wrappers return @c -ENOSYS. */
struct timer_driver_ops {
	/** @brief Arm the counter to overflow every @p period_us
	 *         microseconds and start it (the driver picks the
	 *         prescaler and reload). */
	int (*start)(const struct device *dev, uint32_t period_us);

	/** @brief Stop the counter and mask the update interrupt. */
	int (*stop)(const struct device *dev);

	/** @brief Live counter value (raw ticks at the prescaled
	 *         clock rate). */
	uint32_t (*count_get)(const struct device *dev);

	/** @brief Register the update-interval callback. */
	int (*callback_set)(const struct device *dev, timer_callback_t cb, void *user);

	/** @brief Timer input clock in Hz: the rate the capture
	 *         ticks tick at, and the top rate one prescaled
	 *         counter tick can reach (the Zephyr
	 *         counter_get_frequency() analog). */
	uint32_t (*freq_get)(const struct device *dev);

	/** @brief Clock the counter from the wired channel-1 pin
	 *         (external clock mode, one count per rising edge)
	 *         and run it from zero; read it back with @ref
	 *         count_get. */
	int (*count_start)(const struct device *dev);

	/** @brief Stop pulse counting. */
	int (*count_stop)(const struct device *dev);

	/** @brief Zero the counter (counting may keep running). */
	int (*count_reset)(const struct device *dev);

	/** @brief Drive @p channel with a square wave: @p pulse
	 *         active ticks of every @p period ticks (both in
	 *         input-clock ticks; the PWM group runs the shared
	 *         prescaler at zero, and period applies to the
	 *         whole timer). */
	int (*pwm_set)(const struct device *dev, uint8_t channel, uint32_t period, uint32_t pulse);

	/** @brief Start measuring external pulses on the wired
	 *         channel-1 pin; each measured period + high level
	 *         arrives through @p cb (interrupt context). */
	int (*capture_start)(const struct device *dev, timer_capture_cb_t cb, void *user);

	/** @brief Stop capture measurements. */
	int (*capture_stop)(const struct device *dev);
};

/** Fetch the timer ops table attached to a device (NULL-safe). */
static inline const struct timer_driver_ops *timer_ops(const struct device *dev)
{
	return dev ? (const struct timer_driver_ops *)dev->api : NULL;
}

/** @brief Arm the counter to overflow every @p period_us and run. */
static inline int timer_start(const struct device *dev, uint32_t period_us)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->start == NULL)
		return -ENOSYS;
	return ops->start(dev, period_us);
}

/** @brief Stop the counter. */
static inline int timer_stop(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->stop == NULL)
		return -ENOSYS;
	return ops->stop(dev);
}

/** @brief Live counter value (raw ticks). */
static inline uint32_t timer_count_get(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->count_get == NULL)
		return 0;
	return ops->count_get(dev);
}

/** @brief Register the update-interval callback. */
static inline int timer_callback_set(const struct device *dev, timer_callback_t cb, void *user)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->callback_set == NULL)
		return -ENOSYS;
	return ops->callback_set(dev, cb, user);
}

/** @brief Timer input clock in Hz (0 when unavailable). */
static inline uint32_t timer_freq_get(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->freq_get == NULL)
		return 0;
	return ops->freq_get(dev);
}

/** @brief Clock the counter from the channel-1 pin and run it
 *         from zero (one count per rising edge). */
static inline int timer_count_start(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->count_start == NULL)
		return -ENOSYS;
	return ops->count_start(dev);
}

/** @brief Stop pulse counting. */
static inline int timer_count_stop(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->count_stop == NULL)
		return -ENOSYS;
	return ops->count_stop(dev);
}

/** @brief Zero the counter (counting may keep running). */
static inline int timer_count_reset(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->count_reset == NULL)
		return -ENOSYS;
	return ops->count_reset(dev);
}

/** @brief Drive @p channel with a square wave of @p period ticks,
 *         @p pulse of them active (both input-clock ticks). */
static inline int timer_pwm_set(const struct device *dev, uint8_t channel, uint32_t period,
				uint32_t pulse)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->pwm_set == NULL)
		return -ENOSYS;
	return ops->pwm_set(dev, channel, period, pulse);
}

/** @brief Drive @p channel at @p freq_hz with @p duty_pct percent
 *         duty: @ref timer_pwm_set with the period and pulse
 *         computed from @ref timer_freq_get.  A frequency whose
 *         period cannot fit the counter reload (or exceeds the
 *         input clock) fails in the driver with -EINVAL. */
static inline int timer_pwm_set_hz(const struct device *dev, uint8_t channel, uint32_t freq_hz,
				   uint8_t duty_pct)
{
	uint32_t clock = timer_freq_get(dev);

	if (clock == 0u || freq_hz == 0u || duty_pct > 100u)
		return -EINVAL;

	uint32_t period = clock / freq_hz;

	return timer_pwm_set(dev, channel, period, (uint32_t)((uint64_t)period * duty_pct / 100u));
}

/** @brief Start measuring external pulses. */
static inline int timer_capture_start(const struct device *dev, timer_capture_cb_t cb, void *user)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->capture_start == NULL)
		return -ENOSYS;
	return ops->capture_start(dev, cb, user);
}

/** @brief Stop capture measurements. */
static inline int timer_capture_stop(const struct device *dev)
{
	const struct timer_driver_ops *ops = timer_ops(dev);

	if (ops == NULL || ops->capture_stop == NULL)
		return -ENOSYS;
	return ops->capture_stop(dev);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_HWTIMER_H */
