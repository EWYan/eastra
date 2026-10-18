/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Startup IPv4 configuration from Kconfig
 *
 * The deployment-configuration layer (Zephyr's net_config in
 * miniature): NIC drivers claim their interfaces unaddressed; this
 * applies the NET_MY_IPV4_* strings to the first registered
 * interface, brings it up and makes it the default route -- after
 * the hardware exists (i.e. after the board ran dt_init_late()).
 */

#include <stddef.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/init.h>
#include <eas/log.h>
#include <eas/net/net.h>
#include <eas/net/net_config.h>
#include <eas/net/net_if.h>

#include <generated/dt_devices.h>

EAS_LOG_MODULE_DECLARE(net);

/** "a.b.c.d" -> u32, host order (NET_MAKE_IP layout).  Returns 0 on
 *  success, -1 on malformed input. */
static int parse_ipv4(const char *s, uint32_t *out)
{
	uint32_t ip = 0;

	for (unsigned int field = 0; field < 4; field++) {
		unsigned int v = 0;
		unsigned int digits = 0;

		while (*s >= '0' && *s <= '9') {
			v = v * 10u + (unsigned int)(*s - '0');
			if (++digits > 3 || v > 255)
				return -1;
			s++;
		}
		if (digits == 0)
			return -1;
		ip = (ip << 8) | v;
		if (field < 3) {
			if (*s != '.')
				return -1;
			s++;
		}
	}
	if (*s != '\0')
		return -1;

	/* The stack stores IPv4 addresses in network byte order
	 * (NET_MAKE_IP packs through net_htonl); so does the parser. */
	*out = net_htonl(ip);
	return 0;
}

int net_config_init(void)
{
	uint32_t addr;
	uint32_t mask;
	uint32_t gw;
	struct net_if *iface = net_if_first();

	if (iface == NULL)
		return -1;
	if (parse_ipv4(CONFIG_NET_MY_IPV4_ADDR, &addr) != 0 ||
	    parse_ipv4(CONFIG_NET_MY_IPV4_NETMASK, &mask) != 0 ||
	    parse_ipv4(CONFIG_NET_MY_IPV4_GATEWAY, &gw) != 0)
		return -1;

	net_if_set_ipaddr(iface, addr);
	net_if_set_netmask(iface, mask);
	net_if_set_gw(iface, gw);
	net_if_set_up(iface);
	net_if_set_default(iface);
	return 0;
}

#ifdef DT_ETH_DEVICE_COUNT
/* SYSTEM-level auto-start (prio 60): the closing step of the net
 * chain -- stack init (prio 30), board NIC facts (prio 40), late
 * DT phase (prio 50), then addresses on the first interface.
 * Registered only when the board's devicetree actually has a NIC,
 * so NET-without-NIC builds stay quiet. */
static int net_config_entry(void)
{
	int rc = net_config_init();

	if (rc == 0)
		EAS_LOG_INF(net, "eth0 up");
	return rc;
}
EAS_SYS_INIT(net_config_entry, SYSTEM, 60);
#endif
