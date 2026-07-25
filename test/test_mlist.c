/*
 * Copyright (c) 2026 eastra contributors
 *
 * Host-side test for include/eas/mlist.h.
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <eas/mlist.h>

struct item {
    int v;
    struct eas_mlist_node node;
};

static void test_init_empty(void)
{
    struct eas_mlist list;
    eas_mlist_init(&list);

    assert(eas_mlist_is_empty(&list));
    assert(eas_mlist_length(&list) == 0);
    assert(eas_mlist_peek_head(&list) == NULL);
    assert(eas_mlist_peek_tail(&list) == NULL);

    EAS_MLIST_DECLARE(l2);
    assert(eas_mlist_is_empty(&l2));

    printf("  init/empty OK\n");
}

static void test_append_prepend(void)
{
    struct eas_mlist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_mlist_init(&list);
    eas_mlist_append(&list, &a.node);
    eas_mlist_append(&list, &b.node);
    eas_mlist_prepend(&list, &c.node);

    /* Order should now be: c, a, b */
    assert(eas_mlist_length(&list) == 3);
    assert(!eas_mlist_is_empty(&list));

    struct eas_mlist_node *n = eas_mlist_peek_head(&list);
    assert(eas_mlist_entry(n, struct item, node)->v == 3);
    n = n->next;
    assert(eas_mlist_entry(n, struct item, node)->v == 1);
    n = n->next;
    assert(eas_mlist_entry(n, struct item, node)->v == 2);

    assert(eas_mlist_entry(eas_mlist_peek_tail(&list),
                          struct item, node)->v == 2);

    printf("  append/prepend OK\n");
}

static void test_insert(void)
{
    struct eas_mlist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_mlist_init(&list);
    eas_mlist_append(&list, &a.node);
    eas_mlist_append(&list, &c.node);

    /* Insert b between a and c */
    eas_mlist_insert_after(&list, &a.node, &b.node);
    assert(eas_mlist_length(&list) == 3);

    struct eas_mlist_node *n = eas_mlist_peek_head(&list);
    assert(eas_mlist_entry(n, struct item, node)->v == 1);
    assert(eas_mlist_entry(n->next, struct item, node)->v == 2);
    assert(eas_mlist_entry(n->next->next, struct item, node)->v == 3);

    /* Insert before b */
    struct item x = {99, {0}};
    eas_mlist_insert_before(&list, &b.node, &x.node);
    /* Order: a, x, b, c */
    n = eas_mlist_peek_head(&list);
    assert(eas_mlist_entry(n, struct item, node)->v == 1);
    assert(eas_mlist_entry(n->next, struct item, node)->v == 99);
    assert(eas_mlist_entry(n->next->next, struct item, node)->v == 2);
    assert(eas_mlist_entry(n->next->next->next, struct item, node)->v == 3);

    printf("  insert OK\n");
}

static void test_remove(void)
{
    struct eas_mlist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_mlist_init(&list);
    eas_mlist_append(&list, &a.node);
    eas_mlist_append(&list, &b.node);
    eas_mlist_append(&list, &c.node);

    /* Remove middle */
    eas_mlist_remove(&b.node);
    assert(eas_mlist_length(&list) == 2);
    assert(!eas_mlist_node_in_list(&b.node));
    assert(eas_mlist_node_in(&a.node, &list));

    /* Remove head/tail */
    assert(eas_mlist_remove_head(&list) == &a.node);
    assert(eas_mlist_remove_tail(&list) == &c.node);
    assert(eas_mlist_is_empty(&list));
    assert(eas_mlist_remove_head(&list) == NULL);
    assert(eas_mlist_remove_tail(&list) == NULL);

    printf("  remove OK\n");
}

static void test_membership(void)
{
    struct eas_mlist l1, l2;
    struct item a = {1, {0}};

    eas_mlist_init(&l1);
    eas_mlist_init(&l2);
    eas_mlist_node_init(&a.node);
    assert(!eas_mlist_node_in_list(&a.node));

    eas_mlist_append(&l1, &a.node);
    assert(eas_mlist_node_in_list(&a.node));
    assert(eas_mlist_node_in(&a.node, &l1));
    assert(!eas_mlist_node_in(&a.node, &l2));

    eas_mlist_remove(&a.node);
    assert(!eas_mlist_node_in_list(&a.node));
    assert(!eas_mlist_node_in(&a.node, &l1));

    printf("  membership OK\n");
}

static void test_iterate(void)
{
    struct eas_mlist list;
    struct item items[5];

    eas_mlist_init(&list);
    for (int i = 0; i < 5; i++) {
        items[i].v = i;
        eas_mlist_append(&list, &items[i].node);
    }

    /* eas_mlist_for_each */
    int expected = 0;
    struct eas_mlist_node *n;
    eas_mlist_for_each(&list, n) {
        assert(eas_mlist_entry(n, struct item, node)->v == expected++);
    }
    assert(expected == 5);

    /* eas_mlist_for_each_entry */
    expected = 0;
    struct item *it;
    eas_mlist_for_each_entry(&list, it, struct item, node) {
        assert(it->v == expected++);
    }
    assert(expected == 5);

    /* eas_mlist_for_each_safe -- remove every element while iterating */
    struct eas_mlist_node *tmp;
    eas_mlist_for_each_safe(&list, n, tmp) {
        eas_mlist_remove(n);
    }
    assert(eas_mlist_is_empty(&list));

    printf("  iterate OK\n");
}

int main(void)
{
    test_init_empty();
    test_append_prepend();
    test_insert();
    test_remove();
    test_membership();
    test_iterate();

    printf("\nAll mlist tests passed.\n");
    return 0;
}
