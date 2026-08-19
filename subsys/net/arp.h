/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARP layer internal interface
 *
 * Declared in subsys/net (not the public include tree); entries here
 * are only used by other net-subsystem translation units.
 */

#ifndef ARP_INTERNAL_H
#define ARP_INTERNAL_H

#include <eas/net/net_if.h>

struct nbuf;

void arp_input(struct nbuf *nb, struct net_if *iface);

#endif /* ARP_INTERNAL_H */
