/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Slim doubly-linked list implementation
 *
 * Sentinel-based circular doubly-linked list.  Unlike @ref eas_mlist,
 * nodes carry only next/prev pointers -- no owning-list back-pointer
 * and no node counter -- so each node is exactly two pointers wide.
 *
 * Trade-offs vs. eas_mlist:
 *   - Smaller per-node overhead (2 pointers vs. 3 pointers + count).
 *   - O(1) push/pop/insert/remove.
 *   - O(N) length query (walk the list).
 *   - No cheap "which list does this node belong to?" test; only a
 *     coarse "is this node currently linked?" check via
 *     eas_dlist_node_in_list().
 *
 * Use eas_dlist when memory is tight and per-list membership queries
 * are not needed; use eas_mlist when O(1) length / membership is
 * required.
 */

#ifndef EAS_DLIST_H
#define EAS_DLIST_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

struct eas_dlist_node {
    struct eas_dlist_node *next;
    struct eas_dlist_node *prev;
};

struct eas_dlist {
    struct eas_dlist_node head; /* 哨兵节点 */
};

#define eas_dlist_entry(ptr, type, member) ((type *)((uintptr_t)(ptr) - offsetof(type, member)))

#define EAS_DLIST_INIT(name)           \
    {                                  \
        {                              \
            &(name).head, &(name).head \
        }                              \
    }

#define EAS_DLIST_DECLARE(name) struct eas_dlist name = EAS_DLIST_INIT(name)

#define EAS_DLIST_NODE_INIT(name) \
    {                             \
        NULL, NULL                \
    }

static inline void eas_dlist_init(struct eas_dlist *list)
{
    list->head.next = &list->head;
    list->head.prev = &list->head;
}

static inline void eas_dlist_node_init(struct eas_dlist_node *node)
{
    node->prev = NULL;
    node->next = NULL;
}

static inline bool eas_dlist_is_empty(const struct eas_dlist *list)
{
    return list->head.next == &list->head;
}

static inline bool eas_dlist_node_in_list(const struct eas_dlist_node *node)
{
    return node->next != NULL && node->prev != NULL;
}

static inline struct eas_dlist_node *eas_dlist_peek_head(struct eas_dlist *list)
{
    struct eas_dlist_node *first = list->head.next;
    return (first == &list->head) ? NULL : first;
}

static inline struct eas_dlist_node *eas_dlist_peek_tail(struct eas_dlist *list)
{
    struct eas_dlist_node *last = list->head.prev;
    return (last == &list->head) ? NULL : last;
}

static inline void eas_dlist_add(struct eas_dlist_node *node, struct eas_dlist_node *prev,
                                 struct eas_dlist_node *next)
{
    node->prev = prev;
    node->next = next;
    prev->next = node;
    next->prev = node;
}

static inline void eas_dlist_append(struct eas_dlist *list, struct eas_dlist_node *node)
{
    eas_dlist_add(node, list->head.prev, &list->head);
}

static inline void eas_dlist_prepend(struct eas_dlist *list, struct eas_dlist_node *node)
{
    eas_dlist_add(node, &list->head, list->head.next);
}

static inline void eas_dlist_insert_after(struct eas_dlist_node *after, struct eas_dlist_node *node)
{
    eas_dlist_add(node, after, after->next);
}

static inline void eas_dlist_insert_before(struct eas_dlist_node *before,
                                           struct eas_dlist_node *node)
{
    eas_dlist_add(node, before->prev, before);
}

static inline void eas_dlist_remove(struct eas_dlist_node *node)
{
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev       = NULL;
    node->next       = NULL;
}

static inline struct eas_dlist_node *eas_dlist_remove_head(struct eas_dlist *list)
{
    struct eas_dlist_node *node = eas_dlist_peek_head(list);
    if (node != NULL)
        eas_dlist_remove(node);
    return node;
}

static inline struct eas_dlist_node *eas_dlist_remove_tail(struct eas_dlist *list)
{
    struct eas_dlist_node *node = eas_dlist_peek_tail(list);
    if (node != NULL)
        eas_dlist_remove(node);
    return node;
}

static inline unsigned int eas_dlist_length(const struct eas_dlist *list)
{
    unsigned int n = 0;
    const struct eas_dlist_node *pos;
    for (pos = list->head.next; pos != &list->head; pos = pos->next)
        n++;
    return n;
}

#define eas_dlist_for_each(list, node) \
    for ((node) = (list)->head.next; (node) != &(list)->head; (node) = (node)->next)

#define eas_dlist_for_each_safe(list, node, tmp)                                    \
    for ((node) = (list)->head.next, (tmp) = (node)->next; (node) != &(list)->head; \
         (node) = (tmp), (tmp) = (node)->next)

#define eas_dlist_for_each_entry(list, entry, type, member)          \
    for ((entry) = eas_dlist_entry((list)->head.next, type, member); \
         &(entry)->member != &(list)->head;                          \
         (entry) = eas_dlist_entry((entry)->member.next, type, member))

#define eas_dlist_for_each_entry_safe(list, entry, tmp, type, member)   \
    for ((entry) = eas_dlist_entry((list)->head.next, type, member),    \
        (tmp)    = eas_dlist_entry((entry)->member.next, type, member); \
         &(entry)->member != &(list)->head;                             \
         (entry) = (tmp), (tmp) = eas_dlist_entry((entry)->member.next, type, member))

#endif /* EAS_DLIST_H */
