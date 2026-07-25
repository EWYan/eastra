/*
 * Copyright (c) 2026 eastra contributors
 */

#ifndef EAS_SYS_RINGBUF_H
#define EAS_SYS_RINGBUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ringbuf {
    size_t head;
    size_t tail;
    size_t size;
    uint8_t *buffer;
} ringbuf_t;

bool ringbuf_init(ringbuf_t *ringbuf, void *buffer, size_t size);

size_t ringbuf_get_size(const ringbuf_t *ringbuf);

size_t ringbuf_get_space(const ringbuf_t *ringbuf);

bool ringbuf_is_full(const ringbuf_t *ringbuf);

bool ringbuf_is_empty(const ringbuf_t *ringbuf);

void ringbuf_move_tail(ringbuf_t *ringbuf, size_t size);

void ringbuf_move_head(ringbuf_t *ringbuf, size_t size);

bool ringbuf_is_less_or_equal(const ringbuf_t *ringbuf,
                                 size_t left, size_t right);

size_t ringbuf_add_data(ringbuf_t *ringbuf, size_t offset,
                           const void *data, size_t size);

size_t ringbuf_get_data(ringbuf_t *ringbuf, size_t offset,
                           void *data, size_t size, bool peek);

size_t ringbuf_trim(ringbuf_t *ringbuf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* EAS_SYS_RINGBUF_H */
