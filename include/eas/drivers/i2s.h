/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Generic I2S controller driver API
 *
 * Playback and capture master-mode API in the style of the I2C one:
 * a controller instance streams 16-bit stereo frames to an external
 * codec.  Data moves through DMA double-buffering: the driver owns
 * two equal buffers and ping-pongs between them; on each buffer
 * completion it calls @p refill (playback) or @p drain (capture) so
 * the owner can refresh / empty the one that just completed.
 *
 * Both callbacks run in interrupt context and must not block.
 */

#ifndef EAS_DRIVERS_I2S_H
#define EAS_DRIVERS_I2S_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Called (interrupt context) each time one of the two playback
 *  buffers completes; refresh the other one. */
typedef void (*i2s_refill_fn)(const struct device *dev);

/** Called (interrupt context) each time one of the two capture
 *  buffers fills; take the data out of it. */
typedef void (*i2s_drain_fn)(const struct device *dev);

/** Driver ops table (master mode, Philips standard, 16-bit stereo). */
struct i2s_driver_ops {
	/** @brief Configure PLLI2S/prescalers for @p hz sample rate. */
	int (*sample_rate_set)(const struct device *dev, uint32_t hz);

	/**
	 * @brief Start playback from two equal buffers (DMA ping-pong).
	 * @param buf0    First buffer (interleaved L/R 16-bit samples).
	 * @param buf1    Second buffer (same size as @p buf0).
	 * @param frames  Frames (L+R sample pairs) per buffer.
	 * @param refill  Completion callback (interrupt context).
	 */
	int (*play_start)(const struct device *dev, void *buf0, void *buf1, size_t frames,
			  i2s_refill_fn refill);

	/** @brief Stop playback and disable the DMA stream. */
	int (*play_stop)(const struct device *dev);

	/**
	 * @brief Start capture into two equal buffers (DMA ping-pong).
	 *
	 * The controller clocks the codec's ADC data in (on the STM32,
	 * through the companion I2Sxext block in slave RX mode; the
	 * master block keeps sending so the codec sees BCLK/LRCK).
	 *
	 * @param buf0    First buffer (interleaved L/R 16-bit samples).
	 * @param buf1    Second buffer (same size as @p buf0).
	 * @param frames  Frames (L+R sample pairs) per buffer.
	 * @param drain   Completion callback (interrupt context).
	 */
	int (*capture_start)(const struct device *dev, void *buf0, void *buf1, size_t frames,
			     i2s_drain_fn drain);

	/** @brief Stop capture and disable the RX DMA stream. */
	int (*capture_stop)(const struct device *dev);
};

/** Fetch the I2S ops table attached to a device (NULL-safe). */
static inline const struct i2s_driver_ops *i2s_ops(const struct device *dev)
{
	return dev ? (const struct i2s_driver_ops *)dev->api : NULL;
}

/** @brief Configure the sample rate (PLLI2S + prescalers). */
static inline int i2s_sample_rate_set(const struct device *dev, uint32_t hz)
{
	const struct i2s_driver_ops *ops = i2s_ops(dev);
	if (ops == NULL || ops->sample_rate_set == NULL)
		return -ENOSYS;
	return ops->sample_rate_set(dev, hz);
}

/** @brief Start double-buffered playback. */
static inline int i2s_play_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				 i2s_refill_fn refill)
{
	const struct i2s_driver_ops *ops = i2s_ops(dev);
	if (ops == NULL || ops->play_start == NULL)
		return -ENOSYS;
	return ops->play_start(dev, buf0, buf1, frames, refill);
}
/** @brief Stop playback. */
static inline int i2s_play_stop(const struct device *dev)
{
	const struct i2s_driver_ops *ops = i2s_ops(dev);

	if (ops == NULL || ops->play_stop == NULL)
		return -ENOSYS;
	return ops->play_stop(dev);
}

/** @brief Start double-buffered capture (recording). */
static inline int i2s_capture_start(const struct device *dev, void *buf0, void *buf1, size_t frames,
				    i2s_drain_fn drain)
{
	const struct i2s_driver_ops *ops = i2s_ops(dev);

	if (ops == NULL || ops->capture_start == NULL)
		return -ENOSYS;
	return ops->capture_start(dev, buf0, buf1, frames, drain);
}

/** @brief Stop capture. */
static inline int i2s_capture_stop(const struct device *dev)
{
	const struct i2s_driver_ops *ops = i2s_ops(dev);

	if (ops == NULL || ops->capture_stop == NULL)
		return -ENOSYS;
	return ops->capture_stop(dev);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_I2S_H */
