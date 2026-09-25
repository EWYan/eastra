/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Sound-card subsystem API (subsys/audio)
 *
 * One device per audio chain, shaped by the contract below: apps
 * speak @c audio_* to a @c struct device whose api is @c
 * audio_card_ops, and never touch the hardware halves by hand.
 * subsys/audio hosts the implementations; the first one
 * (card_dai.c) composes the classic pair -- a control-port codec
 * (eas/drivers/codec.h) and the DAI controller that moves the
 * samples (eas/drivers/i2s.h) -- bound by a "eas,audio-card"
 * device-tree node with "codec" and "dai" phandles.  Further
 * flavors (an on-chip codec with its own DMA, a wireless bridge,
 * a USB gadget card) implement the same ops table beside it with
 * their own node shape; this header and the applications do not
 * change.
 *
 * The composing implementation owns the bring-up policy that used
 * to live in every caller: power sequencing, DAI format applied
 * to both sides at once (codec and controller cannot drift
 * apart), output/input routing (capture-only keeps the outputs
 * muted so the ALC cannot hear the speaker back), and volume in a
 * codec-independent 0..100 percent scale.
 *
 * Layering: this header is self-contained by design -- the DAI
 * vocabulary (@c AUDIO_FMT_*, @c AUDIO_WIDTH_*) and the stream
 * callback types are defined here, not borrowed from the codec or
 * I2S driver headers (the NuttX/Linux shape, and the same split
 * the sd subsystem makes; Zephyr's codec.h reaching into
 * drivers/i2s.h is the counter-example).  The driver-class
 * headers meet behind each implementation's private adapter
 * (card_dai.c for the codec + DAI flavor).
 *
 * Deeper parallels: Linux ASoC's machine/sound-card node, NuttX's
 * codec-wraps-I2S data path, Zephyr's optional-op style (missing
 * hooks return @c -ENOSYS).  Deliberately absent: format
 * negotiation, mixing, power topology (DAPM) -- one stream per
 * card, one open at a time (-EBUSY).
 *
 * All wrappers are header-inline; missing ops return @c -ENOSYS.
 */

#ifndef EAS_AUDIO_AUDIO_H
#define EAS_AUDIO_AUDIO_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Directions for @c audio_open (@p dir bit mask). */
#define AUDIO_DIR_PLAY 0x1u /**< playback (DAC path)      */
#define AUDIO_DIR_CAPT 0x2u /**< capture (ADC path)       */

/** Both directions at once (duplex). */
#define AUDIO_DIR_DUPLEX (AUDIO_DIR_PLAY | AUDIO_DIR_CAPT)

/** DAI data formats (@c audio_params.fmt). */
#define AUDIO_FMT_I2S             0u /**< Philips standard.       */
#define AUDIO_FMT_LEFT_JUSTIFIED  1u /**< MSB on the first edge.  */
#define AUDIO_FMT_RIGHT_JUSTIFIED 2u /**< MSB on the last edge.   */
#define AUDIO_FMT_DSP             3u /**< PCM / short frame sync. */

/** Sample widths in bits (@c audio_params.width) -- the values
 *  are the bit counts themselves, no register encodings. */
#define AUDIO_WIDTH_16 16u
#define AUDIO_WIDTH_18 18u
#define AUDIO_WIDTH_20 20u
#define AUDIO_WIDTH_24 24u
#define AUDIO_WIDTH_32 32u

/** Called (interrupt context) each time one of the two playback
 *  buffers completes; refresh the other one. */
typedef void (*audio_refill_fn)(const struct device *dev);

/** Called (interrupt context) each time one of the two capture
 *  buffers fills; take the data out of it. */
typedef void (*audio_drain_fn)(const struct device *dev);

/** Stream format handed to @c audio_open: one description for the
 *  whole chain, applied to the codec DAI and the controller clock
 *  in a single step. */
struct audio_params {
	uint32_t rate; /**< sample rate in Hz (a rate the DAI supports) */
	uint8_t fmt;   /**< AUDIO_FMT_* data format                     */
	uint8_t width; /**< AUDIO_WIDTH_* sample width in bits          */
};

/**
 * Driver ops table implemented by the card layer.  Applications
 * go through the inline wrappers below, never through this table.
 */
struct audio_card_ops {
	/** @brief Power up and configure the chain (see audio_open). */
	int (*open)(const struct device *dev, const struct audio_params *params, uint8_t dir);

	/** @brief Stop both streams and power the chain down. */
	int (*close)(const struct device *dev);

	/** @brief Start double-buffered playback on the card's DAI. */
	int (*play_start)(const struct device *dev, void *buf0, void *buf1, size_t frames,
			  audio_refill_fn refill);

	/** @brief Stop playback. */
	int (*play_stop)(const struct device *dev);

	/** @brief Start double-buffered capture on the card's DAI. */
	int (*capture_start)(const struct device *dev, void *buf0, void *buf1, size_t frames,
			     audio_drain_fn drain);

	/** @brief Stop capture. */
	int (*capture_stop)(const struct device *dev);

	/** @brief Set output volumes, 0..100 percent per path. */
	int (*volume_set)(const struct device *dev, unsigned int left_pct, unsigned int right_pct);
};

/** Fetch the card ops table attached to a device (NULL-safe). */
static inline const struct audio_card_ops *audio_card_ops(const struct device *dev)
{
	return dev ? (const struct audio_card_ops *)dev->api : NULL;
}

/**
 * @brief Power up and configure the audio chain.
 *
 * Runs the codec power-up sequence, powers the DAC/ADC paths per
 * @p dir, applies the routing policy (capture-only mutes the
 * outputs so the speaker cannot feed the mic back through the
 * ALC), programs the DAI format on both sides, sets the sample
 * rate on the controller and restores the default volume.
 *
 * A second open while one is active returns @c -EBUSY: the card
 * has one DMA path per direction and no mixing.
 *
 * @param dir     @c AUDIO_DIR_PLAY / @c AUDIO_DIR_CAPT / _DUPLEX.
 * @param params  Rate/format/width for the whole chain.
 */
static inline int audio_open(const struct device *dev, const struct audio_params *params,
			     uint8_t dir)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->open == NULL)
		return -ENOSYS;
	return ops->open(dev, params, dir);
}

/** @brief Stop any streams and power the chain down. */
static inline int audio_close(const struct device *dev)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->close == NULL)
		return -ENOSYS;
	return ops->close(dev);
}

/** @brief Start playback: two equal interleaved L/R buffers,
 *  DMA ping-pong; @p refill runs in interrupt context each time
 *  one completes.  Requires an open with @c AUDIO_DIR_PLAY. */
static inline int audio_play_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				   audio_refill_fn refill)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->play_start == NULL)
		return -ENOSYS;
	return ops->play_start(dev, buf0, buf1, frames, refill);
}

/** @brief Stop playback. */
static inline int audio_play_stop(const struct device *dev)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->play_stop == NULL)
		return -ENOSYS;
	return ops->play_stop(dev);
}

/** @brief Start capture: two equal interleaved L/R buffers, DMA
 *  ping-pong; @p drain runs in interrupt context each time one
 *  fills.  Requires an open with @c AUDIO_DIR_CAPT. */
static inline int audio_capture_start(const struct device *dev, void *buf0, void *buf1,
				      size_t frames, audio_drain_fn drain)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->capture_start == NULL)
		return -ENOSYS;
	return ops->capture_start(dev, buf0, buf1, frames, drain);
}

/** @brief Stop capture. */
static inline int audio_capture_stop(const struct device *dev)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->capture_stop == NULL)
		return -ENOSYS;
	return ops->capture_stop(dev);
}

/** @brief Set output volumes, 0..100 percent per path (the card
 *  maps the percentages onto the codec's own scale). */
static inline int audio_volume_set(const struct device *dev, unsigned int left_pct,
				   unsigned int right_pct)
{
	const struct audio_card_ops *ops = audio_card_ops(dev);

	if (ops == NULL || ops->volume_set == NULL)
		return -ENOSYS;
	return ops->volume_set(dev, left_pct, right_pct);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_AUDIO_AUDIO_H */
