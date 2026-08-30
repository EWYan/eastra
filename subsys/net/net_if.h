/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief netif layer internal interface
 *
 * Declared in subsys/net (not the public include tree); entries here
 * are only used by other net-subsystem translation units.
 */

#ifndef NET_IF_INTERNAL_H
#define NET_IF_INTERNAL_H

#define net_if_is_up(iface) ((iface)->flags & NET_IF_FLAG_UP)
#define net_if_next_hop(iface, dst_ip)                                           \
    ((((dst_ip) & (iface)->netmask) != ((iface)->ip_addr & (iface)->netmask)) && \
             ((iface)->gw != 0)                                                  \
         ? (iface)->gw                                                           \
         : (dst_ip))

#endif /* NET_IF_INTERNAL_H */