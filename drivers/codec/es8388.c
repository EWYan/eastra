/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief ES8388 audio codec driver
 *
 * Control-port driver for the Everest ES8388 codec found on the
 * ALIENTEK Explorer board, where it hangs off the software I2C bus
 * at address 0x10.  The ES8388 control port is write-only: register
 * writes are single two-byte transactions ({register, value}); no
 * readback exists, so every knob is a blind write.
 *
 * The audio DATA path is I2S (see drivers/i2s) -- this driver only
 * shapes what the codec does with the stream: power, MCLK divider,
 * data format, output routing and volumes.
 *
 * The driver implements the generic codec_driver_ops (see
 * eas/drivers/codec.h); consumers speak codec_* to the device.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>
#include <eas/drivers/codec.h>
#include <eas/drivers/i2c.h>
#include <eas/thread.h>

#include "es8388_prv.h"

/** ES8388 register addresses used by the driver (write-only port). */
/*
 * ES8388 register map (control port is write-only; names follow the
 * function each register serves in this driver).  R23 (0x17) is the
 * DAC data-format register -- note dai_cfg() writes it via decimal
 * "23" in the ALIENTEK reference code.
 */
#define ES8388_REG_RESET     0x00u /* chip power mgmt: 0x80 reset, 0x06 ref on */
#define ES8388_REG_PWR_SEQ   0x01u /* chip power sequencing                    */
#define ES8388_REG_POWER     0x02u /* ADC/DAC power-down bits                  */
#define ES8388_REG_MIC_BIAS  0x03u /* mic bias control                         */
#define ES8388_REG_DAC_ROUT  0x04u /* DAC -> LOUT1/2, ROUT1/2 routing          */
#define ES8388_REG_MCLK_DIV  0x08u /* master/slave + MCLK/fs divider           */
#define ES8388_REG_ADC_GAIN  0x09u /* ADC L/R PGA gain                         */
#define ES8388_REG_ADC_INSEL 0x0Au /* ADC input channel select (LIN/RIN 1|2)   */
#define ES8388_REG_ADC_CTRL  0x0Cu /* ADC data selection + width               */
#define ES8388_REG_ADC_FS    0x0Du /* ADC MCLK/fs ratio                        */
#define ES8388_REG_ADC_DIG_L 0x10u /* ADC digital gain L                       */
#define ES8388_REG_ADC_DIG_R 0x11u /* ADC digital gain R                       */
#define ES8388_REG_ADC_ALC   0x12u /* ALC enable / max-min gain                */
#define ES8388_REG_DAC_CTRL  0x17u /* DAC data format + width                  */
#define ES8388_REG_DAC_FS    0x18u /* DAC MCLK/fs ratio                        */
#define ES8388_REG_DAC_DIG_L 0x1Au /* DAC digital gain L                       */
#define ES8388_REG_DAC_DIG_R 0x1Bu /* DAC digital gain R                       */
#define ES8388_REG_LOUT_MIX  0x27u /* L output mixer gain                      */
#define ES8388_REG_ROUT_MIX  0x2Au /* R output mixer gain                      */
#define ES8388_REG_LRC_MUX   0x2Bu /* LRC source select (DACLRC = ADCLRC)      */
#define ES8388_REG_LOUT1_VOL 0x2Eu /* headphone L volume (0..33)               */
#define ES8388_REG_ROUT1_VOL 0x2Fu /* headphone R volume                       */
#define ES8388_REG_LOUT2_VOL 0x30u /* speaker L volume                         */
#define ES8388_REG_ROUT2_VOL 0x31u /* speaker R volume                         */

static inline const struct es8388_config *cfg_of(const struct device *dev)
{
	return (const struct es8388_config *)dev->config;
}

static inline const struct device *bus_of(const struct device *dev)
{
	return ((struct es8388_data *)dev->data)->bus;
}

/** One register write: START, addr+WR, {reg, val}, STOP.
 *
 *  The control port occasionally NACKs a byte -- in particular in
 *  the burst right after the soft reset below -- and being
 *  write-only there is no way to detect the lost write later, so
 *  a NACK is retried a couple of times on the spot. */
static int es8388_write_reg(const struct device *dev, uint8_t reg, uint8_t val)
{
	uint8_t msg[2] = {reg, val};

	for (unsigned int attempt = 0;; attempt++) {
		int rc = i2c_write(bus_of(dev), cfg_of(dev)->addr, msg, sizeof(msg));

		if (rc != -EIO || attempt == 2)
			return rc;
	}
}

/** Power-up and default-path init sequence: reset, reference,
 *  16-bit I2S at MCLK/256, DAC path live but muted and routed
 *  nowhere yet. */
static const struct es8388_reg_write es8388_init_seq[] = {
	{ES8388_REG_RESET, 0x80},   /* soft reset                        */
	{ES8388_REG_RESET, 0x00},   /* ... release reset                 */
	{ES8388_REG_PWR_SEQ, 0x58}, /* power up sequencing               */
	{ES8388_REG_PWR_SEQ, 0x50},
	{ES8388_REG_POWER, 0xF3},
	{ES8388_REG_POWER, 0xF0},     /* ... partial power stages          */
	{ES8388_REG_MIC_BIAS, 0x09},  /* mic bias off                      */
	{ES8388_REG_RESET, 0x06},     /* reference 500k, bias on           */
	{ES8388_REG_DAC_ROUT, 0x00},  /* DAC power, no channel routing yet */
	{ES8388_REG_MCLK_DIV, 0x00},  /* slave mode, MCLK / fs = 256       */
	{ES8388_REG_LRC_MUX, 0x80},   /* DAC LRC = ADCLRC                  */
	{ES8388_REG_ADC_GAIN, 0x88},  /* ADC L/R PGA +24 dB                */
	{ES8388_REG_ADC_CTRL, 0x4C},  /* ADC: left data = left ADC, 16 bit */
	{ES8388_REG_ADC_FS, 0x02},    /* ADC fs = MCLK / 256               */
	{ES8388_REG_ADC_DIG_L, 0x00}, /* ADC digital gain min              */
	{ES8388_REG_ADC_DIG_R, 0x00},
	{ES8388_REG_DAC_CTRL, 0x18},  /* DAC: 16 bit, I2S                  */
	{ES8388_REG_DAC_FS, 0x02},    /* DAC fs = MCLK / 256               */
	{ES8388_REG_DAC_DIG_L, 0x00}, /* DAC digital gain min              */
	{ES8388_REG_DAC_DIG_R, 0x00},
	{ES8388_REG_LOUT_MIX, 0xB8}, /* L out volume                      */
	{ES8388_REG_ROUT_MIX, 0xB8}, /* R out volume                      */
};

int es8388_device_init(struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL || cfg_of(dev)->bus == NULL)
		return -1;

	((struct es8388_data *)dev->data)->bus = cfg_of(dev)->bus;

	dev->state = EAS_DEVICE_STATE_READY;
	return 0;
}

/** Power-up and default-path init: walk the init sequence, wait for
 *  the power stages to settle, then switch the DAC on (ADC off). */
static int es8388_codec_init(const struct device *dev)
{
	for (unsigned int i = 0; i < sizeof(es8388_init_seq) / sizeof(es8388_init_seq[0]); i++) {
		int rc = es8388_write_reg(dev, es8388_init_seq[i].reg, es8388_init_seq[i].val);

		if (rc != 0)
			return rc;
	}

	eas_thread_sleep(100); /* wait for the power stages to settle */
	return es8388_write_reg(dev, ES8388_REG_POWER, 0x0A); /* DAC on, ADC off */
}

static int es8388_power_cfg(const struct device *dev, bool dacen, bool adcen)
{
	uint8_t v = 0;

	v |= (!dacen) << 0;
	v |= (!adcen) << 1;
	v |= (!dacen) << 2;
	v |= (!adcen) << 3;
	return es8388_write_reg(dev, ES8388_REG_POWER, v);
}

static int es8388_output_route(const struct device *dev, bool out1, bool out2)
{
	uint8_t v = 0;

	v |= out1 * (3u << 4);
	v |= out2 * (3u << 2);
	return es8388_write_reg(dev, ES8388_REG_DAC_ROUT, v);
}

static int es8388_dai_cfg(const struct device *dev, uint8_t fmt, uint8_t width)
{
	/* fmt maps 1:1 onto DACCONTROL1 bits [2:1]; width onto [4:3]
	 * (0 = 24, 1 = 20, 2 = 18, 3 = 16, 4 = 32 bit). */
	return es8388_write_reg(dev, ES8388_REG_DAC_CTRL, (uint8_t)((fmt << 1) | (width << 3)));
}

static int es8388_input_route(const struct device *dev, bool input1, bool input2)
{
	/* R0A ADCINPUT: bits [6:4] select the L input, [2:0] the R
	 * input; 0 = LIN1/RIN1 (on-board mic on the Explorer board,
	 * per the ALIENTEK reference: es8388_input_cfg(0)), 5 =
	 * LIN2/RIN2 differential.  input1 maps to channel 1. */
	uint8_t v = (uint8_t)((input1 ? 0u : 5u) << 4) | (input1 ? 0u : 5u);

	(void)input2;
	return es8388_write_reg(dev, ES8388_REG_ADC_INSEL, v);
}

static int es8388_gain_cfg(const struct device *dev, uint8_t mode, uint8_t gain)
{
	/* CODEC_GAIN_FIXED mirrors the ALIENTEK es8388_mic_gain(): the
	 * L/R PGA (R09) takes 0..8, 3 dB/step, both nibbles the same.
	 * CODEC_GAIN_AGC mirrors es8388_alc_ctrl(3, 4, 4): stereo ALC
	 * (R18) with the datasheet's max/min gain nibbles, which is
	 * what lifts the quiet electret mic to a listenable level. */
	uint8_t g = gain & 0x0Fu;

	if (mode == CODEC_GAIN_FIXED) {
		if (g > 8u)
			return -EINVAL;
		return es8388_write_reg(dev, ES8388_REG_ADC_GAIN, (uint8_t)(g | (g << 4)));
	}

	int rc = es8388_write_reg(dev, ES8388_REG_ADC_ALC, (uint8_t)(3u << 6) | (4u << 3) | 4u);

	rc |= es8388_write_reg(dev, ES8388_REG_ADC_GAIN, 0x88); /* +24 dB headroom */
	return rc;
}

static int es8388_volume_set(const struct device *dev, unsigned int hp, unsigned int spk)
{
	/* The generic contract is 0..100 percent; the chip scale is
	 * 0..33 linear (bigger = louder), so map with rounding. */
	if (hp > 100u || spk > 100u)
		return -EINVAL;

	unsigned int hpr = (hp * 33u + 50u) / 100u;
	unsigned int spkr = (spk * 33u + 50u) / 100u;
	int rc = es8388_write_reg(dev, ES8388_REG_LOUT1_VOL, (uint8_t)hpr); /* headphone L */

	rc |= es8388_write_reg(dev, ES8388_REG_ROUT1_VOL, (uint8_t)hpr);  /* headphone R */
	rc |= es8388_write_reg(dev, ES8388_REG_LOUT2_VOL, (uint8_t)spkr); /* speaker L   */
	rc |= es8388_write_reg(dev, ES8388_REG_ROUT2_VOL, (uint8_t)spkr); /* speaker R   */
	return rc;
}

const struct codec_driver_ops es8388_codec_ops = {
	.init = es8388_codec_init,
	.power_cfg = es8388_power_cfg,
	.dai_cfg = es8388_dai_cfg,
	.output_route = es8388_output_route,
	.input_route = es8388_input_route,
	.gain_cfg = es8388_gain_cfg,
	.volume_set = es8388_volume_set,
};
