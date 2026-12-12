/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Internet checksum implementation (RFC 1071)
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <eas/net/checksum.h>
#include <eas/net/nbuf.h>
#include <eas/net/net.h>

/**
 * Compute the one's-complement sum over a contiguous region and return
 * it as an unfolded 32-bit accumulator in big-endian 16-bit word order.
 *
 * One's-complement addition is endian-invariant: summing native-endian
 * 32-bit words with end-around carry (8 bytes per pass) avoids per-word
 * byte-swapping on the inner loop.  The 32-bit accumulator is folded to
 * 16 bits once at the end and byte-swapped once on little-endian hosts
 * to match big-endian word order.
 */
static uint32_t chksum_partial(const void *data, uint16_t len, uint32_t sum)
{
	const uint8_t *p = data;

	if (len >= 8u) {
		uint32_t acc = 0;

		while (len >= 8u) {
			uint32_t v0, v1, tmp;

			memcpy(&v0, p, 4u);
			memcpy(&v1, p + 4u, 4u);
			tmp = acc + v0;
			if (tmp < acc)
				tmp++;
			acc = tmp + v1;
			if (acc < tmp)
				acc++;
			p += 8u;
			len -= 8u;
		}
		acc = (acc & 0xFFFFu) + (acc >> 16);
		acc = (acc & 0xFFFFu) + (acc >> 16);
#if !defined(__BYTE_ORDER__) || (__BYTE_ORDER__ != __ORDER_BIG_ENDIAN__)
		acc = ((acc & 0x00FFu) << 8) | ((acc >> 8) & 0x00FFu);
#endif
		sum += acc;
	}
	while (len > 1) {
		uint16_t word = (uint16_t)((uint16_t)p[0] << 8 | p[1]);
		sum += word;
		p += 2;
		len -= 2;
	}
	if (len == 1)
		sum += (uint16_t)p[0] << 8;

	return sum;
}

/** Fold carries and return the final inverted checksum in network
 * byte order, ready to store into a header field. */
static uint16_t chksum_finish(uint32_t sum)
{
	while (sum >> 16)
		sum = (sum & 0xFFFF) + (sum >> 16);
	return net_htons((uint16_t)(~sum));
}

uint16_t net_chksum(const void *data, uint16_t len)
{
	return chksum_finish(chksum_partial(data, len, 0));
}

uint16_t net_chksum_ip(const void *ip_hdr, uint16_t len)
{
	return net_chksum(ip_hdr, len);
}

/**
 * Compute the pseudo-header checksum over src/dst IP, protocol, and
 * length.  Returns the partial (non-folded, non-inverted) sum.  IPs are
 * in network byte order; each on-wire 16-bit word is added as such.
 */
static uint32_t chksum_pseudo(uint32_t src_ip, uint32_t dst_ip, uint8_t proto, uint16_t seg_len,
			      uint32_t sum)
{
	sum += net_ntohs((uint16_t)(src_ip >> 16));
	sum += net_ntohs((uint16_t)src_ip);
	sum += net_ntohs((uint16_t)(dst_ip >> 16));
	sum += net_ntohs((uint16_t)dst_ip);
	sum += (uint16_t)proto;
	sum += seg_len;
	return sum;
}

/**
 * Sum @p len bytes of an nbuf chain starting at the head's payload.
 * The RFC 1071 sum runs over the byte STREAM, not per node: an
 * odd-length node's last byte pairs with the next node's first as
 * one 16-bit word (carried across the seam), and a final odd byte
 * is zero-padded -- so a chain and its flat image sum identically.
 */
static uint32_t chksum_nbuf(const struct nbuf *nb, uint16_t len, uint32_t sum)
{
	bool have_pending = false;
	uint16_t pending = 0; /* high byte of a word split at a seam */

	for (; nb != NULL && len != 0; nb = nb->next) {
		uint16_t take = (nb->len < len) ? nb->len : len;
		const uint8_t *p = nb->payload;

		len = (uint16_t)(len - take);
		if (have_pending && take != 0) {
			sum += (uint16_t)(pending | p[0]);
			p++;
			take--;
			have_pending = false;
		}
		if ((take & 1u) != 0) {
			/* feed the even prefix, keep the last byte pending */
			sum = chksum_partial(p, (uint16_t)(take - 1u), sum);
			pending = (uint16_t)((uint16_t)p[take - 1u] << 8);
			have_pending = true;
		} else {
			sum = chksum_partial(p, take, sum);
		}
	}
	if (have_pending)
		sum += pending; /* zero-pad the stream's final odd byte */
	return sum;
}

uint16_t net_chksum_tcp(const struct nbuf *nb, uint32_t src_ip, uint32_t dst_ip, uint16_t tcp_len)
{
	uint32_t sum = 0;
	sum = chksum_pseudo(src_ip, dst_ip, 6, tcp_len, sum);
	sum = chksum_nbuf(nb, tcp_len, sum);
	return chksum_finish(sum);
}

uint16_t net_chksum_udp(const struct nbuf *nb, uint32_t src_ip, uint32_t dst_ip, uint16_t udp_len)
{
	uint32_t sum = 0;
	sum = chksum_pseudo(src_ip, dst_ip, 17, udp_len, sum);
	sum = chksum_nbuf(nb, udp_len, sum);
	uint16_t result = chksum_finish(sum);
	if (result == 0)
		result = net_htons(0xFFFF);
	return result;
}

bool net_chksum_udp_verify(const struct nbuf *nb, uint32_t src_ip, uint32_t dst_ip,
			   uint16_t udp_len)
{
	uint32_t sum = chksum_pseudo(src_ip, dst_ip, 17, udp_len, 0);

	sum = chksum_nbuf(nb, udp_len, sum);

	/* Fold test: the one's-complement sum over the pseudo-header and
	 * the whole datagram -- checksum field INCLUDED -- must fold to
	 * 0xFFFF for a valid message.  (The TX helper cannot be reused
	 * here: net_chksum_udp computes the field value for a header
	 * whose checksum is still zero, and its RFC 768 0 -> 0xFFFF
	 * remap would report 0xFFFF for every valid datagram.) */
	while (sum >> 16)
		sum = (sum & 0xFFFFu) + (sum >> 16);
	return (uint16_t)sum == 0xFFFFu;
}
