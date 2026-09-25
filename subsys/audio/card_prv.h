/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Sound-card subsystem-private declarations
 */

#ifndef EAS_AUDIO_CARD_PRV_H
#define EAS_AUDIO_CARD_PRV_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/audio/audio.h>
#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable descriptor for one sound card (DT generation time). */
struct audio_card_config {
	const struct device *codec; /**< control port (codec_driver_ops) */
	const struct device *dai;   /**< data port (i2s_driver_ops)      */
};

/** Runtime state. */
struct audio_card_data {
	bool open;   /**< audio_open() succeeded and close() not yet */
	uint8_t dir; /**< directions the card was opened for         */
};

/** Card ops table implemented in card.c. */
extern const struct audio_card_ops audio_card_driver_ops;

/** Uniform device.init hook: validates the codec/DAI binding. */
int audio_card_device_init(struct device *dev);

/**
 * @brief Declare one sound card instance (rendered by the DT
 *        template; one "eas,audio-card" node each).
 */
#define AUDIO_CARD_DEFINE(node, dev_name, ...)                            \
	static const struct audio_card_config node##_cfg = {__VA_ARGS__}; \
	static struct audio_card_data node##_data;                        \
	struct device node = {                                            \
		.name = (dev_name),                                       \
		.api = &audio_card_driver_ops,                            \
		.config = &node##_cfg,                                    \
		.data = &node##_data,                                     \
		.init = audio_card_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_AUDIO_CARD_PRV_H */
