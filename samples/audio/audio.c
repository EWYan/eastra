/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief "audio" shell command -- codec + I2S demo
 *
 * "audio play": send a 1 kHz sine tone to the codec for a few
 * seconds through the double-buffered DMA playback path.  Audible
 * proof of the whole audio chain: codec power-up (I2C), MCLK/BCLK/
 * LRCK wiring, DMA streaming, and the output stage (headphone jack
 * / speaker).
 *
 * "audio rec": full-duplex mic -> speaker echo.  The on-board
 * microphone feeds the companion I2S2ext slave-RX block (DMA1
 * Stream3); a drain callback hands every freshly captured buffer to
 * the playback refill, so whatever the mic hears comes out of the
 * speaker ~2 buffer times (~20 ms) later.  Saying something into
 * the mic is the audible, end-to-end proof of the capture path;
 * the printed signal summary (drains / peak / mean abs) is the
 * serial-port equivalent.
 *
 * The refill callback runs in interrupt context: it refills the
 * buffer the DMA just finished from a 48-sample sine table (one
 * period of exactly 1 kHz at 48 kHz).
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/drivers/codec.h>
#include <eas/drivers/i2s.h>
#include <eas/drivers/sram.h>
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

/* The two DMA buffers: interleaved L/R 16-bit frames.  They live
 * in the external SRAM (kernel-heap relief: 8 KB of demo buffers
 * in .bss starve the net thread, which is heap-resident) -- the
 * audio window is [0, 72 KB): recording store at the base, the
 * ring buffers at +64 KB.  Bound lazily by sram_window(). */
static int16_t (*bufs)[BUF_FRAMES * 2];
static int16_t (*rec_bufs)[BUF_FRAMES * 2];
static int16_t *rec_store;

/** Map the audio window in the external SRAM; 0 on success. */
static int sram_window(void)
{
	const struct device *sram = DT_SRAM1;
	uint8_t *win;

	if (sram_enable(sram) != 0)
		return -1;
	win = (uint8_t *)sram_mem_base(sram);

	rec_store = (int16_t *)win;
	bufs = (int16_t(*)[BUF_FRAMES * 2])(win + 64u * 1024u);
	rec_bufs = (int16_t(*)[BUF_FRAMES * 2])(win + 68u * 1024u);
	return 0;
}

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

static void play_cmd(void)
{
	printk("audio: codec init...\n");
	if (codec_init(DT_ES8388) != 0) {
		printk("audio: codec init failed\n");
		return;
	}
	if (sram_window() != 0) {
		printk("audio: ext sram unavailable\n");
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
	sine_pos = 0;
	refill_count = 0;

	printk("audio: playing %u Hz tone for %us...\n", TONE_HZ, PLAY_SECONDS);

	int rc = i2s_play_start(DT_I2S2, bufs[0], bufs[1], BUF_FRAMES, tone_refill);

	if (rc != 0) {
		printk("audio: play start failed (%d)\n", rc);
		return;
	}

	eas_thread_sleep(PLAY_SECONDS * 1000u);

	i2s_play_stop(DT_I2S2);
	printk("audio: done (%u refills)\n", refill_count);
}

/* ---------------- capture + playback (rec) ----------------------- */

/* Capture DMA buffers: interleaved L/R 16-bit frames, dropped L/R
 * duplication -- the recording is stored mono (L only).  Lives in
 * the external-SRAM audio window (see sram_window()). */
#define REC_SECONDS 2u
#define REC_HZ      16000u /* capture rate; 2 s mono fits the ext SRAM */

static volatile unsigned rec_count;  /* drain ISR invocations        */
static volatile unsigned rec_latest; /* buffer just completed (ISR)  */
static volatile int rec_peak;        /* max |sample| since start     */

/* Recording destination: the external-SRAM audio window base,
 * mono 16-bit.  Bound by sram_window() from the commands. */
static volatile unsigned rec_frames; /* frames stored so far         */
static unsigned rec_pos;             /* playback position (frames)   */
static unsigned rec_len;             /* recording length (frames)    */

/** Interrupt context: the playback DMA finished a buffer -- refill
 *  it from the external-SRAM recording, mono duplicated to L/R. */
static void rec_play_refill(const struct device *dev)
{
	(void)dev;
	int16_t *b = bufs[cur];

	for (unsigned int i = 0; i < BUF_FRAMES; i++) {
		int16_t s = rec_store[(rec_pos + i) % rec_len];

		b[2 * i] = s;     /* L */
		b[2 * i + 1] = s; /* R */
	}
	rec_pos = (rec_pos + BUF_FRAMES) % rec_len;
	cur ^= 1u;
}

/** Interrupt context: the DMA just completed a capture buffer --
 *  rec_bufs[rec_latest] holds fresh mic data and the hardware has
 *  already switched to the other buffer.  Append the L samples to
 *  the recording in the external SRAM, fold the level into the
 *  stats, then flip the index. */
static void rec_drain(const struct device *dev)
{
	(void)dev;
	rec_count++;

	const int16_t *b = rec_bufs[rec_latest];
	int16_t *dst = rec_store + rec_frames;
	int peak = rec_peak;

	for (unsigned int i = 0; i < BUF_FRAMES; i++) {
		int32_t s = b[2 * i];

		dst[i] = (int16_t)s;
		if (s < 0)
			s = -s;
		if (s > peak)
			peak = s;
	}
	rec_frames += BUF_FRAMES;
	rec_peak = peak;
	rec_latest ^= 1u;
}

static void rec_cmd(void)
{
	const struct device *sram = DT_SRAM1;
	uint32_t need = REC_SECONDS * REC_HZ * sizeof(int16_t);

	printk("audio: codec init...\n");
	if (codec_init(DT_ES8388) != 0) {
		printk("audio: codec init failed\n");
		return;
	}

	if (sram_window() != 0 || sram_mem_size(sram) < need) {
		printk("audio: ext sram unavailable (%u bytes needed)\n", need);
		return;
	}
	rec_len = REC_SECONDS * REC_HZ;
	rec_pos = 0;

	/* Record with the outputs muted: mic -> speaker is an acoustic
	 * feedback loop and ANY level the ALC can hear back from the
	 * speaker turns the take into a howl.  The ALC stays on -- it
	 * is what lifts the quiet electret mic to a usable level. */
	codec_power_cfg(DT_ES8388, true, true);
	codec_input_route(DT_ES8388, true, true);
	codec_output_route(DT_ES8388, false, false);
	codec_dai_cfg(DT_ES8388, CODEC_DAI_I2S, CODEC_WIDTH_16);
	codec_gain_cfg(DT_ES8388, CODEC_GAIN_AGC, 0);
	codec_volume_set(DT_ES8388, 0, 0);

	printk("audio: capturing %us from mic...\n", REC_SECONDS);
	if (i2s_sample_rate_set(DT_I2S2, REC_HZ) != 0) {
		printk("audio: sample rate %u unsupported\n", REC_HZ);
		return;
	}

	memset(bufs, 0, 2u * (BUF_FRAMES * 2u) * sizeof(int16_t));
	memset(rec_bufs, 0, 2u * (BUF_FRAMES * 2u) * sizeof(int16_t));
	cur = 0;
	rec_count = 0;
	rec_latest = 0;
	rec_peak = 0;
	rec_frames = 0;

	int rc = i2s_capture_start(DT_I2S2, rec_bufs[0], rec_bufs[1], BUF_FRAMES, rec_drain);

	if (rc != 0) {
		printk("audio: capture start failed (%d)\n", rc);
		return;
	}

	/* Clock master: send silence (LRCK/BCLK must run or the
	 * slave-RX companion never shifts a bit in). */
	static int16_t silence[2][2]; /* 1 frame per buffer */

	rc = i2s_play_start(DT_I2S2, silence[0], silence[1], 1u, NULL);
	if (rc != 0) {
		printk("audio: clock start failed (%d)\n", rc);
		i2s_capture_stop(DT_I2S2);
		return;
	}

	eas_thread_sleep(REC_SECONDS * 1000u);

	/* Stop the RX side first: the slave block loses the bus
	 * clocks when the master stops anyway. */
	i2s_capture_stop(DT_I2S2);
	i2s_play_stop(DT_I2S2);

	printk("audio: %u drains (expect ~%u), peak=%d\n", rec_count,
	       REC_SECONDS * REC_HZ / BUF_FRAMES, rec_peak);

	/* Playback: a mono refill feeding both L/R slots, routed to
	 * the speaker now that the mic cannot hear it anymore. */
	printk("audio: playing the recording back...\n");

	codec_output_route(DT_ES8388, true, true);
	codec_volume_set(DT_ES8388, 25, 25);

	rc = i2s_play_start(DT_I2S2, bufs[0], bufs[1], BUF_FRAMES, rec_play_refill);
	if (rc != 0) {
		printk("audio: playback start failed (%d)\n", rc);
		return;
	}

	eas_thread_sleep(REC_SECONDS * 1000u);
	i2s_play_stop(DT_I2S2);
	printk("audio: done (%u frames captured)\n", rec_frames);
}

/** "audio sram": standalone write/read/verify pass over the
 *  external SRAM (the recording backing store). */
static void sram_cmd(void)
{
	const struct device *sram = DT_SRAM1;

	if (sram_enable(sram) != 0) {
		printk("sram: enable failed\n");
		return;
	}
	volatile uint16_t *mem = (volatile uint16_t *)sram_mem_base(sram);
	unsigned fail = 0;

	/* Constant patterns, then per-bit walking 1s.  Failures report
	 * the failing cell so stuck/shorted lines vs. address aliasing
	 * are distinguishable. */
	for (unsigned int pass = 0; pass < 2u; pass++) {
		uint16_t pat = pass ? 0xFFFFu : 0x0000u;

		for (unsigned int i = 0; i < 256u; i++)
			mem[i] = pat;
		for (unsigned int i = 0; i < 256u; i++) {
			if (mem[i] != pat) {
				if (fail < 4)
					printk("sram: pat %04x @%u: %04x\n", pat, i, mem[i]);
				fail++;
			}
		}
	}
	for (unsigned int b = 0; b < 16u; b++)
		mem[b] = (uint16_t)(1u << b);
	for (unsigned int b = 0; b < 16u; b++) {
		if (mem[b] != (uint16_t)(1u << b)) {
			if (fail < 24)
				printk("sram: walk bit %u: got %04x\n", b, mem[b]);
			fail++;
		}
	}
	/* Address-unique test: every cell holds its own index. */
	unsigned addr_fail = 0;

	for (unsigned int i = 0; i < 1024u; i++)
		mem[i] = (uint16_t)i;
	for (unsigned int i = 0; i < 1024u; i++) {
		if (mem[i] != (uint16_t)i) {
			if (addr_fail < 12)
				printk("sram: addr %u: got %04x\n", i, mem[i]);
			addr_fail++;
		}
	}
	printk("sram: %u failures (%u addr-unique of 1024; window %u KB)\n", fail + addr_fail,
	       addr_fail, (unsigned)(sram_mem_size(sram) / 1024u));
}

static void audio_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;

	if (argc >= 2u && strcmp(argv[1], "rec") == 0)
		rec_cmd();
	else if (argc >= 2u && strcmp(argv[1], "sram") == 0)
		sram_cmd();
	else
		play_cmd();
}

EAS_SHELL_CMD_ADD(audio, audio_cmd, "audio [play|rec]: tone / mic capture test");
