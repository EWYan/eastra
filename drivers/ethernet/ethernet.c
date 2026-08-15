/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Generic Ethernet NIC driver API implementation
 *
 * Thin wrappers that forward @c struct device calls through the
 * driver's @ref ethernet_driver_ops table, mapping missing hooks to
 * error codes so callers can probe for capability.
 */

#include <eas/drivers/ethernet.h>

const struct ethernet_driver_ops *ethernet_ops(const struct device *dev)
{
    return dev ? (const struct ethernet_driver_ops *)dev->api : NULL;
}

net_err_t ethernet_start(const struct device *dev)
{
    const struct ethernet_driver_ops *ops = ethernet_ops(dev);
    if (ops == NULL || ops->start == NULL)
        return NET_ERR_IF;
    return ops->start(dev);
}

net_err_t ethernet_send(const struct device *dev, const void *buf, size_t len)
{
    const struct ethernet_driver_ops *ops = ethernet_ops(dev);
    if (ops == NULL || ops->send == NULL)
        return NET_ERR_IF;
    return ops->send(dev, buf, len);
}

int ethernet_irq_rx_enable(const struct device *dev, bool enable)
{
    const struct ethernet_driver_ops *ops = ethernet_ops(dev);
    if (ops == NULL || ops->irq_rx_enable == NULL)
        return -ENOSYS;
    ops->irq_rx_enable(dev, enable);
    return 0;
}

int ethernet_get_mac(const struct device *dev, uint8_t *mac)
{
    const struct ethernet_driver_ops *ops = ethernet_ops(dev);
    if (ops == NULL || ops->get_mac == NULL)
        return -ENOSYS;
    ops->get_mac(dev, mac);
    return 0;
}

uint16_t ethernet_get_mtu(const struct device *dev)
{
    const struct ethernet_driver_ops *ops = ethernet_ops(dev);
    if (ops == NULL || ops->get_mtu == NULL)
        return 0;
    return ops->get_mtu(dev);
}
