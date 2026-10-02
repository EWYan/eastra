/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 pin muxing for devicetree pin children
 *
 * Drivers whose DT nodes carry pin children (bank/pin/af tuples, one
 * per signal) used to each keep a private copy of the same
 * @c {bank, pin, af} struct and the same gpio_config() loop.  This
 * header is that copy, once: the DT templates render the tuples into
 * @c struct stm32_mux_pin arrays and the drivers mux them through
 * stm32_pins_mux() at init (or stm32_pin_mux() for single
 * re-assertions, e.g. a timer group retaking its pin).
 *
 * Validation fails loudly: a NULL bank or an af above 15 returns
 * @c -EINVAL before any register is touched, and the gpio_config()
 * result is propagated -- a bad DT pin no longer dies silently.
 *
 * The pin speed stays at the controller reset default; fast signals
 * (RMII REF_CLK, FSMC) may bump it with gpio_set_speed() after
 * muxing.
 *
 * Wide-AF controllers only (the STM32 F4/L4 families); the BCM2711
 * passes its raw GPFSEL values straight to gpio_config().
 */

#ifndef EAS_DRIVERS_STM32_MUX_H
#define EAS_DRIVERS_STM32_MUX_H

#include <errno.h>

#include <eas/device.h>
#include <eas/drivers/gpio.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One muxed signal pin (DT child: bank/pin[/af]). */
struct stm32_mux_pin {
	const struct device *bank; /**< GPIO bank device            */
	uint8_t pin;               /**< Pin number                  */
	uint8_t af;                /**< Alternate function (0..15)  */
};

/**
 * @brief Mux one pin to an alternate function.
 *
 * @param bank GPIO bank device (a DT_GPIO* macro), may not be NULL.
 * @param pin  Pin number within the bank.
 * @param af   Alternate function number, 0..15.
 * @param pull Pull resistor selection.
 *
 * @return 0 on success, @c -EINVAL on a NULL bank or an out-of-range
 *         af, else the gpio_config() errno.
 */
static inline int stm32_pin_mux(const struct device *bank, unsigned int pin, unsigned int af,
				enum gpio_pull pull)
{
	if (bank == NULL || af > 15u)
		return -EINVAL;
	return gpio_config(bank, pin, GPIO_ALT(af), pull);
}

/**
 * @brief Mux an array of DT pin children to alternate function.
 *
 * Stops at the first failing pin and propagates its errno, so device
 * init hooks can surface DT typos instead of silently floating them.
 *
 * @param pins     Pin array (may be NULL when @p num_pins is 0: the
 *                 board muxes the pins itself).
 * @param num_pins Array length.
 * @param pull     Pull resistor applied to every pin.
 *
 * @return 0 on success, @c -EINVAL on a NULL array or a bad entry,
 *         else the failing pin's gpio_config() errno.
 */
static inline int stm32_pins_mux(const struct stm32_mux_pin *pins, uint8_t num_pins,
				 enum gpio_pull pull)
{
	if (pins == NULL && num_pins != 0u)
		return -EINVAL;

	for (unsigned int i = 0; i < num_pins; i++) {
		int rc = stm32_pin_mux(pins[i].bank, pins[i].pin, pins[i].af, pull);

		if (rc != 0)
			return rc;
	}
	return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_STM32_MUX_H */
