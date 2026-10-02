/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Devicetree pin groups (pinctrl)
 *
 * A pin group is the DT description of every pad one peripheral
 * needs muxed: a "st,stm32-pinctrl" node with one child per signal
 * (bank/pin, with af or analog plus optional pull and speed),
 * rendered by drivers/pinctrl/pinctrl_stm32.dt.jinja2 into a const
 * @c struct pinctrl_group; the group name documents which
 * peripheral it feeds.  The board's earliest bring-up applies every group at
 * once (pinctrl_apply_all(), the AUTOSAR Port_Init shape), so
 * most drivers are pin-blind and carry no pin data at all -- the
 * pull/speed policy lives in the board description where it
 * belongs.  A peripheral whose pads have a lifecycle beyond boot
 * (ordering contracts, pads shared at runtime) marks itself with
 * pinctrl-0 = <&label>: its driver re-applies that group through
 * pinctrl_apply() -- the Port_SetPinMode role.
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
#define PINCTRL_SPEED_KEEP 0u

/** One signal pad from a DT pin-group child. */
struct pinctrl_pin {
	const struct device *bank; /**< GPIO bank device                     */
	uint8_t pin;               /**< Pin number                           */
	uint8_t af;                /**< Alternate function (0..15; unused
				    *   when analog is set)                */
	uint8_t pull;              /**< Pull: 0 none, 1 up, 2 down (the
				    *   enum gpio_pull encoding)           */
	uint8_t speed;             /**< PINCTRL_SPEED_KEEP (0, the field
				    *   default) keeps the reset slew rate;
				    *   otherwise one above the enum
				    *   gpio_speed value (LOW=1..VHIGH=4)  */
	uint8_t analog;            /**< 1: switch the pad to analog mode
				    *   (ADC/DAC) instead of an af          */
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

/**
 * @brief Apply every generated pin group, once.
 *
 * The AUTOSAR Port_Init shape: the board calls this in its
 * earliest bring-up (before dt_init_early()), one deterministic
 * pass muxing every pad the board description claims -- devices
 * then init with their pins already set and their drivers stay
 * pin-blind.  Defined by the enabled backend's generated group
 * set; a board without pin groups has neither caller nor
 * definition.  Drivers that own pin timing (ethernet RMII
 * ordering) or share pads at runtime (the SD-slot hosts) keep
 * re-applying their own groups -- that is pinctrl_apply()'s job,
 * the Port_SetPinMode role.
 *
 * @return 0 on success, else the first failing group's errno.
 */
int pinctrl_apply_all(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_PINCTRL_H */
