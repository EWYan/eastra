/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Direct-memory-access driver API
 *
 * A per-stream programming interface in the shape of Zephyr's
 * dma_config()/dma_start(), scaled down to this kernel's device
 * model: one devicetree instance per DMA controller, streams
 * addressed by number, one transfer descriptor at a time (no block
 * lists, no channel allocator, no suspend/resume).
 *
 * The flow of every transfer is the same:
 *
 *   dma_config(dev, stream, &cfg)   once: direction, handshake
 *                                   channel, widths, increments,
 *                                   priority, ring mode, and an
 *                                   optional completion callback
 *   dma_start(dev, stream,          per transfer: source and
 *            src, dst, len)         destination addresses and the
 *                                   length in transfer-width units
 *   ... dma_get_status() to poll, or wait for the callback ...
 *   dma_stop(dev, stream)           when done early or on error
 *
 * A configured callback fires from interrupt context at transfer
 * completion (and on errors); without one, the caller polls
 * @ref dma_get_status() -- the driver keeps the completion
 * interrupt masked.
 *
 * NuttX-style cyclic transfers (audio rings) are covered by the
 * ring flag in @ref dma_config: the stream wraps without CPU
 * attention, and half/complete positions can be watched through
 * @ref dma_get_status().
 */

#ifndef EAS_DRIVERS_DMA_H
#define EAS_DRIVERS_DMA_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Transfer direction. */
enum dma_direction {
	DMA_MEM_TO_MEM = 0, /**< Buffer to buffer (DMA2 only on STM32F4). */
	DMA_MEM_TO_DEV = 1, /**< Memory reads, peripheral-register writes. */
	DMA_DEV_TO_MEM = 2, /**< Peripheral-register reads, memory writes. */
};

/** Unit of one transfer on either side. */
enum dma_width {
	DMA_WIDTH_BYTE = 0,      /**< 8 bits.  */
	DMA_WIDTH_HALF_WORD = 1, /**< 16 bits. */
	DMA_WIDTH_WORD = 2,      /**< 32 bits. */
};

struct dma_status;

/**
 * Transfer-completion callback.  Runs in interrupt context; keep it
 * short.  @p status is 0 on completion, a negative errno on a
 * transfer error.
 */
typedef void (*dma_callback_t)(const struct device *dev, uint8_t stream, int status,
			       void *user_data);

/** Per-stream transfer configuration. */
struct dma_config {
	/** Completion/error callback (NULL keeps the completion
	 *  interrupt masked and the caller polling). */
	dma_callback_t callback;
	void *user_data;

	enum dma_direction direction;

	/** Handshake channel selecting the peripheral (STM32 CHSEL,
	 *  0..7); ignored for memory-to-memory. */
	uint8_t channel;

	/** Bus arbitration priority, 0 (lowest) .. 3 (highest). */
	uint8_t priority;

	/** Auto-increment the memory address (single-buffer mode:
	 *  almost always true). */
	bool mem_inc;
	/** Auto-increment the peripheral address (true only for
	 *  peripheral-to-memory into a buffer, e.g. a receive queue). */
	bool dev_inc;

	enum dma_width mem_width;
	enum dma_width dev_width;

	/** Ring mode: the stream wraps to the buffer start without CPU
	 *  attention (audio-style double duty with the callback). */
	bool circular;
};

/** Live stream state. */
struct dma_status {
	/** Stream enabled and transfer not yet complete. */
	bool busy;
	/** Transfers still outstanding (in width units). */
	uint32_t pending_length;
};

/**
 * Driver ops table published in @c device.api.  Streams are the
 * controller's own indices (0..7 on the STM32F4 DMA blocks).
 */
struct dma_driver_ops {
	int (*config)(const struct device *dev, uint8_t stream, const struct dma_config *cfg);
	int (*start)(const struct device *dev, uint8_t stream, uintptr_t src, uintptr_t dst,
		     uint32_t len);
	int (*start_cyclic)(const struct device *dev, uint8_t stream, uintptr_t periph,
			    uintptr_t buf0, uintptr_t buf1, uint32_t len);
	int (*stop)(const struct device *dev, uint8_t stream);
	int (*get_status)(const struct device *dev, uint8_t stream, struct dma_status *status);
};

/** Fetch the DMA ops table attached to a device (NULL-safe). */
static inline const struct dma_driver_ops *dma_ops(const struct device *dev)
{
	return dev ? (const struct dma_driver_ops *)dev->api : NULL;
}

/**
 * @brief Configure one stream (kept across transfers until
 *        reconfigured).
 *
 * @return 0, or a negative errno (bad stream/channel, active
 *         stream).
 */
static inline int dma_config(const struct device *dev, uint8_t stream, const struct dma_config *cfg)
{
	const struct dma_driver_ops *ops = dma_ops(dev);

	if (ops == NULL || ops->config == NULL)
		return -ENOSYS;
	return ops->config(dev, stream, cfg);
}

/**
 * @brief Program one transfer onto a configured stream and enable
 *        it.
 *
 * @param src Source address (memory buffer, or the peripheral data
 *            register for DEV_TO_MEM).
 * @param dst Destination address (peripheral data register for
 *            MEM_TO_DEV, or the buffer for DEV_TO_MEM).
 * @param len Transfer length in units of the configured width.
 * @return 0, or a negative errno.
 */
static inline int dma_start(const struct device *dev, uint8_t stream, uintptr_t src, uintptr_t dst,
			    uint32_t len)
{
	const struct dma_driver_ops *ops = dma_ops(dev);

	if (ops == NULL || ops->start == NULL)
		return -ENOSYS;
	return ops->start(dev, stream, src, dst, len);
}

/**
 * @brief Disable a stream (aborting a transfer in flight).
 *
 * @return 0, or a negative errno.
 */
static inline int dma_stop(const struct device *dev, uint8_t stream)
{
	const struct dma_driver_ops *ops = dma_ops(dev);

	if (ops == NULL || ops->stop == NULL)
		return -ENOSYS;
	return ops->stop(dev, stream);
}

/**
 * @brief Program a two-buffer ring onto a configured stream and
 *        enable it.
 *
 * The controller alternates between @p buf0 and @p buf1 (each
 * @p len width units) without CPU attention -- audio-style
 * ping-pong.  A configured callback fires at every buffer
 * boundary; the callback context cannot see which buffer just
 * completed, so consumers track the toggle in their user data
 * (start with buf0 and flip on every callback).
 *
 * @param periph Peripheral data register (the non-memory side,
 *               either direction).
 * @param buf0 First ring buffer (memory side).
 * @param buf1 Second ring buffer (same size).
 * @param len Transfers per buffer, in width units.
 * @return 0, or a negative errno.
 */
static inline int dma_start_cyclic(const struct device *dev, uint8_t stream, uintptr_t periph,
				   uintptr_t buf0, uintptr_t buf1, uint32_t len)
{
	const struct dma_driver_ops *ops = dma_ops(dev);

	if (ops == NULL || ops->start_cyclic == NULL)
		return -ENOSYS;
	return ops->start_cyclic(dev, stream, periph, buf0, buf1, len);
}

/**
 * @brief Query a stream's live state.
 *
 * @return 0, or a negative errno.
 */
static inline int dma_get_status(const struct device *dev, uint8_t stream,
				 struct dma_status *status)
{
	const struct dma_driver_ops *ops = dma_ops(dev);

	if (ops == NULL || ops->get_status == NULL)
		return -ENOSYS;
	return ops->get_status(dev, stream, status);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_DMA_H */
