/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief PWM output sample
 *
 * Registers the 'pwm' shell command on the board's wired PWM
 * channel (TIM14_CH1, PF9 on the Explorer -- the official demo's
 * PWM output experiment, 实验9-2, which drives LED0 through this
 * exact timer/pin pairing):
 *
 *   pwm [pct] [hz]    drive the channel at <hz> with <pct> percent
 *                     duty (defaults 50 %, 2 kHz); the duty shows
 *                     directly as LED0 brightness (the channel is
 *                     polarity-low for the active-low LED, so a
 *                     larger pct really is brighter), and with a
 *                     header jumper from PF9 to PA0 'timer cap'
 *                     measures the waveform with TIM2
 *
 * The period and pulse are raw counter ticks at the full input
 * clock (the PWM group runs the prescaler at zero), so on the
 * 16-bit TIM14 the reachable frequencies span roughly 1.3 kHz to
 * tens of kHz with sensible duty resolution.
 *
 * Note: 'blink' drives PF9 as plain GPIO -- run one or the other,
 * not both.
 */

#include <eas/drivers/timer.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <generated/dt_devices.h>

#define PWM_DEVICE  DT_TIM14
#define PWM_CHANNEL 1u
#define DEFAULT_PCT 50u
#define DEFAULT_HZ  2000u
#define MIN_HZ      1300u  /* period must fit the 16-bit reload  */
#define MAX_HZ      40000u /* 2 ticks high + 2 low, sensibly     */

/* The kernel libc has no stdlib: parse decimal by hand. */
static unsigned parse_dec(const char *s)
{
	unsigned v = 0u;

	for (; *s >= '0' && *s <= '9'; s++)
		v = v * 10u + (unsigned)(*s - '0');
	return v;
}

static void pwm_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;

	unsigned pct = DEFAULT_PCT;
	unsigned hz = DEFAULT_HZ;

	if (argc >= 2u) {
		pct = parse_dec(argv[1]);
		if (pct > 100u)
			pct = 100u;
	}
	if (argc >= 3u) {
		hz = parse_dec(argv[2]);
		if (hz < MIN_HZ)
			hz = MIN_HZ;
		if (hz > MAX_HZ)
			hz = MAX_HZ;
	}

	uint32_t clock_hz = timer_freq_get(PWM_DEVICE);

	if (clock_hz == 0u) {
		printk("pwm: timer reports no input clock\n");
		return;
	}

	uint32_t period = clock_hz / hz;
	uint32_t pulse = (uint32_t)((uint64_t)period * pct / 100u);

	int rc = timer_pwm_set(PWM_DEVICE, PWM_CHANNEL, period, pulse);

	if (rc != 0) {
		printk("pwm: set failed (%d)\n", rc);
		return;
	}

	printk("pwm: ch%u %u Hz, %u%% duty (period %u, pulse %u ticks)\n", PWM_CHANNEL, hz, pct,
	       period, pulse);
}

EAS_SHELL_CMD_ADD(pwm, pwm_cmd,
		  "pwm [pct] [hz]: drive TIM14_CH1 (PF9/LED0) with a PWM square wave");
