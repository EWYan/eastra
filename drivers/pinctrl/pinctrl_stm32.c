/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 pin-group backend over the gpio driver API
 *
 * The STM32 half of the pinctrl layer; the interface and pin data
 * model are @c <eas/drivers/pinctrl.h>.  STM32 pin control lives in
 * the gpio port registers, so this backend applies groups through
 * gpio_config() / gpio_set_speed() -- one mechanism, and the choke
 * point where validation and the CONFIG_GPIO_STM32_CLAIM_CHECK
 * overlap detection live.  A family whose pin control does not
 * ride a gpio driver ships its own backend file instead.
 */

#include <errno.h>

#include <eas/device.h>
#include <eas/drivers/gpio.h>
#include <eas/drivers/pinctrl.h>

int pinctrl_apply(const struct pinctrl_group *group)
{
	if (group == NULL)
		return 0;

	for (unsigned int i = 0; i < group->num_pins; i++) {
		const struct pinctrl_pin *p = &group->pins[i];

		if (p->bank == NULL)
			return -EINVAL;
		int rc;

		if (p->analog) {
			/* ADC/DAC pad: the digital transceiver
			 * disconnects entirely; af and speed do not
			 * apply. */
			rc = gpio_config(p->bank, p->pin, GPIO_DIR_ANALOG, (enum gpio_pull)p->pull);
			if (rc != 0)
				return rc;
			continue;
		}
		if (p->af > 15u)
			return -EINVAL;
		rc = gpio_config(p->bank, p->pin, GPIO_ALT(p->af), (enum gpio_pull)p->pull);

		if (rc != 0)
			return rc;
		if (p->speed == PINCTRL_SPEED_KEEP)
			continue;
		rc = gpio_set_speed(p->bank, p->pin, (enum gpio_speed)(p->speed - 1u));
		if (rc != 0 && rc != -ENOSYS)
			return rc;
	}
	return 0;
}

int pinctrl_pin_mux(const struct device *bank, unsigned int pin, unsigned int af, unsigned int pull)
{
	if (bank == NULL || af > 15u)
		return -EINVAL;
	return gpio_config(bank, pin, GPIO_ALT(af), (enum gpio_pull)pull);
}
