/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network stack initialization and net thread
 *
 * The net thread is the heart of the TCP/IP thread model: it owns all
 * protocol-layer state.  Received packets are posted to its mailbox
 * and processed in thread context, avoiding ISR-level concurrency
 * issues.  Periodic timers (ARP aging, TCP retransmit) are also
 * handled here.
 *
 * Application threads that call into the stack (e.g. udp_sendto) must
 * hold the core mutex (@c net_lock) to serialize against the net
 * thread.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/clock.h>
#include <eas/config.h>
#include <eas/mm.h>
#include <eas/msgq.h>
#include <eas/mutex.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>

#include <eas/net/arp.h>
#include <eas/net/err.h>
#include <eas/net/ethernet.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>
#include <eas/net/tcp.h>
#include <eas/net/udp.h>

#include "tcp.h"
#include "udp.h"
#include "timer.h"

/* ---- Core lock ----------------------------------------------------------*/

static struct eas_mutex net_core_mutex;

void net_lock(void)
{
    eas_mutex_lock(&net_core_mutex, EAS_MUTEX_WAIT_FOREVER);
}

void net_unlock(void)
{
    eas_mutex_unlock(&net_core_mutex);
}

/* ---- Ephemeral port allocation ------------------------------------------*/

#define EPHEMERAL_PORT_MIN 49152u
#define EPHEMERAL_PORT_MAX 65535u

uint16_t net_ephemeral_port(void)
{
    static uint16_t next = EPHEMERAL_PORT_MIN;

    for (uint16_t i = 0; i <= (EPHEMERAL_PORT_MAX - EPHEMERAL_PORT_MIN); i++) {
        uint16_t port = next;
        next = (next >= EPHEMERAL_PORT_MAX) ? EPHEMERAL_PORT_MIN : (uint16_t)(next + 1u);
        if (!tcp_port_in_use(port, 0) && !udp_port_in_use(port, 0))
            return port;
    }
    return 0;
}

/* ---- Net thread ---------------------------------------------------------*/

#define NET_MBOX_SIZE CONFIG_NET_MBOX_SIZE

static struct eas_msgq net_mbox;
static struct net_event net_mbox_storage[NET_MBOX_SIZE];
static struct eas_thread *net_thread;

bool net_is_net_thread(void)
{
    return eas_thread_current() == net_thread;
}

/* Periodic timers polled by the net thread. */
#define NET_ARP_TMR_INTERVAL_MS 1000u
#define NET_TCP_TMR_INTERVAL_MS CONFIG_NET_TCP_TMR_INTERVAL_MS
static struct ntimer arp_timer;
static struct ntimer tcp_timer;

static void net_thread_main(void *arg)
{
    (void)arg;

    net_thread = eas_thread_current();

    printk("eas_net: thread started\n");

    ntimer_start(&arp_timer, EAS_MS_TO_TICKS(NET_ARP_TMR_INTERVAL_MS), EAS_MS_TO_TICKS(NET_ARP_TMR_INTERVAL_MS));
    ntimer_start(&tcp_timer, EAS_MS_TO_TICKS(NET_TCP_TMR_INTERVAL_MS), EAS_MS_TO_TICKS(NET_TCP_TMR_INTERVAL_MS));

    for (;;) {
        /* Check for timer expiry. */
        if (ntimer_check(&arp_timer)) {
            net_lock();
            arp_tmr();
            net_unlock();
        }
        if (ntimer_check(&tcp_timer)) {
            net_lock();
            tcp_tmr();
            net_unlock();
        }

        /* Block until the next event or the next timer expiry,
         * whichever comes first. */
        eas_tick_t now = eas_tick_get();
        eas_tick_t wait_arp = ntimer_remaining(&arp_timer, now);
        eas_tick_t wait_tcp = ntimer_remaining(&tcp_timer, now);
        eas_tick_t wait_ticks = (wait_arp < wait_tcp) ? wait_arp : wait_tcp;

        struct net_event evt;
        int ret = eas_msgq_get(&net_mbox, &evt, wait_ticks);

        if (ret == 0) {
            net_lock();
            switch (evt.type) {
            case NET_EVENT_RX:
                if (evt.nb != NULL && evt.iface != NULL)
                    net_ethernet_in(evt.nb, evt.iface);
                else
                    nbuf_free(evt.nb);
                break;
            case NET_EVENT_TIMER:
                break;
            default:
                nbuf_free(evt.nb);
                break;
            }
            net_unlock();
        }
    }
}

/* ---- Public API ---------------------------------------------------------*/

int net_input(struct net_if *iface, struct nbuf *nb)
{
    if (iface == NULL || nb == NULL)
        return -EINVAL;

    struct net_event evt;

    evt.type  = NET_EVENT_RX;
    evt.iface = iface;
    evt.nb    = nb;

    int ret = eas_msgq_put(&net_mbox, &evt, EAS_MSGQ_NO_WAIT);
    if (ret != 0) {
        nbuf_free(nb);
        return -ENOMEM;
    }
    return 0;
}

int net_init(void)
{
    eas_mutex_init(&net_core_mutex);

    int ret = eas_msgq_init(&net_mbox, sizeof(struct net_event), NET_MBOX_SIZE, net_mbox_storage);
    if (ret != 0) {
        printk("eas_net: mbox init failed\n");
        return -ENOMEM;
    }

    net_if_init();
    arp_init();
    udp_init();
    tcp_init();

    struct eas_thread *t = eas_thread_create(NULL, "eas_net", CONFIG_NET_THREAD_PRIORITY, NULL,
                                             CONFIG_NET_THREAD_STACK_SIZE, net_thread_main, NULL);
    if (t == NULL) {
        printk("eas_net: thread creation failed\n");
        return -ENOMEM;
    }

    printk("eas_net: initialized\n");
    return 0;
}
