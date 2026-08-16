/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network device (L2/hardware) abstraction
 *
 * A @c struct net_dev represents a network hardware device (e.g. an
 * Ethernet NIC) as seen by the stack: the MAC address, MTU, driver
 * flags, and the owning @c struct device handle (whose ops the stack
 * calls for TX -- see <eas/drivers/ethernet.h>).  One or more @c
 * struct net_if instances (protocol-layer interfaces with IP
 * configuration) can be bound to a single net_dev.
 */

#ifndef NET_NET_DEV_H
#define NET_NET_DEV_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include <eas/device.h>
#include <eas/net/err.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Ethernet MAC address length in bytes. */
#define NET_DEV_MAC_LEN 6u

/** Maximum hardware address length (for future non-Ethernet links). */
#define NET_DEV_MAX_HWADDR_LEN 6u

/** net_dev flags */
#define NET_DEV_FLAG_BROADCAST 0x02u
#define NET_DEV_FLAG_LINK_UP   0x04u
#define NET_DEV_FLAG_ETHARP    0x08u
#define NET_DEV_FLAG_ETHERNET  0x10u

struct net_dev;

struct net_dev {
    uint8_t hwaddr[NET_DEV_MAX_HWADDR_LEN];
    uint8_t hwaddr_len;
    uint16_t mtu;
    uint8_t flags;
    const struct device *dev; /**< Owning device (ops-based driver). */
};

/**
 * @brief Initialize a net_dev bound to an Ethernet struct device.
 *
 * The glue every Ethernet NIC driver needs: queries the device's
 * get_mac/get_mtu ops to backfill hwaddr/mtu and sets the standard
 * Ethernet flags.  The device must carry a @ref ethernet_driver_ops
 * table and have completed its start op.
 *
 * @param ndev Caller-allocated net_dev (zeroed by this function).
 * @param dev  Ethernet device handle (e.g. from e1000_init()).
 * @return NET_ERR_OK on success, NET_ERR_ARG on NULL arguments.
 */
net_err_t net_dev_init(struct net_dev *ndev, const struct device *dev);

/**
 * @brief Hand a received frame up the stack.
 *
 * The RX entry point for Ethernet drivers: looks up the interface
 * whose embedded net_dev is bound to @p dev, wraps @p frame in an
 * nbuf (allocating internally), and posts it to the net thread via
 * net_input().  Safe from ISR context.  The caller retains ownership
 * of @p frame (the data is copied), so DMA ring buffers can be
 * recycled immediately.
 *
 * @param dev   Receiving device handle (the one passed to
 *              net_if_add()).
 * @param frame Complete Ethernet frame (header at start).
 * @param len   Frame length in bytes.
 * @return NET_ERR_OK on success, NET_ERR_MEM if no buffer is
 *         available (frame dropped), NET_ERR_IF if no interface is
 *         bound to @p dev.
 */
net_err_t net_dev_rx(const struct device *dev, const void *frame, size_t len);

/**
 * @brief Set the link-up flag (called by driver when carrier appears).
 */
void net_dev_set_link_up(struct net_dev *dev);

/**
 * @brief Clear the link-up flag (called by driver when carrier drops).
 */
void net_dev_set_link_down(struct net_dev *dev);

/* ---- Inline accessors ---------------------------------------------------*/

static inline bool net_dev_is_link_up(const struct net_dev *dev)
{
    return (dev->flags & NET_DEV_FLAG_LINK_UP) != 0;
}

#ifdef __cplusplus
}
#endif

#endif /* NET_NET_DEV_H */
