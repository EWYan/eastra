/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief "audio" shell command -- codec + I2S playback demo
 *
 * Initializes the audio codec and the I2S2 controller through the
 * generic codec/i2s driver APIs, then plays a 1 kHz sine tone for a
 * few seconds through the double-buffered DMA playback path.
 * Audible proof of the whole audio chain: codec power-up (I2C),
 * MCLK/BCLK/LRCK wiring, DMA streaming, and the output stage
 * (headphone jack / speaker).
 *
 * The refill callback runs in interrupt context: it refills the
 * buffer the DMA just finished from a 48-sample sine table (one
 * period of exactly 1 kHz at 48 kHz).
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/drivers/codec.h>
#include <eas/drivers/i2s.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>

#include <generated/dt_devices.h>

#define TONE_HZ      1000u
#define SAMPLE_HZ    48000u
#define SINE_TAB_LEN 48u  /* one period at 1 kHz / 48 kHz */
#define BUF_FRAMES   512u /* frames per DMA buffer        */
#define PLAY_SECONDS 3u

/* 16-bit sine table: one period of 1 kHz at 48 kHz (7.5 deg steps),
 * amplitude ~12000 (moderate listening level). */
static const int16_t sine_tab[SINE_TAB_LEN] = {
	0,      1566,   3106,   4592,   6000,   7305,  8485,  9520,  10392,  11087,  11591,  11897,
	12000,  11897,  11591,  11087,  10392,  9520,  8485,  7305,  6000,   4592,   3106,   1566,
	0,      -1566,  -3106,  -4592,  -6000,  -7305, -8485, -9520, -10392, -11087, -11591, -11897,
	-12000, -11897, -11591, -11087, -10392, -9520, -8485, -7305, -6000,  -4592,  -3106,  -1566,
};

/* The two DMA buffers: interleaved L/R 16-bit frames. */
static int16_t bufs[2][BUF_FRAMES * 2];

static unsigned cur; /* buffer index the ISR just finished */

static unsigned sine_pos;              /* running index into sine_tab */
static volatile unsigned refill_count; /* ISR invocations */

/** Interrupt context: the DMA finished buffer @p cur -- refill it
 *  with the next chunk of the tone. */
static void tone_refill(const struct device *dev)
{
	(void)dev;
	refill_count++;
	int16_t *b = bufs[cur];

	for (unsigned int i = 0; i < BUF_FRAMES; i++) {
		int16_t s = sine_tab[sine_pos];

		b[2 * i] = s;     /* L */
		b[2 * i + 1] = s; /* R */
		if (++sine_pos == SINE_TAB_LEN)
			sine_pos = 0;
	}
	cur ^= 1u;
}

static void fill_buf(unsigned idx)
{
	int16_t *b = bufs[idx];

	for (unsigned int i = 0; i < BUF_FRAMES; i++) {
		int16_t s = sine_tab[sine_pos];

		b[2 * i] = s;
		b[2 * i + 1] = s;
		if (++sine_pos == SINE_TAB_LEN)
			sine_pos = 0;
	}
}

static void audio_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;
	(void)argc;
	(void)argv;

	printk("audio: codec init...\n");
	if (codec_init(DT_ES8388) != 0) {
		printk("audio: codec init failed\n");
		return;
	}

	codec_power_cfg(DT_ES8388, true, false);                 /* DAC on, ADC off  */
	codec_output_route(DT_ES8388, true, true);               /* headphone + spk  */
	codec_dai_cfg(DT_ES8388, CODEC_DAI_I2S, CODEC_WIDTH_16); /* I2S, 16 bit      */
	codec_volume_set(DT_ES8388, 25, 25);                     /* moderate volume  */

	if (i2s_sample_rate_set(DT_I2S2, SAMPLE_HZ) != 0) {
		printk("audio: sample rate %u unsupported\n", SAMPLE_HZ);
		return;
	}

	fill_buf(0);
	fill_buf(1);
	cur = 0;

	printk("audio: playing %u Hz tone for %us...\n", TONE_HZ, PLAY_SECONDS);

	int rc = i2s_play_start(DT_I2S2, bufs[0], bufs[1], BUF_FRAMES, tone_refill);

	if (rc != 0) {
		printk("audio: play start failed (%d)\n", rc);
		return;
	}

	eas_thread_sleep(PLAY_SECONDS * 1000u);

	i2s_play_stop(DT_I2S2);
	printk("audio: done\n");
}

EAS_SHELL_CMD_ADD(audio, audio_cmd, "audio: play a 1 kHz test tone");
