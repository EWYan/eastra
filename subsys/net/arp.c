/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARP (Address Resolution Protocol) implementation
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/arch.h>
#include <eas/config.h>
#include <eas/sys/printk.h>

#include <eas/net/arp.h>
#include <eas/net/err.h>
#include <eas/net/ethernet.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/net_dev.h>
#include <eas/net/prot.h>

/** ARP cache entry states. */
enum arp_state {
    ARP_STATE_EMPTY = 0,
    ARP_STATE_PENDING,
    ARP_STATE_STABLE,
};

/** Maximum age (in timer ticks) for a stable entry. */
#define ARP_MAX_AGE CONFIG_NET_ARP_MAX_AGE

/** Maximum ticks to wait for an ARP reply before dropping a pending packet. */
#define ARP_PENDING_TIMEOUT CONFIG_NET_ARP_PENDING_TIMEOUT

struct arp_entry {
    uint32_t ip;
    uint8_t mac[ETH_ADDR_LEN];
    uint8_t state;
    uint16_t age;
    struct net_if *iface;
};

static struct arp_entry arp_table[CONFIG_NET_ARP_TABLE_SIZE];

/* One pending packet awaiting ARP resolution. */
static struct nbuf *pending_nb;
static struct net_if *pending_iface;
static uint32_t pending_ip;
static uint16_t pending_age;

void arp_init(void)
{
    memset(arp_table, 0, sizeof(arp_table));
    pending_nb    = NULL;
    pending_iface = NULL;
    pending_ip    = 0;
    pending_age   = 0;
}

static int find_entry(uint32_t ip, struct net_if *iface)
{
    for (int i = 0; i < CONFIG_NET_ARP_TABLE_SIZE; i++) {
        if (arp_table[i].state != ARP_STATE_EMPTY && arp_table[i].ip == ip &&
            (iface == NULL || arp_table[i].iface == iface))
            return i;
    }
    return -1;
}

static int find_empty(void)
{
    int oldest = 0;
    for (int i = 0; i < CONFIG_NET_ARP_TABLE_SIZE; i++) {
        if (arp_table[i].state == ARP_STATE_EMPTY)
            return i;
        if (arp_table[i].age < arp_table[oldest].age)
            oldest = i;
    }
    return oldest;
}

static void update_entry(uint32_t ip, const uint8_t *mac, struct net_if *iface)
{
    int idx = find_entry(ip, iface);
    if (idx < 0) {
        idx                  = find_empty();
        arp_table[idx].ip    = ip;
        arp_table[idx].iface = iface;
    }
    memcpy(arp_table[idx].mac, mac, ETH_ADDR_LEN);
    arp_table[idx].state = ARP_STATE_STABLE;
    arp_table[idx].age   = ARP_MAX_AGE;
}

bool arp_lookup(struct net_if *iface, uint32_t ip, uint8_t *mac)
{
    if (mac == NULL)
        return false;

    unsigned int key = arch_irq_lock();
    int idx          = find_entry(ip, iface);
    bool found       = false;
    if (idx >= 0 && arp_table[idx].state == ARP_STATE_STABLE) {
        memcpy(mac, arp_table[idx].mac, ETH_ADDR_LEN);
        found = true;
    }
    arch_irq_restore(key);
    return found;
}

static net_err_t send_arp(struct net_if *iface, uint16_t opcode, const uint8_t *dst_hw,
                          uint32_t dst_ip)
{
    /* ethernet_output() pushes another ETH_HDR_LEN below the ARP
     * header, so reserve room for both: pushing ETHARP_HDR_LEN here
     * plus the Ethernet header later needs ETH_HDR_LEN + ETHARP_HDR_LEN
     * bytes of headroom. */
    struct nbuf *nb = nbuf_alloc(ETH_HDR_LEN + ETHARP_HDR_LEN, 0);
    if (nb == NULL)
        return NET_ERR_MEM;

    struct etharp_hdr *arp = nbuf_push(nb, ETHARP_HDR_LEN);
    if (arp == NULL) {
        nbuf_free(nb);
        return NET_ERR_BUF;
    }

    arp->hwtype   = net_htons(ARP_HW_ETHERNET);
    arp->proto    = net_htons(ETH_TYPE_IPv4);
    arp->hwlen    = ETH_ADDR_LEN;
    arp->protolen = 4;
    arp->opcode   = net_htons(opcode);
    memcpy(arp->shwaddr, iface->ndev.hwaddr, ETH_ADDR_LEN);
    arp->sipaddr = iface->ip_addr;
    if (dst_hw != NULL)
        memcpy(arp->dhwaddr, dst_hw, ETH_ADDR_LEN);
    else
        memset(arp->dhwaddr, 0, ETH_ADDR_LEN);
    arp->dipaddr = dst_ip;

    uint8_t dst_mac[ETH_ADDR_LEN];
    if (opcode == ARP_REPLY)
        memcpy(dst_mac, dst_hw, ETH_ADDR_LEN);
    else
        memset(dst_mac, 0xFF, ETH_ADDR_LEN);

    net_err_t err = ethernet_output(iface, dst_mac, nb, ETH_TYPE_ARP);
    if (err != NET_ERR_OK)
        nbuf_free(nb);
    return err;
}

static void flush_pending(void)
{
    if (pending_nb == NULL || pending_iface == NULL)
        return;

    uint8_t mac[ETH_ADDR_LEN];
    if (arp_lookup(pending_iface, pending_ip, mac)) {
        struct nbuf *nb   = pending_nb;
        struct net_if *nf = pending_iface;
        pending_nb        = NULL;
        pending_iface     = NULL;
        ethernet_output(nf, mac, nb, ETH_TYPE_IPv4);
    }
}

void arp_input(struct nbuf *nb, struct net_if *iface)
{
    if (nb == NULL || iface == NULL) {
        nbuf_free(nb);
        return;
    }

    if (nb->len < ETHARP_HDR_LEN) {
        nbuf_free(nb);
        return;
    }

    struct etharp_hdr *arp = nbuf_data(nb, 0);
    if (arp == NULL) {
        nbuf_free(nb);
        return;
    }

    if (net_ntohs(arp->hwtype) != ARP_HW_ETHERNET || net_ntohs(arp->proto) != ETH_TYPE_IPv4 ||
        arp->hwlen != ETH_ADDR_LEN || arp->protolen != 4) {
        nbuf_free(nb);
        return;
    }

    /* Cache the sender's mapping (for both requests and replies). */
    if (arp->sipaddr != 0 && !net_is_broadcast_mac(arp->shwaddr)) {
        unsigned int key = arch_irq_lock();
        update_entry(arp->sipaddr, arp->shwaddr, iface);
        arch_irq_restore(key);
    }

    uint16_t opcode = net_ntohs(arp->opcode);

    if (opcode == ARP_REQUEST && arp->dipaddr == iface->ip_addr) {
        /* Reply with our MAC. */
        send_arp(iface, ARP_REPLY, arp->shwaddr, arp->sipaddr);
    } else if (opcode == ARP_REPLY) {
        /* Try to flush any pending packet waiting for this IP. */
        if (pending_nb != NULL && pending_ip == arp->sipaddr) {
            unsigned int key = arch_irq_lock();
            flush_pending();
            arch_irq_restore(key);
        }
    }

    nbuf_free(nb);
}

net_err_t arp_output(struct net_if *iface, struct nbuf *nb, uint32_t dst_ip)
{
    if (iface == NULL || nb == NULL)
        return NET_ERR_ARG;

    /* If destination is broadcast, use broadcast MAC. */
    if (ipv4_is_broadcast(iface, dst_ip) || dst_ip == 0xFFFFFFFFu) {
        uint8_t bcast[ETH_ADDR_LEN];
        memset(bcast, 0xFF, ETH_ADDR_LEN);
        return ethernet_output(iface, bcast, nb, ETH_TYPE_IPv4);
    }

    uint8_t mac[ETH_ADDR_LEN];
    if (arp_lookup(iface, dst_ip, mac))
        return ethernet_output(iface, mac, nb, ETH_TYPE_IPv4);

    /* Cache miss: queue this packet and send an ARP request. */
    unsigned int key = arch_irq_lock();
    if (pending_nb != NULL) {
        /* Drop the old pending packet. */
        nbuf_free(pending_nb);
    }
    pending_nb    = nb;
    pending_iface = iface;
    pending_ip    = dst_ip;
    pending_age   = ARP_PENDING_TIMEOUT;
    arch_irq_restore(key);

    /* Broadcast ARP request. */
    send_arp(iface, ARP_REQUEST, NULL, dst_ip);

    return NET_ERR_OK;
}

void arp_tmr(void)
{
    unsigned int key = arch_irq_lock();
    for (int i = 0; i < CONFIG_NET_ARP_TABLE_SIZE; i++) {
        if (arp_table[i].state == ARP_STATE_STABLE) {
            if (arp_table[i].age > 0)
                arp_table[i].age--;
            if (arp_table[i].age == 0)
                arp_table[i].state = ARP_STATE_EMPTY;
        }
    }

    /* Expire pending packet if ARP reply didn't arrive in time. */
    if (pending_nb != NULL) {
        if (pending_age > 0)
            pending_age--;
        if (pending_age == 0) {
            nbuf_free(pending_nb);
            pending_nb    = NULL;
            pending_iface = NULL;
        }
    }
    arch_irq_restore(key);
}

void arp_gratuitous(struct net_if *iface)
{
    if (iface == NULL)
        return;
    send_arp(iface, ARP_REQUEST, NULL, iface->ip_addr);
}
