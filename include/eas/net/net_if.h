/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network interface (protocol/IP layer) abstraction
 *
 * A @c struct net_if represents a protocol-layer interface bound to a
 * @c struct net_dev.  It holds the IP configuration (address, netmask,
 * gateway), the IP-level output callback, and an optional status
 * callback.  Multiple net_if instances can share one net_dev (e.g.
 * IPv4 + IPv6, or multiple IP addresses on the same NIC).
 *
 * All interfaces are linked into a global list.  @c net_if_default
 * is used for routing when no better match is found.
 */

#ifndef NET_NET_IF_H
#define NET_NET_IF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/dlist.h>
#include <eas/net/err.h>

#ifdef __cplusplus
extern "C" {
#endif

/** net_if flags */
#define NET_IF_FLAG_UP 0x01u

struct nbuf;
struct net_dev;
struct net_if;

/** IP-layer output: build Ethernet header (via ARP) and send. */
typedef net_err_t (*net_if_output_fn)(struct net_if *iface, struct nbuf *nb, uint32_t dst_ip);

/** Status callback (link up/down, IP change). */
typedef void (*net_if_status_cb_fn)(struct net_if *iface);

struct net_if {
    struct dlist_node list_node;
    struct net_dev *dev;
    uint32_t ip_addr;
    uint32_t netmask;
    uint32_t gw;
    uint8_t flags;
    net_if_output_fn output;
    net_if_status_cb_fn status_cb;
};

/** Head of the global net_if list. */
extern struct dlist net_if_list;

/** Default interface for routing. */
extern struct net_if *net_if_default;

/**
 * @brief Initialize the net_if subsystem.
 */
void net_if_init(void);

/**
 * @brief Add and register a network interface.
 *
 * @param iface   Caller-allocated net_if (zeroed by this function).
 * @param dev     Network device this interface binds to.
 * @param ipaddr  IPv4 address (network byte order).
 * @param netmask Subnet mask (network byte order).
 * @param gw      Default gateway (network byte order).
 * @return Pointer to @p iface on success, NULL on failure.
 *
 * @c iface->output is initialized to @c arp_output (Ethernet + ARP);
 * override it for a different link layer before bringing the
 * interface up.
 */
struct net_if *net_if_add(struct net_if *iface, struct net_dev *dev, uint32_t ipaddr,
                          uint32_t netmask, uint32_t gw);

/**
 * @brief Remove an interface from the global list.
 */
void net_if_remove(struct net_if *iface);

/**
 * @brief Set the default interface for routing.
 */
void net_if_set_default(struct net_if *iface);

/**
 * @brief Set the interface administratively up.
 */
void net_if_set_up(struct net_if *iface);

/**
 * @brief Set the interface administratively down.
 */
void net_if_set_down(struct net_if *iface);

/**
 * @brief Change the IPv4 address.
 */
void net_if_set_ipaddr(struct net_if *iface, uint32_t ipaddr);

/**
 * @brief Change the subnet mask.
 */
void net_if_set_netmask(struct net_if *iface, uint32_t netmask);

/**
 * @brief Change the default gateway.
 */
void net_if_set_gw(struct net_if *iface, uint32_t gw);

/**
 * @brief Find the net_if to use for reaching @p dst_ip.
 *
 * @param dst_ip Destination IPv4 (network byte order).
 * @return Matching net_if, or NULL if none available.
 */
struct net_if *net_if_route(uint32_t dst_ip);

/**
 * @brief Find the (first) interface bound to @p dev.
 *
 * RX drivers typically keep the net_if pointer alongside their net_dev,
 * but for devices shared by several interfaces this looks the bound
 * interface up on the global list.
 *
 * @param dev Device to search for.
 * @return Bound net_if, or NULL if none.
 */
struct net_if *net_if_get_by_dev(struct net_dev *dev);

/**
 * @brief Check if @p ip is the broadcast address for @p iface.
 */
bool net_if_is_broadcast(struct net_if *iface, uint32_t ip);

/* ---- Inline accessors ---------------------------------------------------*/

static inline struct net_dev *net_if_get_dev(struct net_if *iface)
{
    return iface->dev;
}

static inline uint32_t net_if_ip_addr(const struct net_if *iface)
{
    return iface->ip_addr;
}

static inline uint32_t net_if_ip_mask(const struct net_if *iface)
{
    return iface->netmask;
}

static inline uint32_t net_if_ip_gw(const struct net_if *iface)
{
    return iface->gw;
}

static inline bool net_if_is_up(const struct net_if *iface)
{
    return (iface->flags & NET_IF_FLAG_UP) != 0;
}

#ifdef __cplusplus
}
#endif

#endif /* NET_NET_IF_H */
