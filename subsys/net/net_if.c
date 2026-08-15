/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network interface (IP layer) management
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/dlist.h>

#include <eas/net/arp.h>
#include <eas/net/err.h>
#include <eas/net/net_if.h>
#include <eas/net/net_dev.h>

struct dlist net_if_list      = DLIST_INIT(net_if_list);
struct net_if *net_if_default = NULL;

static void net_if_invoke_status_cb(struct net_if *iface)
{
    if (iface->status_cb != NULL)
        iface->status_cb(iface);
}

void net_if_init(void)
{
    dlist_init(&net_if_list);
    net_if_default = NULL;
}

struct net_if *net_if_add(struct net_if *iface, struct net_dev *dev, uint32_t ipaddr,
                          uint32_t netmask, uint32_t gw)
{
    if (iface == NULL || dev == NULL)
        return NULL;

    memset(iface, 0, sizeof(*iface));
    iface->dev     = dev;
    iface->ip_addr = ipaddr;
    iface->netmask = netmask;
    iface->gw      = gw;
    iface->output  = arp_output;
    dlist_node_init(&iface->list_node);

    dlist_append(&net_if_list, &iface->list_node);

    if (net_if_default == NULL)
        net_if_default = iface;

    net_if_invoke_status_cb(iface);
    return iface;
}

void net_if_remove(struct net_if *iface)
{
    if (iface == NULL)
        return;
    if (dlist_node_in_list(&iface->list_node))
        dlist_remove(&iface->list_node);
    if (net_if_default == iface) {
        struct dlist_node *node = dlist_peek_head(&net_if_list);
        net_if_default = (node != NULL) ? dlist_entry(node, struct net_if, list_node) : NULL;
    }
}

void net_if_set_default(struct net_if *iface)
{
    net_if_default = iface;
}

void net_if_set_up(struct net_if *iface)
{
    if (iface == NULL)
        return;
    if (!(iface->flags & NET_IF_FLAG_UP)) {
        iface->flags |= NET_IF_FLAG_UP;
        net_if_invoke_status_cb(iface);
    }
}

void net_if_set_down(struct net_if *iface)
{
    if (iface == NULL)
        return;
    if (iface->flags & NET_IF_FLAG_UP) {
        iface->flags &= ~NET_IF_FLAG_UP;
        net_if_invoke_status_cb(iface);
    }
}

void net_if_set_ipaddr(struct net_if *iface, uint32_t ipaddr)
{
    if (iface == NULL)
        return;
    iface->ip_addr = ipaddr;
    net_if_invoke_status_cb(iface);
}

void net_if_set_netmask(struct net_if *iface, uint32_t netmask)
{
    if (iface == NULL)
        return;
    iface->netmask = netmask;
    net_if_invoke_status_cb(iface);
}

void net_if_set_gw(struct net_if *iface, uint32_t gw)
{
    if (iface == NULL)
        return;
    iface->gw = gw;
    net_if_invoke_status_cb(iface);
}

struct net_if *net_if_route(uint32_t dst_ip)
{
    struct net_if *iface;
    dlist_for_each_entry(&net_if_list, iface, struct net_if, list_node) {
        if (!net_if_is_up(iface))
            continue;
        if ((dst_ip & iface->netmask) == (iface->ip_addr & iface->netmask))
            return iface;
    }
    if (net_if_default != NULL && net_if_is_up(net_if_default))
        return net_if_default;
    return NULL;
}

bool net_if_is_broadcast(struct net_if *iface, uint32_t ip)
{
    if (ip == 0xFFFFFFFFu)
        return true;
    if (iface != NULL && (ip == (iface->ip_addr | ~iface->netmask)))
        return true;
    return false;
}

struct net_if *net_if_get_by_dev(struct net_dev *dev)
{
    if (dev == NULL)
        return NULL;
    struct net_if *iface;
    dlist_for_each_entry(&net_if_list, iface, struct net_if, list_node) {
        if (iface->dev == dev)
            return iface;
    }
    return NULL;
}
