/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "tick_clock.h"

static void test_raw_wrap(void)
{
	struct eas_lvgl_tick_clock clock;

	/* At 2000 Hz, these four ticks must be exactly two milliseconds,
	 * even though the raw counter wraps halfway through the interval. */
	eas_lvgl_tick_reset(&clock, UINT32_MAX - 1u);
	assert(eas_lvgl_tick_update(&clock, UINT32_MAX - 1u, 2000) == 0);
	assert(eas_lvgl_tick_update(&clock, UINT32_MAX, 2000) == 0);
	assert(eas_lvgl_tick_update(&clock, 0, 2000) == 1);
	assert(eas_lvgl_tick_update(&clock, 1, 2000) == 1);
	assert(eas_lvgl_tick_update(&clock, 2, 2000) == 2);
}

static void test_fraction_and_polling(void)
{
	const uint32_t frequencies[] = {10, 60, 128, 1000, 2000, 32768, 100000};

	for (size_t f = 0; f < sizeof(frequencies) / sizeof(frequencies[0]); f++) {
		uint32_t frequency = frequencies[f];
		struct eas_lvgl_tick_clock often;
		struct eas_lvgl_tick_clock once;
		uint32_t start = UINT32_MAX - frequency / 2u;

		eas_lvgl_tick_reset(&often, start);
		eas_lvgl_tick_reset(&once, start);
		for (uint32_t elapsed = 0; elapsed <= frequency; elapsed++) {
			uint32_t expected = (uint32_t)((uint64_t)elapsed * 1000u / frequency);
			uint32_t now = start + elapsed;

			assert(eas_lvgl_tick_update(&often, now, frequency) == expected);
			/* Polling without an intervening tick must not change time. */
			assert(eas_lvgl_tick_update(&often, now, frequency) == expected);
		}
		/* Elapsed wall time must not depend on how often LVGL asks for it. */
		assert(eas_lvgl_tick_update(&once, start + frequency, frequency) == 1000);
		assert(often.milliseconds == once.milliseconds);
	}
}

static void test_many_wraps(void)
{
	const uint32_t frequencies[] = {10, 60, 1000, 2000, 100000};
	const uint32_t steps[] = {1, 0, 37, 0x7fffffffu, 100000, UINT32_MAX, 999};

	for (size_t f = 0; f < sizeof(frequencies) / sizeof(frequencies[0]); f++) {
		uint32_t frequency = frequencies[f];
		struct eas_lvgl_tick_clock clock;
		uint32_t start = UINT32_MAX - 42u;
		uint64_t elapsed = 0;

		eas_lvgl_tick_reset(&clock, start);
		/* Independent 64-bit elapsed time is the oracle. Repeated raw and
		 * millisecond wraps must not accumulate rounding or wrap errors. */
		for (unsigned int round = 0; round < 400; round++) {
			for (size_t s = 0; s < sizeof(steps) / sizeof(steps[0]); s++) {
				elapsed += steps[s];
				uint32_t now = start + (uint32_t)elapsed;
				uint32_t expected = (uint32_t)(elapsed * 1000u / frequency);

				assert(eas_lvgl_tick_update(&clock, now, frequency) == expected);
			}
		}
		assert(elapsed > UINT32_MAX);
		assert(elapsed * 1000u / frequency > UINT32_MAX);
	}
}

static void test_restart(void)
{
	struct eas_lvgl_tick_clock clock;

	eas_lvgl_tick_reset(&clock, UINT32_MAX);
	assert(eas_lvgl_tick_update(&clock, 0, 2000) == 0);
	/* Retry after initialization failure discards both the old origin and
	 * its half-millisecond remainder, even after a long inactive gap. */
	eas_lvgl_tick_reset(&clock, 123456789u);
	assert(eas_lvgl_tick_update(&clock, 123456789u, 2000) == 0);
	assert(eas_lvgl_tick_update(&clock, 123456790u, 2000) == 0);
	assert(eas_lvgl_tick_update(&clock, 123456791u, 2000) == 1);
}

int main(void)
{
	test_raw_wrap();
	test_fraction_and_polling();
	test_many_wraps();
	test_restart();
	puts("All LVGL tick conversion tests passed.");
	return 0;
}
