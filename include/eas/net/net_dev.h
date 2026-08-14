/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network device (L2/hardware) abstraction
 *
 * A @c struct net_dev represents a network hardware device (e.g. an
 * Ethernet NIC).  It holds the MAC address, MTU, driver-private state,
 * and the link-layer TX/RX callbacks.  One or more @c struct net_if
 * instances (protocol-layer interfaces with IP configuration) can be
 * bound to a single net_dev.
 */

#ifndef NET_NET_DEV_H
#define NET_NET_DEV_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include <eas/dlist.h>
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

struct nbuf;
struct net_dev;

/** Driver-provided RX entry: pass a received frame up the stack. */
typedef net_err_t (*net_dev_input_fn)(struct nbuf *nb, struct net_dev *dev);

/** Link-layer output: transmit a fully-framed Ethernet packet. */
typedef net_err_t (*net_dev_linkoutput_fn)(struct net_dev *dev, struct nbuf *nb);

/** Driver init callback (sets MAC, MTU, flags, linkoutput). */
typedef net_err_t (*net_dev_init_fn)(struct net_dev *dev);

struct net_dev {
    struct dlist_node list_node;
    uint8_t hwaddr[NET_DEV_MAX_HWADDR_LEN];
    uint8_t hwaddr_len;
    uint16_t mtu;
    uint8_t flags;
    void *state;

    net_dev_input_fn input;
    net_dev_linkoutput_fn linkoutput;
};

/** Head of the global net_dev list. */
extern struct dlist net_dev_list;

/**
 * @brief Initialize the net_dev subsystem.
 */
void net_dev_init(void);

/**
 * @brief Register a network device.
 *
 * @param dev    Caller-allocated net_dev (zeroed by this function).
 * @param state  Driver-private state (passed to @p init).
 * @param init   Driver init callback (sets MAC, MTU, flags, linkoutput).
 * @param input  RX entry point (e.g. passed up to @c net_input).
 * @return Pointer to @p dev on success, NULL on failure.
 */
struct net_dev *net_dev_add(struct net_dev *dev, void *state, net_dev_init_fn init,
                            net_dev_input_fn input);

/**
 * @brief Remove a device from the global list.
 */
void net_dev_remove(struct net_dev *dev);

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
