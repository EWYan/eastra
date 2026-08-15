/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief IPv4 layer
 *
 * On RX, @c ipv4_input() validates the IP header, checks that
 * the destination is one of our addresses, and dispatches to the
 * upper-layer protocol (UDP, TCP, ICMP).
 *
 * On TX, @c ipv4_output() builds the IP header, computes the
 * checksum, routes the packet, and calls @c iface->output (which is
 * typically @c arp_output).
 */

#ifndef IPV4_H
#define IPV4_H

#include <stdint.h>

#include <eas/net/err.h>
#include <eas/net/net_if.h>

#ifdef __cplusplus
extern "C" {
#endif

struct nbuf;

/**
 * @brief Process a received IPv4 packet.
 *
 * Validates the header and dispatches to the upper protocol.  Consumes
 * (frees) @p nb in all cases.
 *
 * @param nb    IP packet (IP header at head, Ethernet header stripped).
 * @param iface Interface that received the packet.
 */
void ipv4_input(struct nbuf *nb, struct net_if *iface);

/**
 * @brief Transmit an IP packet.
 *
 * Builds the IPv4 header (with source address selected from @p iface),
 * computes the checksum, and calls @c iface->output (initialized to
 * @c arp_output by @c net_if_add) to send it.
 *
 * The nbuf must have enough headroom for the IP header (at least
 * IPv4_HDR_LEN bytes).  The caller fills in the transport-layer data
 * and passes the protocol number and destination IP.
 *
 * @param nb     Packet (transport data at head; IP header will be pushed).
 *               Consumed on success.
 * @param src    Source IP (0 to use interface's address).
 * @param dst    Destination IP (network byte order).
 * @param proto  Protocol (IPv4_PROTO_*).
 * @param ttl    Time-to-live (0 uses default 64).
 * @param tos    Type-of-service (0 is fine).
 * @return NET_ERR_OK on success.
 */
net_err_t ipv4_output(struct nbuf *nb, uint32_t src, uint32_t dst, uint8_t proto, uint8_t ttl,
                      uint8_t tos);

/** Default TTL for outgoing packets. */
#define IPV4_DEFAULT_TTL 64u

#ifdef __cplusplus
}
#endif

#endif /* IPV4_H */
