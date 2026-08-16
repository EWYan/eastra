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

#include <eas/device.h>
#include <eas/drivers/ethernet.h>

#include <eas/net/err.h>
#include <eas/net/nbuf.h>
#include <eas/net/net.h>
#include <eas/net/net_dev.h>
#include <eas/net/net_if.h>

net_err_t net_dev_init(struct net_dev *ndev, const struct device *dev)
{
    if (ndev == NULL || dev == NULL)
        return NET_ERR_ARG;

    memset(ndev, 0, sizeof(*ndev));
    ndev->dev        = dev;
    ndev->hwaddr_len = NET_DEV_MAC_LEN;
    ndev->flags      = NET_DEV_FLAG_ETHERNET | NET_DEV_FLAG_ETHARP |
                       NET_DEV_FLAG_BROADCAST;

    /* Backfill the stack-side view from the driver ops.  The link
     * starts down; the driver reports carrier via
     * net_dev_set_link_up() (or its start op already knows). */
    ethernet_get_mac(dev, ndev->hwaddr);
    ndev->mtu = ethernet_get_mtu(dev);
    return NET_ERR_OK;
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
