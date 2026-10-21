/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Minimal SNTP client (UDP/123) for the studio clock
 *
 * Sends one 48-byte SNTPv4 request and reads the server's transmit
 * timestamp (bytes 40..43, seconds since 1900).  A 3 s receive
 * timeout keeps the caller (the studio worker thread) responsive;
 * the PC peer is scripts/sntp_server.py in this directory, or any
 * NTP server reachable on the direct cable.
 */

#include <string.h>

#include <eas/config.h>
#include <eas/net/net.h>
#include <eas/net/socket.h>

#include "sntp.h"

#define SNTP_PORT_DEFAULT 123u
#define SNTP_PKT_LEN      48u
#define NTP_EPOCH_1970    2208988800u /* seconds between 1900 and 1970 */

/* "a.b.c.d" -> network-order u32; 0 on malformed input. */
static uint32_t ip_from_string(const char *s)
{
	uint32_t ip = 0;

	for (unsigned int field = 0; field < 4u; field++) {
		unsigned int v = 0;
		unsigned int digits = 0;

		while (*s >= '0' && *s <= '9') {
			v = v * 10u + (unsigned int)(*s++ - '0');
			if (++digits > 3u || v > 255u)
				return 0;
		}
		ip = (ip << 8) | v;
		if (field < 3u) {
			if (*s != '.')
				return 0;
			s++;
		}
	}
	if (*s != '\0')
		return 0;
	return net_htonl(ip);
}

bool sntp_fetch(const char *server, unsigned int *utc_out)
{
	uint32_t ip = ip_from_string(server);
	uint8_t pkt[SNTP_PKT_LEN];
	struct sockaddr_in dst;
	struct timeval tv = {.tv_sec = 3, .tv_usec = 0};
	int s;

	if (ip == 0)
		return false;

	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0)
		return false;

	memset(&dst, 0, sizeof(dst));
	dst.sin_family = AF_INET;
	dst.sin_port = net_htons((uint16_t)CONFIG_SAMPLE_LVGL_STUDIO_SNTP_PORT);
	dst.sin_addr.s_addr = ip;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

	memset(pkt, 0, sizeof(pkt));
	pkt[0] = 0x23; /* LI=0, VN=4, Mode=3 (client) */

	if (sendto(s, pkt, sizeof(pkt), (const struct sockaddr *)&dst, sizeof(dst)) !=
	    (int)sizeof(pkt)) {
		closesocket(s);
		return false;
	}

	uint8_t resp[SNTP_PKT_LEN];
	struct sockaddr_in from;
	socklen_t from_len = sizeof(from);
	int n = recvfrom(s, resp, sizeof(resp), (struct sockaddr *)&from, &from_len);

	closesocket(s);
	if (n < (int)sizeof(resp))
		return false;
	if ((resp[0] & 0x07) != 4u && (resp[0] & 0x07) != 2u)
		return false; /* not a server/broadcast reply */
	if (resp[1] == 0)
		return false; /* stratum 0: kiss-o'-death */

	uint32_t secs = ((uint32_t)resp[40] << 24) | ((uint32_t)resp[41] << 16) |
			((uint32_t)resp[42] << 8) | (uint32_t)resp[43];

	if (secs < NTP_EPOCH_1970)
		return false;
	*utc_out = secs - NTP_EPOCH_1970;
	return true;
}
