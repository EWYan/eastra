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
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/device.h>
#include <eas/drivers/es8388.h>
#include <eas/drivers/i2c.h>
#include <eas/thread.h>

#include <generated/dt_devices.h>

#include "es8388_prv.h"

/** Resolve the I2C bus device from the DT "bus" property. */
static const struct device *bus_dev(const char *bus)
{
#ifdef DT_I2C1
	if (strcmp(bus, "i2c1") == 0)
		return DT_I2C1;
#endif
#ifdef DT_I2C2
	if (strcmp(bus, "i2c2") == 0)
		return DT_I2C2;
#endif
	return NULL;
}

static inline const struct es8388_config *cfg_of(const struct device *dev)
{
	return (const struct es8388_config *)dev->config;
}

static inline const struct device *bus_of(const struct device *dev)
{
	return ((struct es8388_data *)dev->data)->bus;
}

/** One register write: START, addr+WR, {reg, val}, STOP. */
static int es8388_write_reg(const struct device *dev, uint8_t reg, uint8_t val)
{
	uint8_t msg[2] = {reg, val};

	return i2c_write(bus_of(dev), cfg_of(dev)->addr, msg, sizeof(msg));
}

int es8388_device_init(const struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL)
		return -1;

	const struct device *bus = bus_dev(cfg_of(dev)->bus);

	if (bus == NULL)
		return -1;

	((struct es8388_data *)dev->data)->bus = bus;

	((struct device *)dev)->state = EAS_DEVICE_STATE_READY;
	return 0;
}

int es8388_init(const struct device *dev)
{
	static const struct {
		uint8_t reg;
		uint8_t val;
	} init_seq[] = {
		{0x00, 0x80},                             /* reset the chip                    */
		{0x00, 0x00},                             /* ... release reset                 */
		{0x01, 0x58},                             /* power up sequencing               */
		{0x01, 0x50}, {0x02, 0xF3}, {0x02, 0xF0}, /* ... partial power stages          */
		{0x03, 0x09},                             /* mic bias off                      */
		{0x00, 0x06},                             /* reference 500k, bias on           */
		{0x04, 0x00},                             /* DAC power, no channel routing yet */
		{0x08, 0x00},                             /* slave mode, MCLK / fs = 256       */
		{0x2B, 0x80},                             /* DAC LRC = ADCLRC                  */
		{0x09, 0x88},                             /* ADC L/R PGA +24 dB                */
		{0x0C, 0x4C},                             /* ADC: left data = left ADC, 16 bit */
		{0x0D, 0x02},                             /* ADC fs = MCLK / 256               */
		{0x10, 0x00},                             /* ADC digital gain min              */
		{0x11, 0x00}, {0x17, 0x18},               /* DAC: 16 bit, I2S                  */
		{0x18, 0x02},                             /* DAC fs = MCLK / 256               */
		{0x1A, 0x00},                             /* DAC digital gain min              */
		{0x1B, 0x00}, {0x27, 0xB8},               /* L out volume                      */
		{0x2A, 0xB8},                             /* R out volume                      */
	};

	for (unsigned int i = 0; i < sizeof(init_seq) / sizeof(init_seq[0]); i++) {
		int rc = es8388_write_reg(dev, init_seq[i].reg, init_seq[i].val);

		if (rc != 0)
			return rc;
	}

	eas_thread_sleep(100);                    /* wait for the power stages to settle */
	return es8388_write_reg(dev, 0x02, 0x0A); /* DAC on, ADC off */
}

int es8388_adda_cfg(const struct device *dev, bool dacen, bool adcen)
{
	uint8_t v = 0;

	v |= (!dacen) << 0;
	v |= (!adcen) << 1;
	v |= (!dacen) << 2;
	v |= (!adcen) << 3;
	return es8388_write_reg(dev, 0x02, v);
}

int es8388_output_cfg(const struct device *dev, bool out1, bool out2)
{
	uint8_t v = 0;

	v |= out1 * (3u << 4);
	v |= out2 * (3u << 2);
	return es8388_write_reg(dev, 0x04, v);
}

int es8388_i2s_cfg(const struct device *dev, uint8_t fmt, uint8_t len)
{
	/* fmt: 0 = I2S, 1 = MSB, 2 = LSB, 3 = PCM/DSP
	 * len: 0 = 24, 1 = 20, 2 = 18, 3 = 16, 4 = 32 bit */
	return es8388_write_reg(dev, 23, (uint8_t)((fmt << 1) | (len << 3)));
}

int es8388_volume_set(const struct device *dev, uint8_t hp, uint8_t spk)
{
	if (hp > 33u || spk > 33u)
		return -EINVAL;

	int rc = es8388_write_reg(dev, 0x2E, hp); /* LOUT1 (headphone L) */

	rc |= es8388_write_reg(dev, 0x2F, hp);  /* ROUT1 (headphone R) */
	rc |= es8388_write_reg(dev, 0x30, spk); /* LOUT2 (speaker L)   */
	rc |= es8388_write_reg(dev, 0x31, spk); /* ROUT2 (speaker R)   */
	return rc;
}
