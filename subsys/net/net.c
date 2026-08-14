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
#include <eas/net/net_dev.h>
#include <eas/net/nbuf.h>
#include <eas/net/udp.h>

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

/* ---- Net thread ---------------------------------------------------------*/

#define NET_MBOX_SIZE CONFIG_NET_MBOX_SIZE

static struct eas_msgq net_mbox;
static void *net_mbox_storage[NET_MBOX_SIZE];
static struct eas_thread *net_thread;

bool net_is_net_thread(void)
{
    return eas_thread_current() == net_thread;
}

/* Timer state.  The net thread polls these each iteration. */
static uint32_t last_arp_tmr;

#define NET_ARP_TMR_INTERVAL_MS 1000u

static void net_thread_main(void *arg)
{
    (void)arg;

    net_thread = eas_thread_current();

    printk("eas_net: thread started\n");

    last_arp_tmr = EAS_TICKS_TO_MS(eas_tick_get());

    for (;;) {
        /* Check for timer expiry. */
        uint32_t now = EAS_TICKS_TO_MS(eas_tick_get());
        if ((now - last_arp_tmr) >= NET_ARP_TMR_INTERVAL_MS) {
            last_arp_tmr = now;
            net_lock();
            arp_tmr();
            net_unlock();
        }

        /* Wait for the next event (up to 100ms so timers can fire). */
        struct net_event *evt = NULL;
        int ret               = eas_msgq_get(&net_mbox, &evt, EAS_MS_TO_TICKS(100));

        if (ret == 0 && evt != NULL) {
            net_lock();
            switch (evt->type) {
            case NET_EVENT_RX:
                if (evt->nb != NULL && evt->iface != NULL)
                    ethernet_input(evt->nb, evt->iface);
                else
                    nbuf_free(evt->nb);
                break;
            case NET_EVENT_TIMER:
                break;
            default:
                nbuf_free(evt->nb);
                break;
            }
            net_unlock();
            eas_free(evt);
        }
    }
}

/* ---- Public API ---------------------------------------------------------*/

int net_input(struct net_if *iface, struct nbuf *nb)
{
    if (iface == NULL || nb == NULL)
        return -EINVAL;

    struct net_event *evt = eas_malloc(sizeof(*evt));
    if (evt == NULL) {
        nbuf_free(nb);
        return -ENOMEM;
    }

    evt->type  = NET_EVENT_RX;
    evt->iface = iface;
    evt->nb    = nb;

    int ret = eas_msgq_put(&net_mbox, &evt, EAS_MSGQ_NO_WAIT);
    if (ret != 0) {
        eas_free(evt);
        nbuf_free(nb);
        return -ENOMEM;
    }
    return 0;
}

int net_init(void)
{
    eas_mutex_init(&net_core_mutex);

    int ret = eas_msgq_init(&net_mbox, sizeof(void *), NET_MBOX_SIZE, net_mbox_storage);
    if (ret != 0) {
        printk("eas_net: mbox init failed\n");
        return -ENOMEM;
    }

    net_if_init();
    net_dev_init();
    arp_init();
    udp_init();

    struct eas_thread *t = eas_thread_create(NULL, "eas_net", CONFIG_NET_THREAD_PRIORITY, NULL,
                                             CONFIG_NET_THREAD_STACK_SIZE, net_thread_main, NULL);
    if (t == NULL) {
        printk("eas_net: thread creation failed\n");
        return -ENOMEM;
    }

    printk("eas_net: initialized\n");
    return 0;
}
