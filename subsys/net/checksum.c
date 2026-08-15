/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Internet checksum implementation (RFC 1071)
 */

#include <stdint.h>
#include <string.h>

#include <eas/net/checksum.h>
#include <eas/net/nbuf.h>
#include <eas/net/net.h>

/**
 * Compute the one's-complement sum over a contiguous region and return
 * it folded into 16 bits (NOT inverted).  The caller inverts for the
 * final checksum field.
 *
 * Words are assembled in network byte order (big-endian), matching the
 * on-wire layout the checksum is defined over.
 */
static uint32_t chksum_partial(const void *data, uint16_t len, uint32_t sum)
{
    const uint8_t *p = data;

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
 * Sum over an nbuf's data starting at head, for @p len bytes.
 * Since our nbufs are contiguous (not chained), this is a simple
 * contiguous sum.
 */
static uint32_t chksum_nbuf(const struct nbuf *nb, uint16_t len, uint32_t sum)
{
    uint16_t actual = (len > nb->len) ? nb->len : len;
    return chksum_partial(nb->payload, actual, sum);
}

uint16_t net_chksum_tcp(const struct nbuf *nb, uint32_t src_ip, uint32_t dst_ip, uint16_t tcp_len)
{
    uint32_t sum = 0;
    sum          = chksum_pseudo(src_ip, dst_ip, 6, tcp_len, sum);
    sum          = chksum_nbuf(nb, tcp_len, sum);
    return chksum_finish(sum);
}

uint16_t net_chksum_udp(const struct nbuf *nb, uint32_t src_ip, uint32_t dst_ip, uint16_t udp_len)
{
    uint32_t sum    = 0;
    sum             = chksum_pseudo(src_ip, dst_ip, 17, udp_len, sum);
    sum             = chksum_nbuf(nb, udp_len, sum);
    uint16_t result = chksum_finish(sum);
    if (result == 0)
        result = net_htons(0xFFFF);
    return result;
}
