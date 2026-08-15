/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Ethernet framing layer implementation
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/sys/printk.h>
#include <eas/drivers/ethernet.h>

#include <eas/net/err.h>
#include <eas/net/ethernet.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/net_dev.h>
#include <eas/net/prot.h>

/* Forward declarations for upper-layer input functions. */
void arp_input(struct nbuf *nb, struct net_if *iface);
void ipv4_input(struct nbuf *nb, struct net_if *iface);

void ethernet_input(struct nbuf *nb, struct net_if *iface)
{
    if (nb == NULL || iface == NULL) {
        nbuf_free(nb);
        return;
    }

    if (nb->len < ETH_HDR_LEN) {
        nbuf_free(nb);
        return;
    }

    struct eth_hdr *eth = nbuf_data(nb, 0);
    if (eth == NULL) {
        nbuf_free(nb);
        return;
    }

    /* Tag broadcast/multicast frames for upper layers. */
    if (net_is_broadcast_mac(eth->dst))
        nb->flags |= NBUF_FLAG_BROADCAST;
    else if (net_is_multicast_mac(eth->dst))
        nb->flags |= NBUF_FLAG_MULTICAST;

    uint16_t type = net_ntohs(eth->type);

    /* Strip the Ethernet header. */
    nbuf_pull(nb, ETH_HDR_LEN);

    switch (type) {
    case ETH_TYPE_IPv4:
        ipv4_input(nb, iface);
        break;
    case ETH_TYPE_ARP:
        arp_input(nb, iface);
        break;
    default:
        nbuf_free(nb);
        break;
    }
}

net_err_t ethernet_output(struct net_if *iface, const uint8_t *dst_mac, struct nbuf *nb,
                          uint16_t type)
{
    if (iface == NULL || iface->dev == NULL || dst_mac == NULL || nb == NULL)
        return NET_ERR_ARG;

    struct net_dev *dev = iface->dev;

    struct eth_hdr *eth = nbuf_push(nb, ETH_HDR_LEN);
    if (eth == NULL)
        return NET_ERR_BUF;

    memcpy(eth->dst, dst_mac, ETH_ADDR_LEN);
    memcpy(eth->src, dev->hwaddr, ETH_ADDR_LEN);
    eth->type = net_htons(type);

    /* Straight to the device's send op; the nbuf is ours to free
     * once the frame is accepted (drivers copy internally). */
    net_err_t err = ethernet_send(dev->dev, nb->payload, nb->len);
    if (err == NET_ERR_OK)
        nbuf_free(nb);
    return err;
}
