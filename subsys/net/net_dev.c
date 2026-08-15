/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network device management
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/sys/printk.h>

#include <eas/net/err.h>
#include <eas/net/net_dev.h>

struct net_dev *net_dev_add(struct net_dev *dev, void *state, net_dev_init_fn init,
                            net_dev_input_fn input)
{
    if (dev == NULL)
        return NULL;

    memset(dev, 0, sizeof(*dev));
    dev->state      = state;
    dev->input      = input;
    dev->mtu        = 1500;
    dev->hwaddr_len = NET_DEV_MAC_LEN;

    if (init != NULL) {
        if (init(dev) != NET_ERR_OK) {
            printk("net_dev_add: driver init failed\n");
            return NULL;
        }
    }

    return dev;
}

void net_dev_set_link_up(struct net_dev *dev)
{
    if (dev == NULL)
        return;
    dev->flags |= NET_DEV_FLAG_LINK_UP;
}

void net_dev_set_link_down(struct net_dev *dev)
{
    if (dev == NULL)
        return;
    dev->flags &= ~NET_DEV_FLAG_LINK_UP;
}
