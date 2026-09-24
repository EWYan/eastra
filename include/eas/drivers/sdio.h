/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief SD card host drivers (drivers/sdio) -- the driver layer
 *
 * The device-class API of the SD stack, the uart.h pattern: host
 * drivers under drivers/sdio fill in @ref sd_driver_ops, attach
 * it to their device instance and embed a card context; consumers
 * (samples, a future FATFS port's disk layer) call the wrappers
 * below -- 512-byte LBA semantics, exactly what FATFS's
 * disk_read()/disk_write() expect.
 *
 * What a host implements underneath is the bus-agnostic host
 * contract (@ref sd_host_ops, whose types are shared through
 * <eas/sd/sd.h>, the subsystem layer): a native SDIO controller
 * and a bit-banged SPI-mode host both plug into the same card
 * protocol (subsys/sd) through it -- and any mix of them runs
 * side by side, because hosts may even share one card slot (the
 * pins are claimed per session, at each bring-up's first
 * set_clock).
 *
 * Hosts under drivers/sdio:
 *
 *   - sdio_stm32.c   the native SDIO controller (F4 SDIO block,
 *                    polled FIFO transfers)
 *   - sdio_spi.c     an SPI-mode host bit-banged on plain GPIO
 *                    pins (the card slot's CLK/CMD/DAT0/DAT3)
 */

#ifndef EAS_DRIVERS_SDIO_H
#define EAS_DRIVERS_SDIO_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>
#include <eas/sd/sd.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Driver ops table.  Hooks may be NULL when the instance (or
 *  driver) lacks a capability; the wrappers return @c -ENOSYS.
 *  Each hook typically delegates to the matching card-protocol
 *  entry point (sd_card_init etc., <eas/sd/sd.h>). */
struct sd_driver_ops {
	/** @brief Run the card identification/initialization
	 *         sequence.  @return 0 or a negative errno
	 *         (-ENODEV when no card answers). */
	int (*card_init)(const struct device *dev);

	/** @brief Fill @p info with the card's identification and
	 *         geometry (card must be initialized first). */
	int (*get_info)(const struct device *dev, struct sd_card_info *info);

	/** @brief Read @p count 512-byte blocks starting at LBA
	 *         @p start into @p buf. */
	int (*read_blocks)(const struct device *dev, uint8_t *buf, uint32_t start, uint32_t count);

	/** @brief Write @p count 512-byte blocks from @p buf at
	 *         LBA @p start.  Destructive: no erase guards. */
	int (*write_blocks)(const struct device *dev, const uint8_t *buf, uint32_t start,
			    uint32_t count);
};

/** Fetch the SD card ops table attached to a device (NULL-safe). */
static inline const struct sd_driver_ops *sd_ops(const struct device *dev)
{
	return dev ? (const struct sd_driver_ops *)dev->api : NULL;
}

/** @brief Run the card bring-up sequence. */
static inline int sd_init(const struct device *dev)
{
	const struct sd_driver_ops *ops = sd_ops(dev);

	if (ops == NULL || ops->card_init == NULL)
		return -ENOSYS;
	return ops->card_init(dev);
}

/** @brief Fill @p info with card identification and geometry. */
static inline int sd_get_info(const struct device *dev, struct sd_card_info *info)
{
	const struct sd_driver_ops *ops = sd_ops(dev);

	if (ops == NULL || ops->get_info == NULL)
		return -ENOSYS;
	return ops->get_info(dev, info);
}

/** @brief Read @p count 512-byte blocks from LBA @p start. */
static inline int sd_read_blocks(const struct device *dev, uint8_t *buf, uint32_t start,
				 uint32_t count)
{
	const struct sd_driver_ops *ops = sd_ops(dev);

	if (ops == NULL || ops->read_blocks == NULL)
		return -ENOSYS;
	return ops->read_blocks(dev, buf, start, count);
}

/** @brief Write @p count 512-byte blocks at LBA @p start. */
static inline int sd_write_blocks(const struct device *dev, const uint8_t *buf, uint32_t start,
				  uint32_t count)
{
	const struct sd_driver_ops *ops = sd_ops(dev);

	if (ops == NULL || ops->write_blocks == NULL)
		return -ENOSYS;
	return ops->write_blocks(dev, buf, start, count);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_SDIO_H */
