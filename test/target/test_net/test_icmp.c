/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief "ping" shell command -- ICMP echo round-trip
 *
 * Sends four echo requests and waits for each reply, printing the
 * round-trip time.  The destination defaults to the QEMU user-network
 * gateway (10.0.2.2); pass a dotted address to target another host:
 *
 *   $ ping                       (QEMU: gateway 10.0.2.2)
 *   $ ping 192.168.1.5           (hardware: the PC)
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/clock.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>

#include <eas/net/icmp.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>

#include "test_assert.h"

EAS_TEST_DEFINE_COUNTER();

#define PING_COUNT   4u
#define PING_TIMEOUT 1000u   /* ms per request */
#define PING_ID      0x4252u /* "BR" */

/** Parse "a.b.c.d" into a network-byte-order IPv4 address; returns
 * false on malformed input. */
static bool parse_ipv4(const char *s, uint32_t *out)
{
	uint32_t ip = 0;
	unsigned octet = 0, seen = 0;

	for (; *s; s++) {
		if (*s == '.') {
			if (octet > 255u || seen == 3u)
				return false;
			ip = (ip << 8) | octet;
			octet = 0;
			seen++;
			continue;
		}
		if (*s < '0' || *s > '9')
			return false;
		octet = octet * 10u + (unsigned)(*s - '0');
		if (octet > 255u)
			return false;
	}
	if (seen != 3u || octet > 255u)
		return false;
	ip = (ip << 8) | octet;
	*out = net_htonl(ip);
	return true;
}

static void test_ping_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;

	uint32_t dest_ip = NET_MAKE_IP(10, 0, 2, 2);

	if (argc > 2 || (argc == 2 && !parse_ipv4(argv[1], &dest_ip))) {
		printk("usage: ping [a.b.c.d]\n");
		return;
	}

	if (net_if_default == NULL) {
		printk("ping: no network device\n");
		return;
	}

	EAS_TEST_RESET();

	printk("\n[ping] %u.%u.%u.%u, %u packets\n", NET_IP4_OCTET0(dest_ip),
	       NET_IP4_OCTET1(dest_ip), NET_IP4_OCTET2(dest_ip), NET_IP4_OCTET3(dest_ip),
	       PING_COUNT);

	uint32_t got = 0, total_ms = 0;

	for (uint16_t seq = 1; seq <= PING_COUNT; seq++) {
		eas_tick_t t0 = eas_tick_get();

		net_err_t err = icmp_echo_request(dest_ip, PING_ID, seq);
		if (err != NET_ERR_OK) {
			printk("  seq=%u: send failed (%d)\n", seq, err);
			continue;
		}

		uint32_t src_ip = 0;
		bool replied = false;

		for (uint32_t waited = 0; waited <= PING_TIMEOUT; waited += 20) {
			eas_thread_sleep(20);
			if (icmp_echo_reply_take(PING_ID, seq, &src_ip)) {
				replied = true;
				break;
			}
		}

		if (replied) {
			uint32_t rtt = EAS_TICKS_TO_MS(eas_tick_get() - t0);

			got++;
			total_ms += rtt;
			printk("  seq=%u: reply from %u.%u.%u.%u time=%ums\n", seq,
			       NET_IP4_OCTET0(src_ip), NET_IP4_OCTET1(src_ip),
			       NET_IP4_OCTET2(src_ip), NET_IP4_OCTET3(src_ip), rtt);
		} else {
			printk("  seq=%u: timeout\n", seq);
		}
	}

	TEST_CHECK(got > 0, "no replies (is the host reachable?)");

	if (got > 0)
		printk("\n[ping] %u/%u replies, avg %ums\n", got, PING_COUNT, total_ms / got);
	else
		printk("\n[ping] %d FAILURE(S)\n", EAS_TEST_FAILURES());
}

EAS_SHELL_CMD_ADD(ping, test_ping_cmd, "ping a host [a.b.c.d]");
