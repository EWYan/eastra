/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief SD card block device API
 *
 * The public consumer API of the SD stack: 512-byte block
 * semantics, exactly what a FATFS port's disk_read()/
 * disk_write() would call.
 *
 *   - @ref SD_CARD_init() run the card bring-up (through
 *     whichever host the board wired)
 *   - @ref sdio_get_info() card type, IDs and geometry
 *   - @ref sdio_read_blocks()/sdio_write_blocks() block I/O
 *
 * The implementation is layered (see <eas/sd.h>): a
 * controller-agnostic card protocol (subsys/sd) over a host
 * contract that host drivers (drivers/sdio: native SDIO
 * controller, bit-banged SPI mode) implement on their hardware.
 * Consumers only ever need this header.
 */

#ifndef EAS_DRIVERS_SDIO_H
#define EAS_DRIVERS_SDIO_H

#include <errno.h>
#include <stdint.h>

#include <eas/device.h>
#include <eas/sd.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Driver ops table.  Hooks may be NULL when the instance (or
 *  driver) lacks a capability; the wrappers return @c -ENOSYS. */
struct sdio_driver_ops {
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

/** Fetch the SDIO ops table attached to a device (NULL-safe). */
static inline const struct sdio_driver_ops *sdio_ops(const struct device *dev)
{
	return dev ? (const struct sdio_driver_ops *)dev->api : NULL;
}

/** @brief Run the card bring-up sequence. */
static inline int SD_CARD_init(const struct device *dev)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->card_init == NULL)
		return -ENOSYS;
	return ops->card_init(dev);
}

/** @brief Fill @p info with card identification and geometry. */
static inline int sdio_get_info(const struct device *dev, struct sd_card_info *info)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->get_info == NULL)
		return -ENOSYS;
	return ops->get_info(dev, info);
}

/** @brief Read @p count 512-byte blocks from LBA @p start. */
static inline int sdio_read_blocks(const struct device *dev, uint8_t *buf, uint32_t start,
				   uint32_t count)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->read_blocks == NULL)
		return -ENOSYS;
	return ops->read_blocks(dev, buf, start, count);
}

/** @brief Write @p count 512-byte blocks at LBA @p start. */
static inline int sdio_write_blocks(const struct device *dev, const uint8_t *buf, uint32_t start,
				    uint32_t count)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->write_blocks == NULL)
		return -ENOSYS;
	return ops->write_blocks(dev, buf, start, count);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_SDIO_H */
