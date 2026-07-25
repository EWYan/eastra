/*
 * Copyright (c) 2026 eastra contributors
 */

#include <eas/config.h>
#include <eas/mlist.h>
#include "eas/clock.h"
#include "eas/arch.h"
#include "include/ktimer.h"

static struct eas_list g_timer_list = EAS_LIST_INIT(g_timer_list);

void eas_timer_process(eas_tick_t ticks)
{

    struct eas_list_node *pos;
    unsigned int flag = arch_irq_lock();

    while(!eas_list_is_empty(&g_timer_list)) {
        pos = eas_list_peek_head(&g_timer_list);
        struct eas_timer *timer = eas_list_entry(pos, struct eas_timer, node);    

        if(!CLOCK_EXPIRED(timer->expire_ticks, ticks)) {
            break;
        }

        eas_list_remove(pos);

        timer->fn(timer->arg);
                                                
    }
    arch_irq_restore(flag);

}


void eas_timer_init(struct eas_timer *timer, eas_timer_expire_t fn, void *arg)
{
    timer->fn = fn;
    timer->arg = arg;
    eas_list_node_init(&(timer->node));
}

void eas_timer_start(struct eas_timer *timer, eas_tick_t duration)
{
    unsigned int flag = arch_irq_lock();
    timer->expire_ticks = eas_tick_get() + duration;

    if (eas_list_node_in_list(&timer->node))
        eas_list_remove(&timer->node);

    struct eas_list_node *pos;

    eas_list_for_each(&g_timer_list, pos) {
        struct eas_timer *t =
            eas_list_entry(pos, struct eas_timer, node);
        if(CLOCK_EXPIRED(timer->expire_ticks, t->expire_ticks)) {
            break;
        }
    }
    eas_list_insert_before(&g_timer_list, pos, &timer->node);
    
    arch_irq_restore(flag);
}