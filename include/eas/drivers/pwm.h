/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief PWM output device API
 *
 * One device class for pulse-width modulation outputs, following
 * the Zephyr split: the class boundary follows the consumer
 * (LED dimming, buzzers, servos), not the peripheral implementing
 * it.  The unit is hertz and duty percent, not raw ticks: callers
 * name the waveform they want and the driver picks prescaler,
 * reload and whatever else its hardware needs.
 *
 *   pwm_set(dev, 1, 2000, 50)            2 kHz, 50 % duty
 *
 * Nothing implements this class yet: the timer-backed PWM of the
 * STM32 boards rides the hwtimer class instead
 * (<eas/drivers/hwtimer.h>, the pwm group of the timer API -- one
 * ops table per device, shared prescaler and reload).  This
 * header is the standalone contract for PWM sources that are not
 * hardware timers (dedicated PWM controllers, I2C expanders);
 * a driver for one implements @c pwm_driver_ops on its own
 * device, with no timer in sight.
 */

#ifndef EAS_DRIVERS_PWM_H
#define EAS_DRIVERS_PWM_H

#include <errno.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Driver ops table.  Hooks may be NULL when the instance (or
 *  driver) lacks a capability; the wrappers return @c -ENOSYS. */
struct pwm_driver_ops {
	/** @brief Drive @p channel at @p freq_hz with @p duty_pct
	 *         percent of the period active.  The driver picks
	 *         prescaler and reload (the closest frequency at or
	 *         below the request wins); the output starts
	 *         immediately. */
	int (*set)(const struct device *dev, uint8_t channel, uint32_t freq_hz, uint8_t duty_pct);
};

/** Fetch the PWM ops table attached to a device (NULL-safe). */
static inline const struct pwm_driver_ops *pwm_ops(const struct device *dev)
{
	return dev ? (const struct pwm_driver_ops *)dev->api : NULL;
}

/** @brief Drive @p channel at @p freq_hz, @p duty_pct % active.
 *         @p duty_pct is clamped to 0..100 by validation, not by
 *         wrapping. */
static inline int pwm_set(const struct device *dev, uint8_t channel, uint32_t freq_hz,
			  uint8_t duty_pct)
{
	const struct pwm_driver_ops *ops = pwm_ops(dev);

	if (ops == NULL || ops->set == NULL)
		return -ENOSYS;
	return ops->set(dev, channel, freq_hz, duty_pct);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_PWM_H */
