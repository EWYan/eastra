/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief IPv4 layer internal API
 *
 * Input entry point invoked by @c ethernet_input; not part of the
 * public IPv4 API since it takes an IP packet (Ethernet header already
 * stripped) and is only reached from the RX dispatch path.
 */

#ifndef IPV4_INTERNAL_H
#define IPV4_INTERNAL_H

#include <eas/net/net_if.h>

struct nbuf;

void ipv4_input(struct nbuf *nb, struct net_if *iface);

#endif /* IPV4_INTERNAL_H */
