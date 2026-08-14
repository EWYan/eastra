/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network stack top-level header and byte-order helpers
 */

#ifndef NET_NET_H
#define NET_NET_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/net/err.h>
#include <eas/net/prot.h>

#ifdef __cplusplus
extern "C" {
#endif

struct nbuf;
struct net_if;

/* ---- Byte-order helpers -------------------------------------------------*/

static inline uint16_t net_htons(uint16_t x)
{
    return (uint16_t)((x >> 8) | (x << 8));
}

static inline uint16_t net_ntohs(uint16_t x)
{
    return net_htons(x);
}

static inline uint32_t net_htonl(uint32_t x)
{
    return ((x & 0x000000FFu) << 24) | ((x & 0x0000FF00u) << 8) | ((x & 0x00FF0000u) >> 8) |
           ((x & 0xFF000000u) >> 24);
}

static inline uint32_t net_ntohl(uint32_t x)
{
    return net_htonl(x);
}

/* ---- IPv4 address helpers -----------------------------------------------*/

/** Pack four octets into a network-byte-order IPv4 address. */
#define NET_MAKE_IP(a, b, c, d) \
    net_htonl(((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (d))

/** Extract octets from a network-byte-order IPv4 address. */
#define NET_IP4_OCTET0(ip) ((uint8_t)(net_ntohl(ip) >> 24))
#define NET_IP4_OCTET1(ip) ((uint8_t)(net_ntohl(ip) >> 16))
#define NET_IP4_OCTET2(ip) ((uint8_t)(net_ntohl(ip) >> 8))
#define NET_IP4_OCTET3(ip) ((uint8_t)(net_ntohl(ip)))

/* ---- MAC address helpers -------------------------------------------------*/

/** Check if a MAC address is the broadcast address (all ones). */
static inline bool net_is_broadcast_mac(const uint8_t *mac)
{
    for (unsigned int i = 0; i < ETH_ADDR_LEN; i++) {
        if (mac[i] != 0xFFu)
            return false;
    }
    return true;
}

/** Check if a MAC address is a multicast address (group bit set). */
static inline bool net_is_multicast_mac(const uint8_t *mac)
{
    return (mac[0] & 0x01u) != 0;
}

/* ---- Stack initialization and event loop --------------------------------*/

/**
 * @brief Network stack event types (posted to the net thread mailbox).
 */
enum net_event_type {
    NET_EVENT_RX = 1, /**< A packet was received by a driver. */
    NET_EVENT_TIMER,  /**< A periodic timer fired.            */
};

struct net_event {
    uint8_t type;
    struct net_if *iface;
    struct nbuf *nb;
};

/**
 * @brief Initialize the network stack.
 *
 * Initializes all subsystems (sys, net_if, ARP, UDP) and starts the
 * net thread.  Must be called after @c eas_kernel_start().
 *
 * @return 0 on success, negative errno on failure.
 */
int net_init(void);

/**
 * @brief Submit a received packet to the net thread for processing.
 *
 * Drivers call this from their RX path (ISR or polling) to hand a
 * received Ethernet frame to the stack.  The nbuf is consumed by the
 * stack.
 *
 * @param iface  Interface that received the frame.
 * @param nb     Received frame (Ethernet header at head).
 * @return 0 on success, -ENOMEM if the mailbox is full.
 */
int net_input(struct net_if *iface, struct nbuf *nb);

/**
 * @brief Core lock: acquire the net stack mutex.
 *
 * All protocol-layer state is owned by the net thread.  Application
 * threads that need to call into the stack (e.g. udp_sendto) must
 * hold the core lock to ensure exclusive access.
 */
void net_lock(void);

/**
 * @brief Core lock: release the net stack mutex.
 */
void net_unlock(void);

/**
 * @brief Check if the calling thread is the net thread.
 */
bool net_is_net_thread(void);

#ifdef __cplusplus
}
#endif

#endif /* NET_NET_H */
