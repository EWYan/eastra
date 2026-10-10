/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Generic inter-processor communication (IPC) API
 *
 * A thin signal-oriented abstraction over the hardware mailbox an
 * SoC provides between its cores (on the nRF5340: the IPC
 * peripheral).  Channels carry doorbell events only; bulk data
 * belongs to shared RAM protocols peers agree on themselves (see
 * the Bluetooth subsystem's RPMsg transport).
 *
 * Drivers publish an ops table in @c device.api; consumers speak
 * only to @c struct device, resolved through devicetree.
 */

#ifndef EAS_DRIVERS_IPC_H
#define EAS_DRIVERS_IPC_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Channel callback signature.
 *
 * Invoked in ISR context with interrupts of the same priority
 * masked; keep it short and defer work to a thread.
 *
 * @param dev     IPC device that received the signal.
 * @param channel Channel the signal arrived on.
 * @param user_data Opaque argument given at subscribe time.
 */
typedef void (*ipc_callback_t)(const struct device *dev, unsigned int channel, void *user_data);

/** Driver ops table. */
struct ipc_driver_ops {
	/** Pulse the doorbell on @p channel (ISR-safe). */
	void (*signal)(const struct device *dev, unsigned int channel);

	/**
	 * Register (cb != NULL) or remove (cb == NULL) the channel
	 * callback; registering also enables the channel's receive
	 * interrupt.
	 */
	int (*subscribe)(const struct device *dev, unsigned int channel, ipc_callback_t cb,
			 void *user_data);

	/**
	 * Release the peer processor of this link from reset, when
	 * the driver controls it.  The peer starts booting as soon
	 * as this returns; callers sharing memory with the peer must
	 * have published it fully first.
	 */
	int (*release_peer)(const struct device *dev);
};

static inline const struct ipc_driver_ops *ipc_ops(const struct device *dev)
{
	return dev ? (const struct ipc_driver_ops *)dev->api : NULL;
}

/**
 * @brief Pulse a channel doorbell towards the peer core.
 *
 * Callable from thread and ISR context.
 */
static inline void ipc_signal(const struct device *dev, unsigned int channel)
{
	const struct ipc_driver_ops *ops = ipc_ops(dev);

	if (ops && ops->signal)
		ops->signal(dev, channel);
}

/**
 * @brief Subscribe to (or unsubscribe from) a channel.
 *
 * @return 0 on success, -ENOSYS when the driver has no subscribe
 *         hook, -EINVAL on a bad channel.
 */
static inline int ipc_subscribe(const struct device *dev, unsigned int channel, ipc_callback_t cb,
				void *user_data)
{
	const struct ipc_driver_ops *ops = ipc_ops(dev);

	if (ops == NULL || ops->subscribe == NULL)
		return -ENOSYS;
	return ops->subscribe(dev, channel, cb, user_data);
}

/**
 * @brief Release the peer core of this link from reset.
 *
 * Optional op: drivers that do not control peer power return
 * -ENOSYS.  The peer starts booting immediately -- shared memory
 * it expects must already be initialized (the Bluetooth RPMsg
 * transport relies on this ordering after a warm reset).
 *
 * @return 0 on success, -ENOSYS when the driver has no
 *         release_peer hook.
 */
static inline int ipc_release_peer(const struct device *dev)
{
	const struct ipc_driver_ops *ops = ipc_ops(dev);

	if (ops == NULL || ops->release_peer == NULL)
		return -ENOSYS;
	return ops->release_peer(dev);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_IPC_H */
