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
#include <eas/drivers/ethernet.h>

#include <eas/net/arp.h>
#include <eas/net/err.h>
#include <eas/net/nbuf.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>

#include <string.h>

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

struct net_if *net_if_add(struct net_if *iface, const struct device *dev, uint32_t ipaddr,
                          uint32_t netmask, uint32_t gw)
{
    if (iface == NULL || dev == NULL)
        return NULL;

    memset(iface, 0, sizeof(*iface));

    /* Backfill the link-layer view from the driver ops (Ethernet
     * devices only for now).  The link starts down; QEMU's e1000 has
     * carrier as soon as CTL_SLU is set, so report it up right away. */
    iface->dev        = dev;
    iface->hwaddr_len = NET_IF_MAC_LEN;
    iface->link_flags = NET_IF_FLAG_ETHERNET | NET_IF_FLAG_ETHARP |
                        NET_IF_FLAG_BROADCAST;
    ethernet_get_mac(dev, iface->hwaddr);
    iface->mtu = ethernet_get_mtu(dev);
    net_if_set_link_up(iface);

    iface->ip_addr = ipaddr;
    iface->netmask = netmask;
    iface->gw      = gw;

    /* Link-layer output is picked by device type: Ethernet devices
     * resolve the next hop through ARP.  Other link types (PPP,
     * loopback, ...) leave output NULL and must install their own
     * before the interface is brought up. */
    if (iface->link_flags & NET_IF_FLAG_ETHARP)
        iface->output = arp_output;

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

void net_if_set_link_up(struct net_if *iface)
{
    if (iface == NULL)
        return;
    iface->link_flags |= NET_IF_FLAG_LINK_UP;
}

void net_if_set_link_down(struct net_if *iface)
{
    if (iface == NULL)
        return;
    iface->link_flags &= ~NET_IF_FLAG_LINK_UP;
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

struct net_if *net_if_get_by_dev(const struct device *dev)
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

net_err_t net_if_rx(struct net_if *iface, const void *frame, size_t len)
{
    if (iface == NULL || frame == NULL || len == 0)
        return NET_ERR_ARG;

    struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, len);
    if (nb == NULL)
        return NET_ERR_MEM;

    memcpy(nbuf_put(nb, len), frame, len);

    return (net_input(iface, nb) == 0) ? NET_ERR_OK : NET_ERR_IF;
}
