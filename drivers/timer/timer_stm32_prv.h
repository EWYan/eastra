/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 general-purpose timer driver-private declarations
 */

#ifndef EAS_DRIVERS_TIMER_STM32_PRV_H
#define EAS_DRIVERS_TIMER_STM32_PRV_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/timer.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One wired-up channel: the PWM output pin it leaves the chip on. */
struct timer_stm32_channel {
	const struct device *bank; /**< GPIO bank device (generation
				    *   time: a DT_GPIO* label macro) */
	uint8_t pin;               /**< Pin number within the bank   */
	uint8_t af;                /**< Alternate function number    */
	uint8_t channel;           /**< Compare channel (1..4)       */
};

/** Immutable per-instance descriptor. */
struct timer_stm32_config {
	uintptr_t base;       /**< TIM block base (TIM3: 0x40000400) */
	unsigned int irq;     /**< Update/overflow IRQ (0 = none)    */
	uint32_t clock_hz;    /**< Timer input clock (APBx times 2)  */
	uint8_t counter_bits; /**< Counter width (16 or 32; TIM2/
			       *   TIM5 carry 32-bit counters)   */
	const struct timer_stm32_channel *channels;
	uint8_t num_channels;
};

/** Runtime state. */
struct timer_stm32_data {
	timer_callback_t cb; /**< Update-interval callback   */
	void *user;          /**< Callback user pointer      */
	uint16_t psc;        /**< Live prescaler (shared by the
			      *   counter and every channel) */

	timer_capture_cb_t cap_cb;  /**< Capture-measurement
				     *   callback         */
	void *cap_user;             /**< Capture user pointer */
	volatile bool cap_active;   /**< Capture group owns the
				     *   counter            */
	volatile uint8_t cap_phase; /**< Edge-pair state: 0 arm,
				     *   1 fall-wait, 2 rise-wait */
	volatile bool cap_got_fall; /**< High level measured for
				     *   the open cycle     */
	volatile bool cap_saw_edge; /**< An edge arrived since
				     *   the last overflow  */
	volatile uint32_t cap_ovf;  /**< Counter overflows since
				     *   arming             */
	uint64_t cap_rise;          /**< Last rising edge, in
				     *   input-clock ticks  */
	uint32_t cap_high;          /**< Last high level, in
				     *   input-clock ticks  */
	volatile bool cnt_active;   /**< Pulse-counting group
				     *   owns the counter    */
};

/** Driver ops table; instances reference it from device.api. */
extern const struct timer_driver_ops timer_stm32_driver_ops;

/** Uniform device.init hook: pin configuration and IRQ wiring (the
 *  RCC APB1 gate lives in the board's clock bring-up). */
int timer_stm32_device_init(struct device *dev);

/**
 * @brief Declare one STM32 timer instance.
 */
#define TIMER_STM32_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct timer_stm32_config node##_cfg = {__VA_ARGS__}; \
	static struct timer_stm32_data node##_data;                        \
	struct device node = {                                             \
		.name = (dev_name),                                        \
		.api = &timer_stm32_driver_ops,                            \
		.config = &node##_cfg,                                     \
		.data = &node##_data,                                      \
		.init = timer_stm32_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_TIMER_STM32_PRV_H */
