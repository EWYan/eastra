/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Devicetree pin groups (pinctrl)
 *
 * A pin group is the DT description of every pad one peripheral
 * needs muxed: a "st,stm32-pinctrl" node with one child per signal
 * (bank/pin/af, plus optional pull and speed), rendered by
 * drivers/pinctrl/pinctrl_stm32.dt.jinja2 into a const @c struct
 * pinctrl_group referenced through its DT label (usart1_pins ->
 * DT_USART1_PINS).  The peripheral claims its group with
 * @c pinctrl-0 = <&usart1_pins> and its driver applies it at init
 * via pinctrl_apply() -- drivers stop carrying pin tables of their
 * own, and the pull/speed policy moves from driver code into the
 * board description where it belongs.
 *
 * The generator fails the build (#error in the rendered file) when
 * two groups claim the same (bank, pin) pair: overlaps are
 * board.dts bugs, and finding them at build time beats finding them
 * with a scope.  Runtime-only pin sharers (bit-banged drivers
 * driving plain GPIO, timer groups re-taking their pin with a
 * different pull) keep their own configuration and do not join
 * groups.
 *
 * Group children default their af, pull and speed from group-level
 * properties -- the FSMC group covers its forty pins with
 * @c af = <12>; pull = <1>; -- and an unlisted speed leaves the pin
 * at the controller reset slew rate.
 *
 * Wide-AF controllers only (STM32 F4/L4): the af number feeds
 * GPIO_ALT(n) in the implementation.  Other controller families
 * pass their raw function selects straight to gpio_config().
 *
 * Layering (deliberate, keep it): this header is the interface --
 * the pin data model and the two entry points -- and depends on
 * nothing but @c struct device.  Backends live next to their DT
 * bindings under drivers/pinctrl/: the STM32 one (pinctrl_stm32.c)
 * rides the gpio driver API for the register writes, so every
 * STM32 mux path funnels through gpio_config(), the single choke
 * point where validation and the CONFIG_GPIO_STM32_CLAIM_CHECK
 * overlap detection live.  A family whose pin control does not
 * ride a gpio driver ships a different backend (and, if needed, a
 * different pin encoding) beside its own binding.
 */

#ifndef EAS_DRIVERS_PINCTRL_H
#define EAS_DRIVERS_PINCTRL_H

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Speed value that leaves the pin at the controller reset slew rate. */
#define PINCTRL_SPEED_KEEP 0xFFu

/** One signal pad from a DT pin-group child. */
struct pinctrl_pin {
	const struct device *bank; /**< GPIO bank device                     */
	uint8_t pin;               /**< Pin number                           */
	uint8_t af;                /**< Alternate function (0..15)           */
	uint8_t pull;              /**< Pull: 0 none, 1 up, 2 down (the
				    *   enum gpio_pull encoding)           */
	uint8_t speed;             /**< 0..3: the enum gpio_speed encoding,
				    *   or PINCTRL_SPEED_KEEP              */
};

/** One DT pin group ("st,stm32-pinctrl" node); DT-generated. */
struct pinctrl_group {
	const struct pinctrl_pin *pins; /**< The group's pins */
	uint8_t num_pins;               /**< Their count     */
};

/**
 * @brief Apply a pin group: mux every pin to its af with its pull,
 * and set the slew rate where the group asks for one.
 *
 * @param group The peripheral's DT pin group (pinctrl-0), or NULL
 *              when it has none -- the board muxes the pins itself
 *              and this is a no-op.
 *
 * @return 0 on success, @c -EINVAL on a bad entry (NULL bank, af
 *         above 15), else the failing pin's gpio_config() errno.
 */
int pinctrl_apply(const struct pinctrl_group *group);

/**
 * @brief Mux one pin to an alternate function, ad hoc.
 *
 * The escape hatch for what stays outside a group: runtime
 * re-assertions re-timing a single pin with a different pull (timer
 * capture/count groups retaking their channel pin).  Everything
 * static belongs in a pin group and pinctrl_apply() instead.
 *
 * @param bank GPIO bank device (a DT_GPIO* macro), may not be NULL.
 * @param pin  Pin number within the bank.
 * @param af   Alternate function number, 0..15.
 * @param pull Pull per the enum gpio_pull encoding (0/1/2).
 *
 * @return 0 on success, @c -EINVAL on a NULL bank or an out-of-range
 *         af, else the gpio_config() errno.
 */
int pinctrl_pin_mux(const struct device *bank, unsigned int pin, unsigned int af,
		    unsigned int pull);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_PINCTRL_H */
