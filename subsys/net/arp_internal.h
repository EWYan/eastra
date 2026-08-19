/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARP layer internal API
 *
 * Input entry point invoked by @c ethernet_input; not part of the
 * public ARP API since it takes an ARP header (Ethernet header already
 * stripped) and is only reached from the RX dispatch path.
 */

#ifndef ARP_INTERNAL_H
#define ARP_INTERNAL_H

#include <eas/net/net_if.h>

struct nbuf;

void arp_input(struct nbuf *nb, struct net_if *iface);

#endif /* ARP_INTERNAL_H */
