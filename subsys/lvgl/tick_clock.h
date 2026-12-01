/* SPDX-License-Identifier: Apache-2.0 */
#ifndef EAS_LVGL_TICK_CLOCK_H
#define EAS_LVGL_TICK_CLOCK_H

#include <stdint.h>

/* Private to the single LVGL thread. Read at least once per kernel tick
 * counter cycle: unsigned subtraction then handles a raw tick wrap, while
 * milliseconds wraps independently at the boundary expected by LVGL. */
struct eas_lvgl_tick_clock {
	uint32_t last_tick;
	uint32_t milliseconds;
	uint32_t fraction;
};

static inline void eas_lvgl_tick_reset(struct eas_lvgl_tick_clock *clock, uint32_t now)
{
	clock->last_tick = now;
	clock->milliseconds = 0;
	clock->fraction = 0;
}

/* frequency is the fixed, nonzero kernel tick frequency. Keep the division
 * remainder so frequent reads do not discard sub-millisecond progress. */
static inline uint32_t eas_lvgl_tick_update(struct eas_lvgl_tick_clock *clock, uint32_t now,
					    uint32_t frequency)
{
	uint32_t elapsed = now - clock->last_tick;
	uint64_t scaled = (uint64_t)elapsed * 1000u + clock->fraction;

	clock->last_tick = now;
	clock->milliseconds += (uint32_t)(scaled / frequency);
	clock->fraction = (uint32_t)(scaled % frequency);
	return clock->milliseconds;
}

#endif /* EAS_LVGL_TICK_CLOCK_H */
