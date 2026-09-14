/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 GPIO bit-bang (software) I2C driver
 *
 * Master-mode I2C over two GPIO pins, plugged into the generic
 * @ref i2c_driver_ops abstraction.  The transaction sequences follow
 * ALIENTEK's proven software-I2C timing for the Explorer board,
 * whose I2C devices (24C02 EEPROM and, per the board manual, a
 * 3-axis magnetometer and an audio codec) hang off two GPIO pins
 * rather than the hardware controller.
 *
 * Pin model (mirrors the ALIENTEK demo):
 *   - SCL: push-pull output, driven by the master (single-master
 *     bus; no clock stretching is supported by design).
 *   - SDA: open-drain output -- driving 0 pulls the line low,
 *     driving 1 releases it to the pull-up, and the level can then
 *     be read back for ACK detection.
 *
 * Why software: on the F407-compatible clone populating the board
 * the hardware I2C1 block starts a transfer (SB sets) but then
 * holds SCL low forever -- the transfer never reaches the 9th
 * clock.  GPIO-timed transactions on the same pins complete
 * flawlessly, so the board instances this driver instead.
 *
 * The pins are configured at init (this driver owns them while
 * bound): both pulled up, SCL push-pull, SDA open-drain.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/gpio.h>
#include <eas/drivers/i2c.h>

#include <generated/dt_devices.h>

#include "i2c_soft_stm32_prv.h"

/* ---------------- helpers ----------------------------------------- */

static inline const struct i2c_soft_stm32_config *cfg_of(const struct device *dev)
{
	return (const struct i2c_soft_stm32_config *)dev->config;
}

/** Resolve the GPIO bank device from the DT "bank" letter. */
static const struct device *bank_dev(const char *letter)
{
	if (letter == NULL || letter[0] == '\0')
		return NULL;
#ifdef DT_GPIOA
	if (letter[0] == 'A')
		return DT_GPIOA;
#endif
#ifdef DT_GPIOB
	if (letter[0] == 'B')
		return DT_GPIOB;
#endif
#ifdef DT_GPIOC
	if (letter[0] == 'C')
		return DT_GPIOC;
#endif
#ifdef DT_GPIOD
	if (letter[0] == 'D')
		return DT_GPIOD;
#endif
#ifdef DT_GPIOE
	if (letter[0] == 'E')
		return DT_GPIOE;
#endif
#ifdef DT_GPIOF
	if (letter[0] == 'F')
		return DT_GPIOF;
#endif
#ifdef DT_GPIOG
	if (letter[0] == 'G')
		return DT_GPIOG;
#endif
	return NULL;
}

static void delay_half(const struct device *dev)
{
	const struct i2c_soft_stm32_config *cfg = cfg_of(dev);

	for (volatile unsigned int i = 0; i < cfg->delay; i++)
		;
}

static void scl(const struct device *dev, bool v)
{
	gpio_set(bank_dev(cfg_of(dev)->bank), cfg_of(dev)->scl, v);
}

static void sda(const struct device *dev, bool v)
{
	gpio_set(bank_dev(cfg_of(dev)->bank), cfg_of(dev)->sda, v);
}

static bool sda_read(const struct device *dev)
{
	return gpio_get(bank_dev(cfg_of(dev)->bank), cfg_of(dev)->sda) != 0;
}

/* ---------------- bus primitives (ALIENTEK sequence) --------------- */

static void i2c_start(const struct device *dev)
{
	sda(dev, true);
	scl(dev, true);
	delay_half(dev);
	sda(dev, false); /* START: SDA falls while SCL is high */
	delay_half(dev);
	scl(dev, false); /* hold the bus */
	delay_half(dev);
}

static void i2c_stop(const struct device *dev)
{
	sda(dev, false);
	delay_half(dev);
	scl(dev, true);
	delay_half(dev);
	sda(dev, true); /* STOP: SDA rises while SCL is high */
	delay_half(dev);
}

/** Shift out one byte; returns 0 ACKed, -EIO NACKed. */
static int i2c_send_byte(const struct device *dev, uint8_t b)
{
	for (unsigned int t = 0; t < 8u; t++) {
		sda(dev, (b & 0x80u) != 0);
		delay_half(dev);
		scl(dev, true);
		delay_half(dev);
		scl(dev, false);
		b <<= 1;
	}
	sda(dev, true); /* release SDA for the ACK slot */
	delay_half(dev);

	scl(dev, true);
	delay_half(dev);
	int nack = sda_read(dev) ? -EIO : 0;
	scl(dev, false);
	delay_half(dev);
	return nack;
}

/** Read one byte; ACK it when @p ack is true, NACK the last byte. */
static uint8_t i2c_read_byte(const struct device *dev, bool ack)
{
	uint8_t v = 0;

	sda(dev, true); /* release SDA: the slave drives */
	for (unsigned int t = 0; t < 8u; t++) {
		v <<= 1;
		scl(dev, true);
		delay_half(dev);
		if (sda_read(dev))
			v |= 1u;
		scl(dev, false);
		delay_half(dev);
	}

	sda(dev, ack);
	delay_half(dev);
	scl(dev, true);
	delay_half(dev);
	scl(dev, false);
	delay_half(dev);
	sda(dev, true);
	return v;
}

/* ---------------- init -------------------------------------------- */

int i2c_soft_stm32_device_init(const struct device *dev)
{
	if (dev == NULL || cfg_of(dev) == NULL)
		return -1;

	const struct i2c_soft_stm32_config *cfg = cfg_of(dev);
	const struct device *bank = bank_dev(cfg->bank);

	if (bank == NULL || cfg->scl >= 16u || cfg->sda >= 16u || cfg->scl == cfg->sda)
		return -1;

	/* SCL: push-pull output (single master, we always drive it).
	 * SDA: open-drain output -- drive low, or release high and
	 * read the line (ACK detection). */
	gpio_config(bank, cfg->scl, GPIO_DIR_OUTPUT, GPIO_PULL_UP);
	gpio_config(bank, cfg->sda, GPIO_DIR_OUTPUT, GPIO_PULL_UP);
	gpio_set_open_drain(bank, cfg->sda, true);

	/* Bus idle, then release any slave wedged by earlier traffic. */
	sda(dev, true);
	scl(dev, true);
	delay_half(dev);
	i2c_stop(dev);

	((struct device *)dev)->state = EAS_DEVICE_STATE_READY;
	return 0;
}

/* ---------------- ops --------------------------------------------- */

static int i2c_soft_stm32_write(const struct device *dev, uint8_t addr, const uint8_t *buf,
				size_t len)
{
	if (buf == NULL && len != 0)
		return -EINVAL;

	i2c_start(dev);
	int rc = i2c_send_byte(dev, (uint8_t)(addr << 1));

	if (rc == 0) {
		for (size_t i = 0; i < len; i++) {
			rc = i2c_send_byte(dev, buf[i]);
			if (rc != 0)
				break;
		}
	}
	i2c_stop(dev);
	return rc;
}

static int i2c_soft_stm32_read(const struct device *dev, uint8_t addr, uint8_t *buf, size_t len)
{
	if (buf == NULL || len == 0)
		return -EINVAL;

	i2c_start(dev);
	int rc = i2c_send_byte(dev, (uint8_t)((addr << 1) | 1u));

	if (rc == 0) {
		for (size_t i = 0; i < len; i++)
			buf[i] = i2c_read_byte(dev, i + 1u < len);
	}
	i2c_stop(dev);
	return rc;
}

static int i2c_soft_stm32_write_read(const struct device *dev, uint8_t addr, const uint8_t *wbuf,
				     size_t wlen, uint8_t *rbuf, size_t rlen)
{
	int rc = i2c_soft_stm32_write(dev, addr, wbuf, wlen);

	if (rc != 0)
		return rc;
	return i2c_soft_stm32_read(dev, addr, rbuf, rlen);
}

static int i2c_soft_stm32_probe(const struct device *dev, uint8_t addr)
{
	i2c_start(dev);
	int rc = i2c_send_byte(dev, (uint8_t)(addr << 1));

	i2c_stop(dev);
	return (rc != 0) ? -ENODEV : 0;
}

/* ---------------- ops table --------------------------------------- */

const struct i2c_driver_ops i2c_soft_stm32_driver_ops = {
	.write = i2c_soft_stm32_write,
	.read = i2c_soft_stm32_read,
	.write_read = i2c_soft_stm32_write_read,
	.probe = i2c_soft_stm32_probe,
};
