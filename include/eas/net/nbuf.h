/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network buffer (nbuf) - flat contiguous packet buffer
 *
 * A single heap allocation per packet with pre-reserved headroom for
 * pushing protocol headers (Ethernet -> IP -> TCP/UDP) on the TX path,
 * and for stripping them on the RX path.  This mirrors the Linux
 * sk_buff "reserve / push / pull" philosophy and littleIP's lpbuf,
 * avoiding the complexity of chained pbufs.
 *
 * Layout in memory:
 *
 *   +--------------------------------------+
 *   | struct nbuf | <headroom> | <payload> |
 *   +--------------------------------------+
 *   ^             ^           ^
 *   head          payload     payload + len
 *
 *   head     points to the start of the backing store (fixed)
 *   payload  points to the first valid data byte (moves with push/pull)
 *   len      number of valid bytes starting at payload
 *   SIZE     total backing-store capacity (excluding the struct)
 *
 * Header operations:
 *   nbuf_push(nbuf, n)      move payload backward by n, len += n (prepend header)
 *   nbuf_pull(nbuf, n)      move payload forward by n, len -= n (strip header)
 *
 * Each nbuf is reference-counted so it can be shared (e.g. pended in
 * ARP while also referenced by the caller).  nbuf_free() decrements
 * and frees at zero.
 */

#ifndef NET_NBUF_H
#define NET_NBUF_H

#include <stddef.h>
#include <stdint.h>

#include <eas/slist.h>
#include <eas/net/err.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Ethernet + IP + TCP header sizes for headroom calculation. */
#define NET_NBUF_ETH_HLEN  14u
#define NET_NBUF_IPv4_HLEN 20u
/* TCP header plus room for a 4-byte MSS option. */
#define NET_NBUF_TCP_HLEN 24u
#define NET_NBUF_UDP_HLEN 8u

/**
 * Default total headroom reserved on allocation, enough to push
 * Ethernet + IP + TCP headers (14 + 20 + 20 = 54).
 */
#define NET_NBUF_HEADROOM (NET_NBUF_ETH_HLEN + NET_NBUF_IPv4_HLEN + NET_NBUF_TCP_HLEN)

/**
 * Default payload capacity per nbuf.  Sized to hold a full TCP segment
 * (MSS + headers) so the vast majority of packets need exactly one
 * nbuf.  Oversized frames can use a larger allocation via
 * nbuf_alloc().
 */
#define NET_NBUF_PAYLOAD_SIZE 1600u

struct nbuf {
	uint8_t *head;
	uint8_t *payload;
	uint16_t len;
	uint16_t size;
	uint8_t ref;
	uint8_t flags;
};

/** This nbuf carries a broadcast Ethernet frame (RX). */
#define NBUF_FLAG_BROADCAST 0x01u
/** This nbuf carries a multicast Ethernet frame (RX). */
#define NBUF_FLAG_MULTICAST 0x02u
/** An Ethernet header has been pushed (TX): the frame is
 * wire-complete.  Set by net_ethernet_out(); the TCP retransmit
 * path uses it to skip segments still parked in an ARP pending
 * queue (no Ethernet header yet). */
#define NBUF_FLAG_ETH_HDR 0x04u

/**
 * @brief Allocate an nbuf with custom headroom and payload size.
 *
 * Served from the devicetree-described static pool set
 * (eas,nbuf-pools) when a pool's block budget fits -- the smallest
 * fitting class wins, a full class falls through to the next larger
 * one.  Boards without an nbuf-pools node, and requests beyond every
 * class's budget or with every pool exhausted, go to the heap.
 *
 * @param headroom  Bytes to reserve before the data area.
 * @param size   Maximum payload capacity needed.
 * @return Pointer on success, NULL on out-of-memory.
 */
struct nbuf *nbuf_alloc(uint16_t headroom, uint16_t size);

/**
 * @brief Build every DT-described pool's free list.
 *
 * Called once from net_init(); without it the pool free lists start
 * empty and every allocation runs on the heap.
 */
void nbuf_init(void);

/**
 * @brief Decrement the reference count and free if it reaches zero.
 *
 * @param nb  Buffer to free (may be NULL, no-op).
 */
void nbuf_free(struct nbuf *nb);

/**
 * @brief Prepend @p size bytes to the front of the buffer.
 *
 * Moves @c payload backward and increases @c len.  Returns a pointer to
 * the newly exposed region so the caller can fill in a header.
 *
 * @param nb    Buffer.
 * @param size  Bytes to prepend.
 * @return Pointer to the new payload, or NULL if insufficient headroom.
 */
void *nbuf_push(struct nbuf *nb, uint16_t size);

/**
 * @brief Strip @p size bytes from the front of the buffer.
 *
 * Moves @c payload forward and decreases @c len.
 *
 * @param nb    Buffer.
 * @param size  Bytes to strip.
 * @return Pointer to the old payload (the stripped data), or NULL if
 *         @p size exceeds @c len.
 */
void *nbuf_pull(struct nbuf *nb, uint16_t size);

/**
 * @brief Get a pointer to data at @p offset from payload.
 *
 * @param nb     Buffer.
 * @param offset Byte offset from payload.
 * @return Pointer into the buffer, or NULL if offset exceeds len.
 */
void *nbuf_data(const struct nbuf *nb, uint16_t offset);

/**
 * @brief Append @p size bytes to the tail of the buffer (RX drivers).
 *
 * After DMA wrote @p size bytes into the data area, the driver calls
 * this to publish them: moves @c tail semantics into @c len, mirroring
 * Linux @c skb_put().  The space must fit in the remaining capacity.
 *
 * @param nb   Buffer.
 * @param size Bytes received (to append).
 * @return Pointer to the appended region, or NULL if it exceeds the
 *         backing-store capacity.
 */
void *nbuf_put(struct nbuf *nb, uint16_t size);

/** Total headroom available before payload. */
static inline uint16_t nbuf_headroom(const struct nbuf *nb)
{
	return (uint16_t)(nb->payload - nb->head);
}

/** Increment the reference count.  Use when multiple owners need to
 * retain the same buffer (e.g. a tracked TCP segment that must survive
 * past the TX path which also consumes a reference). */
static inline void nbuf_ref(struct nbuf *nb)
{
	if (nb != NULL)
		nb->ref++;
}

#ifdef __cplusplus
}
#endif

#endif /* NET_NBUF_H */
