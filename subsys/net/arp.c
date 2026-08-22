/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARP (Address Resolution Protocol) implementation
 *
 * Each cache entry is in one of three states:
 *
 *   EMPTY    No mapping held.
 *   PENDING  A request has been sent; packets queued on the entry's
 *            @c pending list are held until a reply arrives or the
 *            entry expires.
 *   STABLE   Mapping is known; @c age counts down to expiry.
 *
 * On cache miss, @c arp_output enqueues the packet on the entry's
 * @c pending list and broadcasts a request.  Subsequent packets for
 * the same IP stack on the same list.  When a reply arrives the entry
 * flips to STABLE and the queue is flushed.  The timer ages STABLE
 * entries and retransmits / drops PENDING ones.
 */

#include "eas/mm.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/config.h>
#include <eas/slist.h>
#include <eas/sys/printk.h>

#include <eas/net/arp.h>
#include <eas/net/err.h>
#include <eas/net/ethernet.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/prot.h>
#include "memp.h"

/** Maximum age (in timer ticks) for a stable entry. */
#define ARP_MAX_AGE CONFIG_NET_ARP_MAX_AGE

/** Number of ARP request retransmissions before dropping a pending entry. */
#define ARP_REQUEST_RETRY CONFIG_NET_ARP_REQUEST_RETRY

/** ARP cache entry states. */
enum arp_state {
    ARP_STATE_EMPTY = 0,
    ARP_STATE_PENDING,
    ARP_STATE_STABLE,
};
struct arp_pend {
    struct slist_node node;
    struct nbuf *nb;
};

struct arp_entry {
    uint32_t ip;
    uint8_t mac[ETH_ADDR_LEN];
    uint8_t state;
    uint8_t retries;    /* PENDING: requests left to send            */
    uint16_t age;       /* STABLE: ticks until expiry                */
    struct net_if *iface;
    struct slist pending; /* PENDING: queued nbufs awaiting resolution */
};

static struct arp_entry arp_table[CONFIG_NET_ARP_TABLE_SIZE];
MEMPOOL_DECLARE(arp_pend_pool, CONFIG_NET_ARP_PENDERPOOL_SIZE, sizeof(struct arp_pend));
#define ARP_PEND_POOL MEMPOOL_DESC(arp_pend_pool)

void arp_init(void)
{
    memset(arp_table, 0, sizeof(arp_table));
    for (int i = 0; i < CONFIG_NET_ARP_TABLE_SIZE; i++)
        slist_init(&arp_table[i].pending);

    memp_init(ARP_PEND_POOL);
}

/* Caller must hold net_lock.  One pass over the table:
 *   - If @p ip matches a non-empty entry (on @p iface when given),
 *     returns that index.
 *   - Otherwise tracks the best eviction candidate: an EMPTY slot
 *     wins, else the oldest STABLE entry.
 *   - Returns the match if found, else the eviction candidate, or
 *     -1 if the table holds no match and every slot is PENDING. */
static int find_available(uint32_t ip, struct net_if *iface)
{
    int empty = -1;
    int oldest = -1;
    uint16_t oldest_age = UINT16_MAX;
    for (int i = 0; i < CONFIG_NET_ARP_TABLE_SIZE; i++) {
        struct arp_entry *e = &arp_table[i];

        if (e->state != ARP_STATE_EMPTY && e->ip == ip &&
            (iface == NULL || e->iface == iface))
            return i;

        if (e->state == ARP_STATE_EMPTY) {
            if (empty < 0)
                empty = i;
        } else if (e->state == ARP_STATE_STABLE && e->age < oldest_age) {
            oldest_age = e->age;
            oldest = i;
        }
    }
    return empty >= 0 ? empty : oldest;
}

static void make_stable(struct arp_entry *e, const uint8_t *mac)
{
    memcpy(e->mac, mac, ETH_ADDR_LEN);
    e->state   = ARP_STATE_STABLE;
    e->age     = ARP_MAX_AGE;
    e->retries = 0;
}

/* Caller must hold net_lock.  Free every nbuf queued on @p e. */
static void free_pending(struct arp_entry *e)
{
    struct slist_node *node;
    while ((node = slist_remove_head(&e->pending)) != NULL) {
        struct arp_pend *p = slist_entry(node, struct arp_pend, node);
        nbuf_free(p->nb);
        memp_free(ARP_PEND_POOL, p);
    }
}

/* Caller must hold net_lock.  Transmit every nbuf queued on @p e using
 * the now-stable mapping, then leave the list empty. */
static void flush_pending(struct arp_entry *e)
{
    struct slist_node *node;
    while ((node = slist_remove_head(&e->pending)) != NULL) {
        struct arp_pend *p = slist_entry(node, struct arp_pend, node);
        ethernet_output(e->iface, e->mac, p->nb, ETH_TYPE_IPv4);
        memp_free(ARP_PEND_POOL, p);
    }
}

bool arp_lookup(struct net_if *iface, uint32_t ip, uint8_t *mac)
{
    if (mac == NULL)
        return false;

    net_lock();
    int idx    = find_available(ip, iface);
    bool found = false;
    if (idx >= 0 && arp_table[idx].state == ARP_STATE_STABLE && arp_table[idx].ip == ip) {
        memcpy(mac, arp_table[idx].mac, ETH_ADDR_LEN);
        found = true;
    }
    net_unlock();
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
    memcpy(arp->shwaddr, iface->hwaddr, ETH_ADDR_LEN);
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

/* Caller must hold net_lock.  Queues @p nb on the pending entry for
 * @p ip (creating one if needed) and broadcasts an ARP request if the
 * entry is freshly created.  Consumes @p nb on success. */
static net_err_t enqueue_pending(struct net_if *iface, uint32_t ip, struct nbuf *nb)
{
    int idx = find_available(ip, iface);
    if (idx < 0)
        return NET_ERR_MEM; /* table full of pending entries */

    struct arp_entry *e = &arp_table[idx];

    struct arp_pend *p = memp_alloc(ARP_PEND_POOL);
    if(p == NULL)
        return NET_ERR_MEM;
    slist_node_init(&p->node);
    p->nb = nb;

    /* Matched an existing entry. */
    if (e->ip == ip && (iface == NULL || e->iface == iface)) {
        if (e->state == ARP_STATE_STABLE) {
            /* Resolved between the lookup and the lock; send directly. */
            ethernet_output(iface, e->mac, nb, ETH_TYPE_IPv4);
            return NET_ERR_OK;
        }
        /* PENDING: just queue on the existing entry. */
        slist_append(&e->pending, &p->node);
        return NET_ERR_OK;
    }

    /* No match -- reuse the empty/oldest-stable slot (evicting a
     * stable entry is safe; there is no pending queue to drain). */
    memset(e, 0, sizeof(*e));
    slist_init(&e->pending);
    e->ip      = ip;
    e->iface   = iface;
    e->state   = ARP_STATE_PENDING;
    e->retries = ARP_REQUEST_RETRY;

    slist_append(&e->pending, &p->node);

    return send_arp(iface, ARP_REQUEST, NULL, ip);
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
        net_lock();
        int idx = find_available(arp->sipaddr, iface);
        if (idx >= 0) {
            struct arp_entry *e = &arp_table[idx];
            bool matched = (e->ip == arp->sipaddr &&
                            (iface == NULL || e->iface == iface));
            if (matched) {
                bool was_pending = (e->state == ARP_STATE_PENDING);
                make_stable(e, arp->shwaddr);
                if (was_pending)
                    flush_pending(e);
            } else {
                /* No match -- use the empty/oldest-stable slot. */
                memset(e, 0, sizeof(*e));
                slist_init(&e->pending);
                e->ip    = arp->sipaddr;
                e->iface = iface;
                make_stable(e, arp->shwaddr);
            }
        }
        net_unlock();
    }

    uint16_t opcode = net_ntohs(arp->opcode);

    if (opcode == ARP_REQUEST && arp->dipaddr == iface->ip_addr)
        send_arp(iface, ARP_REPLY, arp->shwaddr, arp->sipaddr);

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

    /* Cache miss: queue on the pending entry and send a request. */
    net_lock();
    net_err_t err = enqueue_pending(iface, dst_ip, nb);
    net_unlock();

    if (err != NET_ERR_OK)
        nbuf_free(nb);
    return err;
}

void arp_tmr(void)
{
    net_lock();
    for (int i = 0; i < CONFIG_NET_ARP_TABLE_SIZE; i++) {
        struct arp_entry *e = &arp_table[i];

        if (e->state == ARP_STATE_STABLE) {
            if (e->age > 0)
                e->age--;
            if (e->age == 0)
                e->state = ARP_STATE_EMPTY;
        } else if (e->state == ARP_STATE_PENDING) {
            if (e->retries > 0) {
                e->retries--;
                send_arp(e->iface, ARP_REQUEST, NULL, e->ip);
            } else {
                free_pending(e);
                e->state = ARP_STATE_EMPTY;
            }
        }
    }
    net_unlock();
}

void arp_gratuitous(struct net_if *iface)
{
    if (iface == NULL)
        return;
    send_arp(iface, ARP_REQUEST, NULL, iface->ip_addr);
}
