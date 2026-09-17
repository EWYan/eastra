/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Generic static-memory (FSMC NORSRAM) driver API
 *
 * A controller instance maps one bank of the NORSRAM interface as
 * flat linear memory in the CPU address space: reads and writes are
 * ordinary loads/stores, so the driver's job is only bring-up (the
 * bank select and the bus timings) and publishing the mapped base
 * and size.  Consumers dereference memory through
 * sram_mem_base()/sram_mem_size().
 *
 * RCC gates and the pin muxing belong to the board bring-up, like
 * the I2S one.
 */

#ifndef EAS_DRIVERS_SRAM_H
#define EAS_DRIVERS_SRAM_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Instance config, published by the device-tree generated glue
 * (shared with the driver's prv header) -- exposed here so the
 * inline accessors can reach the mapped window without a call.
 */
struct sram_stm32_config {
	uintptr_t base; /**< CPU address the bank is mapped at    */
	size_t size;    /**< Window size in bytes                 */
};

/** Driver ops table (bank bring-up; access is plain memory). */
struct sram_driver_ops {
	/** @brief Enable the bank: map the memory into the address
	 *         space with the configured timings. */
	int (*enable)(const struct device *dev);
};

/** Fetch the sram ops table attached to a device (NULL-safe). */
static inline const struct sram_driver_ops *sram_ops(const struct device *dev)
{
	return dev ? (const struct sram_driver_ops *)dev->api : NULL;
}

/** Mapped base address of the memory behind @p dev (NULL-safe). */
static inline uintptr_t sram_mem_base(const struct device *dev)
{
	return dev && dev->config ? ((const struct sram_stm32_config *)dev->config)->base : 0;
}

/** Mapped size in bytes of the memory behind @p dev (NULL-safe). */
static inline size_t sram_mem_size(const struct device *dev)
{
	return dev && dev->config ? ((const struct sram_stm32_config *)dev->config)->size : 0;
}

/** @brief Enable the bank (map the memory, timings applied). */
static inline int sram_enable(const struct device *dev)
{
	const struct sram_driver_ops *ops = sram_ops(dev);

	if (ops == NULL || ops->enable == NULL)
		return -ENOSYS;
	return ops->enable(dev);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_SRAM_H */
