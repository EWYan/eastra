/*
 * Copyright (c) 2026 eastra contributors
 */

#include <eas/config.h>
#include <eas/mlist.h>
#include "eas/clock.h"
#include "eas/arch.h"
#include "include/ktimer.h"

static struct eas_mlist g_timer_list = EAS_MLIST_INIT(g_timer_list);

void eas_timer_process(eas_tick_t ticks)
{

    struct eas_mlist_node *pos;
    unsigned int flag = arch_irq_lock();

    while(!eas_mlist_is_empty(&g_timer_list)) {
        pos = eas_mlist_peek_head(&g_timer_list);
        struct eas_timer *timer = eas_mlist_entry(pos, struct eas_timer, node);    

        if(!CLOCK_EXPIRED(timer->expire_ticks, ticks)) {
            break;
        }

        eas_mlist_remove(pos);

        timer->fn(timer->arg);
                                                
    }
    arch_irq_restore(flag);

}


void eas_timer_init(struct eas_timer *timer, eas_timer_expire_t fn, void *arg)
{
    timer->fn = fn;
    timer->arg = arg;
    eas_mlist_node_init(&(timer->node));
}

void eas_timer_start(struct eas_timer *timer, eas_tick_t duration)
{
    unsigned int flag = arch_irq_lock();
    timer->expire_ticks = eas_tick_get() + duration;

    if (eas_mlist_node_in_list(&timer->node))
        eas_mlist_remove(&timer->node);

    struct eas_mlist_node *pos;

    eas_mlist_for_each(&g_timer_list, pos) {
        struct eas_timer *t =
            eas_mlist_entry(pos, struct eas_timer, node);
        if(CLOCK_EXPIRED(timer->expire_ticks, t->expire_ticks)) {
            break;
        }
    }
    eas_mlist_insert_before(&g_timer_list, pos, &timer->node);
    
    arch_irq_restore(flag);
}