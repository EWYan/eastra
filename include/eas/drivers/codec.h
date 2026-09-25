/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Generic audio codec driver API
 *
 * Control-port abstraction for external audio codecs in the style of
 * the I2S one: a codec instance hangs off a control bus (I2C) and
 * shapes what the codec does with the audio stream the I2S
 * controller moves -- power sequencing, DAI data format, output
 * routing and volumes.  Drivers publish a @c codec_driver_ops table
 * in @c device.api; consumers speak only to @c struct device.
 *
 * Chip-specific knobs that no other codec shares (headphone/speaker
 * splits, exotic routing) belong behind these hooks -- a driver
 * may expose its own <chip>.h on top, but nothing in the tree
 * consumes chip APIs directly.
 *
 * All wrappers are header-inline; missing ops return @c -ENOSYS.
 */

#ifndef EAS_DRIVERS_CODEC_H
#define EAS_DRIVERS_CODEC_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Driver ops table (control port only; audio data goes through I2S).
 * All hooks are optional; the wrappers return @c -ENOSYS when one is
 * @c NULL.
 */
struct codec_driver_ops {
	/**
	 * @brief Run the power-up and default-path init sequence.
	 * @return 0 on success, negative errno on a control-bus failure.
	 */
	int (*init)(const struct device *dev);

	/**
	 * @brief Power the DAC and/or ADC conversion paths.
	 */
	int (*power_cfg)(const struct device *dev, bool dacen, bool adcen);

	/**
	 * @brief Select the codec's DAI format and sample width.
	 *
	 * @param fmt   @c CODEC_DAI_I2S / _LEFT_JUSTIFIED / _RIGHT_JUSTIFIED
	 *              / _DSP.
	 * @param width @c CODEC_WIDTH_* bits per sample.
	 */
	int (*dai_cfg)(const struct device *dev, uint8_t fmt, uint8_t width);

	/**
	 * @brief Route the DAC to the physical outputs (headphone,
	 *        speaker -- @c true enables each).
	 */
	int (*output_route)(const struct device *dev, bool out1, bool out2);

	/**
	 * @brief Select the ADC input channel for recording.
	 *
	 * @param input1  @c true selects input channel 1 (on-board mic),
	 *                @c false channel 2 (line-in on some boards).
	 */
	int (*input_route)(const struct device *dev, bool input1, bool input2);

	/**
	 * @brief Configure the capture-side gain / level control.
	 *
	 * @param mode   @c CODEC_GAIN_FIXED keeps the current analog
	 *               PGA at a fixed value, @c CODEC_GAIN_AGC hands
	 *               the level to the codec's automatic gain control
	 *               (where the chip has one).
	 * @param gain   Codec-scale analog gain used by
	 *               @c CODEC_GAIN_FIXED (ignored otherwise).
	 */
	int (*gain_cfg)(const struct device *dev, uint8_t mode, uint8_t gain);

	/**
	 * @brief Set output volumes, 0..100 percent of full scale.
	 *
	 * The driver maps the normalized range onto the chip's own
	 * register scale; @p hp drives the headphone path and @p spk
	 * the speaker path.  (Percent, not raw registers: this is the
	 * one knob generic consumers -- e.g. the sound-card layer --
	 * may turn without knowing the codec.)
	 */
	int (*volume_set)(const struct device *dev, unsigned int hp, unsigned int spk);
};

/** DAI data formats (@c dai_cfg @p fmt). */
#define CODEC_DAI_I2S             0u /**< Philips standard.      */
#define CODEC_DAI_LEFT_JUSTIFIED  1u /**< MSB on the first edge. */
#define CODEC_DAI_RIGHT_JUSTIFIED 2u /**< MSB on the last edge.  */
#define CODEC_DAI_DSP             3u /**< PCM / short frame sync. */

/** Sample widths (@c dai_cfg @p width). */
#define CODEC_WIDTH_16 3u /**< 16 bits per sample. */
#define CODEC_WIDTH_18 2u /**< 18 bits per sample. */
#define CODEC_WIDTH_20 1u /**< 20 bits per sample. */
#define CODEC_WIDTH_24 0u /**< 24 bits per sample. */
#define CODEC_WIDTH_32 4u /**< 32 bits per sample. */

/** Capture gain modes (@c gain_cfg @p mode). */
#define CODEC_GAIN_FIXED 0u /**< Keep the PGA at @p gain, no AGC. */
#define CODEC_GAIN_AGC   1u /**< Codec-side automatic level.     */

/** Fetch the codec ops table attached to a device (NULL-safe). */
static inline const struct codec_driver_ops *codec_ops(const struct device *dev)
{
	return dev ? (const struct codec_driver_ops *)dev->api : NULL;
}

/** @brief Power-up / default-path init sequence. */
static inline int codec_init(const struct device *dev)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->init == NULL)
		return -ENOSYS;
	return ops->init(dev);
}

/** @brief Power the DAC and/or ADC paths. */
static inline int codec_power_cfg(const struct device *dev, bool dacen, bool adcen)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->power_cfg == NULL)
		return -ENOSYS;
	return ops->power_cfg(dev, dacen, adcen);
}

/** @brief Select the DAI format and sample width. */
static inline int codec_dai_cfg(const struct device *dev, uint8_t fmt, uint8_t width)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->dai_cfg == NULL)
		return -ENOSYS;
	return ops->dai_cfg(dev, fmt, width);
}

/** @brief Route the DAC to the outputs (headphone / speaker). */
static inline int codec_output_route(const struct device *dev, bool out1, bool out2)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->output_route == NULL)
		return -ENOSYS;
	return ops->output_route(dev, out1, out2);
}

/** @brief Select the ADC input channel (mic / line-in). */
static inline int codec_input_route(const struct device *dev, bool input1, bool input2)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->input_route == NULL)
		return -ENOSYS;
	return ops->input_route(dev, input1, input2);
}

/** @brief Set headphone and speaker volumes (0..100 percent). */
static inline int codec_volume_set(const struct device *dev, unsigned int hp, unsigned int spk)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->volume_set == NULL)
		return -ENOSYS;
	return ops->volume_set(dev, hp, spk);
}

/** @brief Configure capture-side gain / level control. */
static inline int codec_gain_cfg(const struct device *dev, uint8_t mode, uint8_t gain)
{
	const struct codec_driver_ops *ops = codec_ops(dev);

	if (ops == NULL || ops->gain_cfg == NULL)
		return -ENOSYS;
	return ops->gain_cfg(dev, mode, gain);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_CODEC_H */
