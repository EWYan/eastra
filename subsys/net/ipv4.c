/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief IPv4 layer implementation
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/sys/printk.h>

#include <eas/net/arp.h>
#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/prot.h>

/* Forward declarations for upper-layer input functions. */
void udp_input(struct nbuf *nb, struct net_if *iface, uint32_t src_ip, uint32_t dst_ip);

struct net_if *ipv4_route(uint32_t dst_ip, uint32_t *next_hop)
{
    struct net_if *iface;

    /* First pass: on-subnet match against UP interfaces. */
    dlist_for_each_entry(&net_if_list, iface, struct net_if, list_node) {
        if (!net_if_is_up(iface))
            continue;
        if ((dst_ip & iface->netmask) == (iface->ip_addr & iface->netmask)) {
            if (next_hop != NULL)
                *next_hop = dst_ip;
            return iface;
        }
    }

    /* Off-subnet: fall back to the default interface via its gateway. */
    if (net_if_default != NULL && net_if_is_up(net_if_default)) {
        if (next_hop != NULL)
            *next_hop = (net_if_default->gw != 0) ? net_if_default->gw : dst_ip;
        return net_if_default;
    }
    return NULL;
}

bool ipv4_is_broadcast(struct net_if *iface, uint32_t ip)
{
    if (ip == 0xFFFFFFFFu)
        return true;
    if (iface != NULL && (ip == (iface->ip_addr | ~iface->netmask)))
        return true;
    return false;
}

void ipv4_input(struct nbuf *nb, struct net_if *iface)
{
    if (nb == NULL || iface == NULL) {
        nbuf_free(nb);
        return;
    }

    if (nb->len < IPv4_HDR_LEN) {
        nbuf_free(nb);
        return;
    }

    struct ipv4_hdr *ip = nbuf_data(nb, 0);
    if (ip == NULL) {
        nbuf_free(nb);
        return;
    }

    uint8_t ihl = ip->ver_ihl & 0x0F;
    if (ihl < 5 || ((ip->ver_ihl >> 4) & 0x0F) != 4) {
        nbuf_free(nb);
        return;
    }

    uint16_t ip_hdr_len = (uint16_t)ihl * 4u;
    if (nb->len < ip_hdr_len) {
        nbuf_free(nb);
        return;
    }

    uint16_t tot_len = net_ntohs(ip->tot_len);
    if (tot_len < ip_hdr_len || tot_len > nb->len) {
        nbuf_free(nb);
        return;
    }

    /* Verify header checksum. */
    if (net_chksum_ip(ip, ip_hdr_len) != 0) {
        nbuf_free(nb);
        return;
    }

    /* Accept if: destination is our IP, or broadcast, or we're
     * configured with IP 0 (accept all). */
    bool accept = false;
    if (ip->dst == iface->ip_addr)
        accept = true;
    else if (ipv4_is_broadcast(iface, ip->dst))
        accept = true;
    else if (iface->ip_addr == 0)
        accept = true;

    if (!accept) {
        nbuf_free(nb);
        return;
    }

    /* Truncate to IP total length (in case of Ethernet padding). */
    nb->len = tot_len;

    /* Strip the IP header. */
    uint32_t src_ip = ip->src;
    uint32_t dst_ip = ip->dst;
    nbuf_pull(nb, ip_hdr_len);

    switch (ip->proto) {
    case IPv4_PROTO_UDP:
        udp_input(nb, iface, src_ip, dst_ip);
        break;
    case IPv4_PROTO_TCP:
        /* TODO: TCP input */
        nbuf_free(nb);
        break;
    case IPv4_PROTO_ICMP:
        /* TODO: ICMP input */
        nbuf_free(nb);
        break;
    default:
        nbuf_free(nb);
        break;
    }
}

net_err_t ipv4_output(struct nbuf *nb, uint32_t src, uint32_t dst, uint8_t proto, uint8_t ttl,
                      uint8_t tos, struct net_if *iface)
{
    if (nb == NULL)
        return NET_ERR_ARG;

    /* Route: select the outgoing interface and the next-hop address
     * (destination itself, or the gateway when off-subnet).  The
     * caller may pass a pre-routed interface (e.g. UDP, which needs
     * the source IP for its checksum before calling here). */
    uint32_t next_hop = dst;
    if (iface == NULL) {
        iface = ipv4_route(dst, &next_hop);
        if (iface == NULL)
            return NET_ERR_RTE;
    }

    if (src == 0)
        src = iface->ip_addr;

    if (ttl == 0)
        ttl = IPV4_DEFAULT_TTL;

    struct ipv4_hdr *ip = nbuf_push(nb, IPv4_HDR_LEN);
    if (ip == NULL)
        return NET_ERR_BUF;

    ip->ver_ihl  = (4u << 4) | 5u;
    ip->tos      = tos;
    ip->tot_len  = net_htons((uint16_t)(nb->len));
    ip->id       = 0;
    ip->frag_off = 0;
    ip->ttl      = ttl;
    ip->proto    = proto;
    ip->chksum   = 0;
    ip->src      = src;
    ip->dst      = dst;

    ip->chksum = net_chksum_ip(ip, IPv4_HDR_LEN);

    net_if_output_fn output = iface->output;
    if (output == NULL)
        return NET_ERR_IF; /* no link-layer output installed */
    return output(iface, nb, next_hop);
}
