/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Codec + DAI card implementation -- private declarations
 *
 * One card flavor of the sound-card subsystem: the one composing
 * a control-port codec with a DAI controller (see card_dai.c).
 * Further flavors define their own private declarations beside
 * this header; the shared contract lives in eas/audio/audio.h.
 */

#ifndef EAS_AUDIO_CARD_DAI_PRV_H
#define EAS_AUDIO_CARD_DAI_PRV_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/audio/audio.h>
#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable descriptor for one codec + DAI card (DT generation
 *  time). */
struct audio_card_dai_config {
	const struct device *codec; /**< control port (codec_driver_ops) */
	const struct device *dai;   /**< data port (i2s_driver_ops)      */
};

/** Runtime state. */
struct audio_card_dai_data {
	bool open;   /**< audio_open() succeeded and close() not yet */
	uint8_t dir; /**< directions the card was opened for         */
};

/** Ops table implemented in card_dai.c. */
extern const struct audio_card_ops audio_card_dai_driver_ops;

/** Uniform device.init hook: validates the codec/DAI binding. */
int audio_card_dai_device_init(struct device *dev);

/**
 * @brief Declare one codec + DAI card instance (rendered by the
 *        DT template; one "eas,audio-card" node each).
 */
#define AUDIO_CARD_DAI_DEFINE(node, dev_name, ...)                            \
	static const struct audio_card_dai_config node##_cfg = {__VA_ARGS__}; \
	static struct audio_card_dai_data node##_data;                        \
	struct device node = {                                                \
		.name = (dev_name),                                           \
		.api = &audio_card_dai_driver_ops,                            \
		.config = &node##_cfg,                                        \
		.data = &node##_data,                                         \
		.init = audio_card_dai_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_AUDIO_CARD_DAI_PRV_H */
