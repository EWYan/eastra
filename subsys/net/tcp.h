/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP layer internal interface
 *
 * Declared in subsys/net (not the public include tree); entries here
 * are only used by other net-subsystem translation units.
 */

#ifndef TCP_INTERNAL_H
#define TCP_INTERNAL_H

#include <stdint.h>

#include <eas/dlist.h>

struct nbuf;
struct net_if;
struct tcp_seg{
    struct dlist_node node;
    struct net_if *iface;
    struct nbuf *nb;
};

void tcp_input(struct nbuf *nb, struct net_if *iface, uint32_t src_ip, uint32_t dst_ip);

bool tcp_port_in_use(uint16_t port, uint32_t ip);

#endif /* TCP_INTERNAL_H */
