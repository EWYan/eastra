/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief ES8388 audio codec
 *
 * Register-level control of the Everest ES8388 codec over its I2C
 * control port (write-only -- no register readback exists).  The
 * audio data itself flows through an I2S controller; this driver
 * only shapes the codec side: power sequencing, data format, output
 * routing and volumes.
 */

#ifndef EAS_DRIVERS_ES8388_H
#define EAS_DRIVERS_ES8388_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Run the power-up and default-path init sequence.
 *
 * Resets the chip, brings up the reference/DAC power stages,
 * selects 16-bit I2S data at MCLK/256, and enables the DAC path
 * with outputs muted at minimum digital gain.
 *
 * @return 0 on success, negative errno on an I2C failure.
 */
int es8388_init(const struct device *dev);

/**
 * @brief Power the DAC and/or ADC paths.
 */
int es8388_adda_cfg(const struct device *dev, bool dacen, bool adcen);

/**
 * @brief Route the DAC to output channels 1 (headphone) / 2 (speaker).
 */
int es8388_output_cfg(const struct device *dev, bool out1, bool out2);

/**
 * @brief Select the I2S data format and length.
 *
 * @param fmt 0 = I2S (Philips), 1 = MSB, 2 = LSB, 3 = PCM/DSP.
 * @param len 0 = 24, 1 = 20, 2 = 18, 3 = 16, 4 = 32 bits.
 */
int es8388_i2s_cfg(const struct device *dev, uint8_t fmt, uint8_t len);

/**
 * @brief Set headphone (OUT1) and speaker (OUT2) volumes.
 *
 * @param hp  Headphone volume, 0..33.
 * @param spk Speaker volume, 0..33.
 */
int es8388_volume_set(const struct device *dev, uint8_t hp, uint8_t spk);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_ES8388_H */
