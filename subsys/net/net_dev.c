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

#include <eas/dlist.h>
#include <eas/sys/printk.h>

#include <eas/net/err.h>
#include <eas/net/net_dev.h>

struct dlist net_dev_list = DLIST_INIT(net_dev_list);

void net_dev_init(void)
{
    dlist_init(&net_dev_list);
}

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
    dlist_node_init(&dev->list_node);

    if (init != NULL) {
        if (init(dev) != NET_ERR_OK) {
            printk("net_dev_add: driver init failed\n");
            return NULL;
        }
    }

    dlist_append(&net_dev_list, &dev->list_node);
    return dev;
}

void net_dev_remove(struct net_dev *dev)
{
    if (dev == NULL)
        return;
    if (dlist_node_in_list(&dev->list_node))
        dlist_remove(&dev->list_node);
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
