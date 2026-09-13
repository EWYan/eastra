/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ICMP layer implementation
 *
 * Answers echo requests (the receiving half of ping) and emits
 * destination-unreachable errors for datagrams carrying protocols the
 * stack does not serve.  Outbound echo requests plus a one-slot latch
 * for the matching reply back a minimal ping client (the "ping" shell
 * command).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/sys/printk.h>

#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/icmp.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>
#include <eas/net/prot.h>

#include "icmp.h"
#include "net_if.h"

/** Quoted datagram in an error message: IP header + 8 payload bytes. */
#define ICMP_QUOTE_LEN (IPv4_HDR_LEN + 8u)

static net_err_t icmp_echo_send(uint32_t dst_ip, uint8_t type, uint16_t id, uint16_t seq);

/** Latched echo reply (single outstanding ping). */
static uint16_t g_reply_id;
static uint16_t g_reply_seq;
static uint32_t g_reply_src;
static bool g_reply_pending;

void icmp_input(struct nbuf *nb, struct net_if *iface, uint32_t src_ip, uint32_t dst_ip)
{
	if (nb == NULL || iface == NULL) {
		nbuf_free(nb);
		return;
	}

	if (nb->len < ICMP_HDR_LEN) {
		nbuf_free(nb);
		return;
	}

	struct icmp_hdr *icmp = nbuf_data(nb, 0);
	if (icmp == NULL) {
		nbuf_free(nb);
		return;
	}

	/* The checksum covers the whole message; a valid one folds to
	 * zero. */
	if (net_chksum(icmp, nb->len) != 0) {
		nbuf_free(nb);
		return;
	}

	if (icmp->type == ICMP_TYPE_ECHO) {
		/* Only answer unicast requests addressed to us: an
		 * interface with ip_addr 0 accepts everything, and
		 * replying to broadcast pings from an unset address
		 * would be nonsense. */
		if (nb->len < ICMP_ECHO_HDR_LEN || dst_ip != iface->ip_addr) {
			nbuf_free(nb);
			return;
		}

		struct icmp_echo_hdr *req = nbuf_data(nb, 0);
		net_err_t err = icmp_echo_send(src_ip, ICMP_TYPE_ECHO_REPLY, net_ntohs(req->id),
					       net_ntohs(req->seq));
		(void)err;
		nbuf_free(nb);
		return;
	}

	if (icmp->type == ICMP_TYPE_ECHO_REPLY) {
		if (nb->len >= ICMP_ECHO_HDR_LEN) {
			struct icmp_echo_hdr *rep = nbuf_data(nb, 0);

			g_reply_src = src_ip;
			g_reply_id = net_ntohs(rep->id);
			g_reply_seq = net_ntohs(rep->seq);
			g_reply_pending = true;
		}
		nbuf_free(nb);
		return;
	}

	/* Everything else (errors aimed at us, etc.) has no consumer
	 * in this stack yet. */
	nbuf_free(nb);
}

void icmp_dest_unreach(struct net_if *iface, uint32_t dst_ip, const uint8_t *orig_hdr,
		       uint16_t orig_len)
{
	if (iface == NULL || dst_ip == 0 || orig_hdr == NULL || orig_len < IPv4_HDR_LEN)
		return;

	/* Error rate is bounded by the input path (one per unknown
	 * protocol); teaching stack skips a dedicated rate limiter. */
	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, ICMP_HDR_LEN + 4u + ICMP_QUOTE_LEN);
	if (nb == NULL)
		return;

	uint8_t *msg = nbuf_put(nb, ICMP_HDR_LEN + 4u + ICMP_QUOTE_LEN);
	if (msg == NULL) {
		nbuf_free(nb);
		return;
	}

	struct icmp_hdr *icmp = (struct icmp_hdr *)msg;
	icmp->type = ICMP_TYPE_DST_UNREACH;
	icmp->code = ICMP_CODE_PROTO_UNREACH;
	icmp->chksum = 0;
	memset(msg + ICMP_HDR_LEN, 0, 4u); /* unused field */
	memcpy(msg + ICMP_HDR_LEN + 4u, orig_hdr, ICMP_QUOTE_LEN);

	icmp->chksum = net_chksum(msg, nb->len);

	net_err_t err = ipv4_output(nb, iface->ip_addr, dst_ip, IPv4_PROTO_ICMP, 0, 0, iface);
	if (err != NET_ERR_OK)
		nbuf_free(nb);
}

/** Build and send one echo message (request or reply) of the given
 * type.  Payload is a bare 8-byte echo header -- no data bytes. */
static net_err_t icmp_echo_send(uint32_t dst_ip, uint8_t type, uint16_t id, uint16_t seq)
{
	struct net_if *iface = ipv4_route(dst_ip);
	if (iface == NULL)
		return NET_ERR_RTE;

	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, ICMP_ECHO_HDR_LEN);
	if (nb == NULL)
		return NET_ERR_MEM;

	struct icmp_echo_hdr *echo = nbuf_put(nb, ICMP_ECHO_HDR_LEN);
	if (echo == NULL) {
		nbuf_free(nb);
		return NET_ERR_BUF;
	}

	echo->type = type;
	echo->code = 0;
	echo->chksum = 0;
	echo->id = net_htons(id);
	echo->seq = net_htons(seq);
	echo->chksum = net_chksum(echo, ICMP_ECHO_HDR_LEN);

	/* ipv4_output consumes nb only on success. */
	net_err_t err = ipv4_output(nb, iface->ip_addr, dst_ip, IPv4_PROTO_ICMP, 0, 0, iface);
	if (err != NET_ERR_OK)
		nbuf_free(nb);
	return err;
}

net_err_t icmp_echo_request(uint32_t dst_ip, uint16_t id, uint16_t seq)
{
	return icmp_echo_send(dst_ip, ICMP_TYPE_ECHO, id, seq);
}

bool icmp_echo_reply_take(uint16_t id, uint16_t seq, uint32_t *src_ip)
{
	if (!g_reply_pending || g_reply_id != id || g_reply_seq != seq)
		return false;

	g_reply_pending = false;
	if (src_ip != NULL)
		*src_ip = g_reply_src;
	return true;
}
