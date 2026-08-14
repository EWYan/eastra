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

/**
 * Compute the one's-complement sum over a contiguous region and return
 * it folded into 16 bits (NOT inverted).  The caller inverts for the
 * final checksum field.
 */
static uint32_t chksum_partial(const void *data, uint16_t len, uint32_t sum)
{
    const uint8_t *p = data;

    while (len > 1) {
        uint16_t word = (uint16_t)((uint16_t)p[0] << 8) | p[1];
        sum += word;
        p += 2;
        len -= 2;
    }
    if (len == 1)
        sum += (uint16_t)p[0] << 8;

    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);

    return sum;
}

uint16_t net_chksum(const void *data, uint16_t len)
{
    uint32_t sum = chksum_partial(data, len, 0);
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

uint16_t net_chksum_ip(const void *ip_hdr, uint16_t len)
{
    return net_chksum(ip_hdr, len);
}

/**
 * Compute the pseudo-header checksum over src/dst IP, protocol, and
 * length.  Returns the partial (non-folded, non-inverted) sum.
 */
static uint32_t chksum_pseudo(uint32_t src_ip, uint32_t dst_ip, uint8_t proto, uint16_t seg_len,
                              uint32_t sum)
{
    sum += (src_ip >> 16) & 0xFFFF;
    sum += src_ip & 0xFFFF;
    sum += (dst_ip >> 16) & 0xFFFF;
    sum += dst_ip & 0xFFFF;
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
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

uint16_t net_chksum_udp(const struct nbuf *nb, uint32_t src_ip, uint32_t dst_ip, uint16_t udp_len)
{
    uint32_t sum = 0;
    sum          = chksum_pseudo(src_ip, dst_ip, 17, udp_len, sum);
    sum          = chksum_nbuf(nb, udp_len, sum);
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    uint16_t result = (uint16_t)(~sum);
    if (result == 0)
        result = 0xFFFF;
    return result;
}
