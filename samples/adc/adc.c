/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ADC potentiometer sample
 *
 * Registers the 'adc' shell command: averages a burst of conversions
 * on the board potentiometer (ADC1_IN5, PA5 on the Explorer -- the
 * official demo's ADC_ADCX_CHY) and prints the raw value alongside
 * the millivolt reading scaled against the devicetree reference.
 * Turn the potentiometer and run it again to watch the number move.
 */

#include <stdint.h>

#include <eas/drivers/adc.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <generated/dt_devices.h>

/* The Explorer potentiometer: ADC1 channel 5 on PA5. */
#define POT_CHANNEL 5u

static void adc_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;
	(void)argc;
	(void)argv;

	unsigned times = 10u;

	if (argc >= 2u) {
		/* Cheap decimal parse; a bad argument just keeps 10. */
		unsigned v = 0u;

		for (const char *s = argv[1]; *s >= '0' && *s <= '9'; s++)
			v = v * 10u + (unsigned)(*s - '0');
		if (v > 0u)
			times = v;
	}

	int avg = adc_read_avg(DT_ADC1, POT_CHANNEL, times);

	if (avg < 0) {
		printk("adc: read failed (%d)\n", avg);
		return;
	}

	int mv = ((int32_t)avg * 3300 + 4095 / 2) / 4095;
	int oneshot_mv = adc_read_mv(DT_ADC1, POT_CHANNEL);

	if (oneshot_mv < 0) {
		printk("adc: ch%u avg=%d (%d mV), mv read failed (%d)\n", POT_CHANNEL, avg, mv,
		       oneshot_mv);
		return;
	}

	printk("adc: ch%u avg of %u = %d raw (~%d mV); one-shot = %d mV\n", POT_CHANNEL, times, avg,
	       mv, oneshot_mv);
}

EAS_SHELL_CMD_ADD(adc, adc_cmd, "adc [times]: read the potentiometer (raw + mV)");
