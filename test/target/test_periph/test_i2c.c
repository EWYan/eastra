/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief "i2c" shell command -- exercise the BSC I2C driver
 *
 * Run against the TMP105 temperature sensor QEMU attaches to BSC1
 * (i2c-bus.1) at address 0x48.  The TMP105 keeps a pointer register;
 * writing 0x00 selects the temperature register, whose two bytes hold
 * a 12-bit left-justified value in 0.0625 degC steps.
 *
 * The demo prints:
 *   - a probe of 0x48 (ACK, sensor present) and 0x49 (NACK, absent),
 *     showing the ERR bit distinguishing the two
 *   - the temperature read via a write-then-read transaction
 */

#include <eas/config.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <eas/device.h>
#include <eas/drivers/i2c.h>

#include <generated/dt_devices.h>
#include <errno.h>
#include <stdint.h>

#define TMP105_ADDR     0x48
#define TMP105_REG_TEMP 0x00

static void i2c_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;
	(void)argc;
	(void)argv;

	const struct device *dev = &DT_NODE_i2c1;

	/* Probe: zero-length transaction; ACK -> 0, NACK -> -ENODEV. */
	int rc = i2c_probe(dev, TMP105_ADDR);
	printk("probe 0x%02x: %s (%d)\n", TMP105_ADDR, rc == 0 ? "ACK" : "no ACK", rc);

	rc = i2c_probe(dev, TMP105_ADDR + 1);
	printk("probe 0x%02x: %s (%d)\n", TMP105_ADDR + 1, rc == 0 ? "ACK" : "no ACK", rc);

	/* Temperature: write the pointer register (0x00 = temp), then
	 * read the two data bytes. */
	uint8_t reg = TMP105_REG_TEMP;
	uint8_t data[2];

	rc = i2c_write_read(dev, TMP105_ADDR, &reg, sizeof(reg), data, sizeof(data));
	if (rc != 0) {
		printk("temp read failed: %d\n", rc);
		return;
	}

	/* 12-bit, left-justified in the 16-bit pair, 0.0625 degC/LSB,
	 * two's complement for negatives. */
	int16_t raw = (int16_t)(((uint16_t)data[0] << 8) | data[1]);
	raw >>= 4;
	int milli_c = (int)raw * 625; /* milli-degC, 6.25e-2 per LSB * 1000 */

	printk("temp: %d.%04d degC\n", milli_c / 1000, (milli_c < 0 ? -milli_c : milli_c) % 1000);
}

EAS_SHELL_CMD_ADD(i2c, i2c_cmd, "I2C: probe + TMP105 temperature on BSC1");
