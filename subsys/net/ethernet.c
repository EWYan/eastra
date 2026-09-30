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
#include <eas/net/prot.h>

#include "arp.h"
#include "ipv4.h"

void net_eth_dev_init(struct net_if *iface)
{
	const struct device *dev = net_if_get_dev(iface);

	iface->hwaddr_len = NET_IF_MAC_LEN;
	iface->link_flags = NET_IF_FLAG_ETHERNET | NET_IF_FLAG_ETHARP | NET_IF_FLAG_BROADCAST;

	ethernet_get_mac(dev, iface->hwaddr);
	iface->mtu = ethernet_get_mtu(dev);
	iface->dev_output = ethernet_get_send_fn(dev);
	net_if_set_link_up(iface);
}

struct net_if *net_eth_register(const struct device *dev, struct net_if *iface)
{
	/* The ethernet-subsystem claim on a NIC: bind @p iface to
	 * @p dev (L2 setup, MAC, MTU, output hook) with no addresses
	 * -- address configuration is a deployment concern the board
	 * applies afterwards via net_if_set_addr()/net_if_set_up().
	 * Drivers call this from their init hook so the interface
	 * exists before their RX path opens. */
	return net_if_add(iface, dev, net_eth_dev_init, NULL, 0u, 0u, 0u);
}

void net_ethernet_in(struct nbuf *nb, struct net_if *iface)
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

net_err_t net_ethernet_out(struct net_if *iface, const uint8_t *dst_mac, struct nbuf *nb,
			   uint16_t type)
{
	if (iface == NULL || dst_mac == NULL || nb == NULL)
		return NET_ERR_ARG;

	/* Nothing in this stack fragments: a frame beyond the device's
	 * MTU cannot go out and would corrupt the DMA (TCP sends are
	 * MSS-clamped; this catches the UDP path, which has no clamp). */
	if (iface->mtu != 0 && nb->len > (uint32_t)iface->mtu + ETH_HDR_LEN)
		return NET_ERR_VAL;

	struct eth_hdr *eth = nbuf_push(nb, ETH_HDR_LEN);
	if (eth == NULL)
		return NET_ERR_BUF;

	memcpy(eth->dst, dst_mac, ETH_ADDR_LEN);
	memcpy(eth->src, iface->hwaddr, ETH_ADDR_LEN);
	eth->type = net_htons(type);

	/* Straight to the device's send op; the nbuf is ours to free
	 * once the frame is accepted (drivers copy internally). */
	net_err_t err = iface->dev_output(iface->dev, nb->payload, nb->len);
	if (err == NET_ERR_OK)
		nbuf_free(nb);
	return err;
}
