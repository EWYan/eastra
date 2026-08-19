/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief UDP layer internal API
 *
 * Input entry point invoked by @c ipv4_input; not part of the public
 * UDP API since it takes a UDP datagram (IP header already stripped)
 * and is only reached from the RX dispatch path.
 */

#ifndef UDP_INTERNAL_H
#define UDP_INTERNAL_H

#include <stdint.h>

#include <eas/net/net_if.h>

struct nbuf;

void udp_input(struct nbuf *nb, struct net_if *iface, uint32_t src_ip, uint32_t dst_ip);

#endif /* UDP_INTERNAL_H */
