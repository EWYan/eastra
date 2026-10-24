/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief SNTP client (RFC 4330) over the BSD socket layer
 *
 * One 48-byte SNTPv4 request, one reply: the server's transmit
 * timestamp (bytes 40..43, seconds since 1900) converted to a Unix
 * epoch.  Blocking with a 3 s receive timeout; callers own the
 * retry policy.  A socket-level consumer of the public headers
 * only -- no reach into the stack's packet path.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/socket.h>
#include <eas/net/sntp.h>

#define SNTP_PORT_DEFAULT 123u
#define SNTP_PKT_LEN      48u
#define SNTP_EPOCH_1970   2208988800u /* seconds between 1900 and 1970 */

bool sntp_query(const char *server, uint16_t port, unsigned int *utc_out)
{
	uint32_t ip;
	uint8_t pkt[SNTP_PKT_LEN];
	struct sockaddr_in dst;
	struct timeval tv = {.tv_sec = 3, .tv_usec = 0};
	int s;

	if (server == NULL || utc_out == NULL)
		return false;
	if (!ipv4_parse(server, &ip) || ip == 0)
		return false;
	if (port == 0)
		port = SNTP_PORT_DEFAULT;

	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0)
		return false;

	memset(&dst, 0, sizeof(dst));
	dst.sin_family = AF_INET;
	dst.sin_port = net_htons(port);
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

	if (secs < SNTP_EPOCH_1970)
		return false;
	*utc_out = secs - SNTP_EPOCH_1970;
	return true;
}
