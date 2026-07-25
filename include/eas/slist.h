/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Singly-linked list implementation
 *
 * Headless singly-linked list: the list is identified by a plain
 * @ref eas_slist_node pointer variable held by the caller, and each
 * node carries only a single @c next pointer.  The end of the list
 * is marked by @c NULL.
 *
 * There is no separate list-descriptor struct and no tail cache, so:
 *   - Per-node overhead is one pointer.
 *   - prepend / remove-head are O(1).
 *   - append / remove-tail / remove-arbitrary / length are O(N).
 *
 * Use eas_slist for lightweight LIFO stacks or simple FIFO queues
 * where memory footprint matters more than tail-side performance.
 */

#ifndef EAS_SLIST_H
#define EAS_SLIST_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

struct eas_slist_node {
    struct eas_slist_node *next;
};

/** A list is just a pointer to its head node (or NULL when empty). */
typedef struct eas_slist_node *eas_slist_t;

#define eas_slist_entry(ptr, type, member) \
    ((type *)((uintptr_t)(ptr) - offsetof(type, member)))

#define EAS_SLIST_INIT(name) NULL

#define EAS_SLIST_DECLARE(name) \
    eas_slist_t name = EAS_SLIST_INIT(name)

#define EAS_SLIST_NODE_INIT(name) { NULL }

static inline void eas_slist_init(eas_slist_t *list)
{
    *list = NULL;
}

static inline void eas_slist_node_init(struct eas_slist_node *node)
{
    node->next = NULL;
}

static inline bool eas_slist_is_empty(const eas_slist_t *list)
{
    return *list == NULL;
}

static inline struct eas_slist_node *eas_slist_peek_head(const eas_slist_t *list)
{
    return *list;
}

static inline struct eas_slist_node *eas_slist_peek_tail(const eas_slist_t *list)
{
    struct eas_slist_node *pos = *list;
    if (pos == NULL)
        return NULL;
    while (pos->next != NULL)
        pos = pos->next;
    return pos;
}

static inline struct eas_slist_node *eas_slist_peek_next(const struct eas_slist_node *node)
{
    return node->next;
}

static inline void eas_slist_prepend(eas_slist_t *list,
                                     struct eas_slist_node *node)
{
    node->next = *list;
    *list = node;
}

static inline void eas_slist_append(eas_slist_t *list,
                                    struct eas_slist_node *node)
{
    node->next = NULL;
    if (*list == NULL) {
        *list = node;
        return;
    }
    struct eas_slist_node *pos = *list;
    while (pos->next != NULL)
        pos = pos->next;
    pos->next = node;
}

static inline void eas_slist_insert_after(struct eas_slist_node *after,
                                          struct eas_slist_node *node)
{
    node->next = after->next;
    after->next = node;
}

static inline struct eas_slist_node *eas_slist_remove_head(eas_slist_t *list)
{
    struct eas_slist_node *node = *list;
    if (node != NULL) {
        *list = node->next;
        node->next = NULL;
    }
    return node;
}

/**
 * @brief Remove @p node from @p list.
 *
 * O(N) because the previous node has to be located by walking the list.
 * Returns true if the node was found and removed, false otherwise.
 */
static inline bool eas_slist_remove(eas_slist_t *list,
                                    struct eas_slist_node *node)
{
    struct eas_slist_node *prev = NULL;
    struct eas_slist_node *pos;

    for (pos = *list; pos != NULL; pos = pos->next) {
        if (pos == node) {
            if (prev == NULL)
                *list = node->next;
            else
                prev->next = node->next;
            node->next = NULL;
            return true;
        }
        prev = pos;
    }
    return false;
}

static inline unsigned int eas_slist_length(const eas_slist_t *list)
{
    unsigned int n = 0;
    const struct eas_slist_node *pos;
    for (pos = *list; pos != NULL; pos = pos->next)
        n++;
    return n;
}

#define eas_slist_for_each(list, node) \
    for ((node) = *(list); \
         (node) != NULL; \
         (node) = (node)->next)

#define eas_slist_for_each_safe(list, node, tmp) \
    for ((node) = *(list), \
         (tmp) = ((node) != NULL) ? (node)->next : NULL; \
         (node) != NULL; \
         (node) = (tmp), \
         (tmp) = ((node) != NULL) ? (node)->next : NULL)

#define eas_slist_for_each_entry(list, entry, type, member) \
    for ((entry) = (*(list) != NULL) ? \
                    eas_slist_entry(*(list), type, member) : NULL; \
         (entry) != NULL; \
         (entry) = ((entry)->member.next != NULL) ? \
                    eas_slist_entry((entry)->member.next, type, member) : NULL)

#define eas_slist_for_each_entry_safe(list, entry, tmp, type, member) \
    for ((entry) = (*(list) != NULL) ? \
                    eas_slist_entry(*(list), type, member) : NULL, \
         (tmp) = ((entry) != NULL && (entry)->member.next != NULL) ? \
                    eas_slist_entry((entry)->member.next, type, member) : NULL; \
         (entry) != NULL; \
         (entry) = (tmp), \
         (tmp) = ((entry) != NULL && (entry)->member.next != NULL) ? \
                    eas_slist_entry((entry)->member.next, type, member) : NULL)

#endif /* EAS_SLIST_H */
