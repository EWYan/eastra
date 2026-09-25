/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Sound-card layer: one device binding a codec and its I2S
 *        DAI (see eas/audio/audio.h)
 *
 * The generic half of the "machine driver": every card instance
 * (rendered from a "eas,audio-card" DT node by audio-card.dt.jinja2)
 * shares this one implementation, which owns the chain policy the
 * codec and I2S drivers intentionally keep out of their own APIs:
 *
 *   - bring-up order: codec power-up -> path/power/DAI setup ->
 *     controller sample rate -> default volume;
 *   - routing policy: capture-only opens keep the outputs muted so
 *     the ALC cannot hear the speaker back and howl (the Explorer
 *     board's mic -> speaker loop), and hand the level to the
 *     codec's AGC, which lifts the quiet electret mic;
 *   - single open: the card has one DMA path per direction and no
 *     mixer, so a second concurrent open is -EBUSY.
 *
 * What stays with the caller: the STM32 capture quirk that the
 * companion slave-RX block needs the master TX clocks running --
 * playback of a silent frame must be started alongside capture.
 * That is data-plane behaviour of this I2S controller, not card
 * policy, and the samples keep owning it.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/audio/audio.h>
#include <eas/device.h>
#include <eas/drivers/codec.h>
#include <eas/drivers/i2s.h>

#include "card_prv.h"

/** Default output volume applied at open (percent of full scale):
 *  moderate listening level, mirrors the audio sample's historic
 *  25/33 register setting. */
#define AUDIO_VOL_DEFAULT 75u

static inline const struct audio_card_config *cfg_of(const struct device *dev)
{
	return (const struct audio_card_config *)dev->config;
}

static inline struct audio_card_data *data_of(const struct device *dev)
{
	return (struct audio_card_data *)dev->data;
}

/** Card API DAI format -> codec.h's register-shaped encoding.  The
 *  mapping is written out per value on purpose: a renumbering on
 *  either side fails loudly here instead of silently misprogramming
 *  the codec. */
static int fmt_to_codec(unsigned int fmt)
{
	switch (fmt) {
		case AUDIO_FMT_I2S:
			return CODEC_DAI_I2S;
		case AUDIO_FMT_LEFT_JUSTIFIED:
			return CODEC_DAI_LEFT_JUSTIFIED;
		case AUDIO_FMT_RIGHT_JUSTIFIED:
			return CODEC_DAI_RIGHT_JUSTIFIED;
		case AUDIO_FMT_DSP:
			return CODEC_DAI_DSP;
		default:
			return -EINVAL;
	}
}

/** Card API sample width (bits) -> codec.h's register encoding
 *  (where, e.g., 16 bit is the value 3 and 24 bit is 0). */
static int width_to_codec(unsigned int width)
{
	switch (width) {
		case AUDIO_WIDTH_16:
			return CODEC_WIDTH_16;
		case AUDIO_WIDTH_18:
			return CODEC_WIDTH_18;
		case AUDIO_WIDTH_20:
			return CODEC_WIDTH_20;
		case AUDIO_WIDTH_24:
			return CODEC_WIDTH_24;
		case AUDIO_WIDTH_32:
			return CODEC_WIDTH_32;
		default:
			return -EINVAL;
	}
}

int audio_card_device_init(struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL || cfg_of(dev)->codec == NULL ||
	    cfg_of(dev)->dai == NULL)
		return -1;

	dev->state = EAS_DEVICE_STATE_READY;
	return 0;
}

static int audio_card_open(const struct device *dev, const struct audio_params *params, uint8_t dir)
{
	struct audio_card_data *data = data_of(dev);
	const struct device *codec = cfg_of(dev)->codec;
	const struct device *dai = cfg_of(dev)->dai;
	int rc;

	if (params == NULL || dir == 0 || (dir & ~AUDIO_DIR_DUPLEX) != 0)
		return -EINVAL;
	if (data->open)
		return -EBUSY;

	rc = codec_init(codec); /* power-up + settle */
	if (rc != 0)
		return rc;

	bool play = (dir & AUDIO_DIR_PLAY) != 0;
	bool capt = (dir & AUDIO_DIR_CAPT) != 0;

	codec_power_cfg(codec, play, capt);

	/* Path policy: the DAC goes to the outputs only when
	 * playing; capture-only keeps the speaker/headphone muted
	 * (anti-howl).  The mic input is selected for capture, and
	 * capture hands the level to the codec AGC. */
	codec_output_route(codec, play, play);
	codec_input_route(codec, capt, false);
	if (capt)
		codec_gain_cfg(codec, CODEC_GAIN_AGC, 0);

	int fmt = fmt_to_codec(params->fmt);
	int width = width_to_codec(params->width);

	if (fmt < 0 || width < 0)
		return -EINVAL;

	rc = codec_dai_cfg(codec, (uint8_t)fmt, (uint8_t)width);
	if (rc != 0)
		return rc;

	rc = i2s_sample_rate_set(dai, params->rate);
	if (rc != 0)
		return rc;

	rc = codec_volume_set(codec, AUDIO_VOL_DEFAULT, AUDIO_VOL_DEFAULT);
	if (rc != 0)
		return rc;

	data->open = true;
	data->dir = dir;
	return 0;

	data->open = true;
	data->dir = dir;
	return 0;
}

static int audio_card_close(const struct device *dev)
{
	struct audio_card_data *data = data_of(dev);
	const struct device *dai = cfg_of(dev)->dai;

	if (!data->open)
		return 0;

	/* RX side first: on this chain the slave capture block loses
	 * the bus clocks when the master playback stops anyway. */
	if ((data->dir & AUDIO_DIR_CAPT) != 0)
		i2s_capture_stop(dai);
	if ((data->dir & AUDIO_DIR_PLAY) != 0)
		i2s_play_stop(dai);

	codec_power_cfg(cfg_of(dev)->codec, false, false);
	data->open = false;
	return 0;
}

static int audio_card_play_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				 audio_refill_fn refill)
{
	if (!data_of(dev)->open || (data_of(dev)->dir & AUDIO_DIR_PLAY) == 0)
		return -EINVAL;
	return i2s_play_start(cfg_of(dev)->dai, buf0, buf1, frames, refill);
}

static int audio_card_capture_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				    audio_drain_fn drain)
{
	if (!data_of(dev)->open || (data_of(dev)->dir & AUDIO_DIR_CAPT) == 0)
		return -EINVAL;
	return i2s_capture_start(cfg_of(dev)->dai, buf0, buf1, frames, drain);
}

static int audio_card_play_stop(const struct device *dev)
{
	if (!data_of(dev)->open || (data_of(dev)->dir & AUDIO_DIR_PLAY) == 0)
		return -EINVAL;
	return i2s_play_stop(cfg_of(dev)->dai);
}

static int audio_card_capture_stop(const struct device *dev)
{
	if (!data_of(dev)->open || (data_of(dev)->dir & AUDIO_DIR_CAPT) == 0)
		return -EINVAL;
	return i2s_capture_stop(cfg_of(dev)->dai);
}

static int audio_card_volume_set(const struct device *dev, unsigned int left_pct,
				 unsigned int right_pct)
{
	return codec_volume_set(cfg_of(dev)->codec, left_pct, right_pct);
}

const struct audio_card_ops audio_card_driver_ops = {
	.open = audio_card_open,
	.close = audio_card_close,
	.play_start = audio_card_play_start,
	.play_stop = audio_card_play_stop,
	.capture_start = audio_card_capture_start,
	.capture_stop = audio_card_capture_stop,
	.volume_set = audio_card_volume_set,
};
