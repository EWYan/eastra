/*
 * Copyright (c) 2026 eastra contributors
 */

#include <eas/sys/ring_buf.h>
#include <string.h>

#define RING_BUF_MIN(a, b) ((a) < (b) ? (a) : (b))

bool ring_buf_init(ring_buf_t *ring_buf, void *buffer, size_t size)
{
    if (ring_buf == NULL || buffer == NULL || size < 2)
        return false;

    ring_buf->head = 0;
    ring_buf->tail = 0;
    ring_buf->size = size;
    ring_buf->buffer = buffer;
    return true;
}

size_t ring_buf_get_size(const ring_buf_t *ring_buf)
{
    if (ring_buf == NULL || ring_buf->size < 2)
        return 0;

    if (ring_buf->head >= ring_buf->tail)
        return ring_buf->head - ring_buf->tail;

    return ring_buf->size - ring_buf->tail + ring_buf->head;
}

size_t ring_buf_get_space(const ring_buf_t *ring_buf)
{
    if (ring_buf == NULL || ring_buf->size < 2)
        return 0;

    return ring_buf->size - ring_buf_get_size(ring_buf) - 1;
}

bool ring_buf_is_full(const ring_buf_t *ring_buf)
{
    return ring_buf_get_space(ring_buf) == 0;
}

bool ring_buf_is_empty(const ring_buf_t *ring_buf)
{
    return ring_buf_get_size(ring_buf) == 0;
}

void ring_buf_move_tail(ring_buf_t *ring_buf, size_t size)
{
    if (ring_buf == NULL || size > ring_buf_get_size(ring_buf))
        return;

    ring_buf->tail = (ring_buf->tail + size) % ring_buf->size;
}

void ring_buf_move_head(ring_buf_t *ring_buf, size_t size)
{
    if (ring_buf == NULL || size > ring_buf_get_space(ring_buf))
        return;

    ring_buf->head = (ring_buf->head + size) % ring_buf->size;
}

bool ring_buf_is_less_or_equal(const ring_buf_t *ring_buf,
                               size_t left, size_t right)
{
    if (ring_buf == NULL || ring_buf->size < 2 ||
        left >= ring_buf->size || right >= ring_buf->size)
        return false;

    size_t left_offset =
        (left + ring_buf->size - ring_buf->tail) % ring_buf->size;
    size_t right_offset =
        (right + ring_buf->size - ring_buf->tail) % ring_buf->size;
    return left_offset <= right_offset;
}

size_t ring_buf_add_data(ring_buf_t *ring_buf, size_t offset,
                         const void *data, size_t size)
{
    if (ring_buf == NULL || data == NULL || ring_buf->size < 2)
        return 0;

    size_t space = ring_buf_get_space(ring_buf);
    if (offset >= space)
        return 0;

    size_t count = RING_BUF_MIN(size, space - offset);
    size_t head = (ring_buf->head + offset) % ring_buf->size;
    size_t first = RING_BUF_MIN(ring_buf->size - head, count);

    memcpy(&ring_buf->buffer[head], data, first);
    if (count > first)
        memcpy(ring_buf->buffer, (const uint8_t *)data + first,
               count - first);

    if (offset == 0)
        ring_buf->head = (ring_buf->head + count) % ring_buf->size;

    return count;
}

size_t ring_buf_get_data(ring_buf_t *ring_buf, size_t offset,
                         void *data, size_t size, bool peek)
{
    if (ring_buf == NULL || data == NULL || ring_buf->size < 2)
        return 0;

    size_t used = ring_buf_get_size(ring_buf);
    if (offset >= used)
        return 0;

    size_t count = RING_BUF_MIN(size, used - offset);
    size_t tail = (ring_buf->tail + offset) % ring_buf->size;
    size_t first = RING_BUF_MIN(ring_buf->size - tail, count);

    memcpy(data, &ring_buf->buffer[tail], first);
    if (count > first)
        memcpy((uint8_t *)data + first, ring_buf->buffer, count - first);

    if (offset == 0 && !peek)
        ring_buf->tail = (ring_buf->tail + count) % ring_buf->size;

    return count;
}

size_t ring_buf_trim(ring_buf_t *ring_buf, size_t size)
{
    if (ring_buf == NULL || ring_buf->size < 2)
        return 0;

    size_t used = ring_buf_get_size(ring_buf);
    if (size >= used) {
        ring_buf->head = ring_buf->tail;
        return 0;
    }

    ring_buf->head =
        (ring_buf->head + ring_buf->size - size) % ring_buf->size;
    return used - size;
}
