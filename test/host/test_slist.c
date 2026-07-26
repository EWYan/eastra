/*
 * Copyright (c) 2026 eastra contributors
 *
 * Host-side test for include/eas/slist.h.
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <eas/slist.h>

struct item {
    int v;
    struct eas_slist_node node;
};

static void test_init_empty(void)
{
    struct eas_slist list;
    eas_slist_init(&list);

    assert(eas_slist_is_empty(&list));
    assert(eas_slist_length(&list) == 0);
    assert(eas_slist_peek_head(&list) == NULL);
    assert(eas_slist_peek_tail(&list) == NULL);

    EAS_SLIST_DECLARE(l2);
    assert(eas_slist_is_empty(&l2));

    printf("  init/empty OK\n");
}

static void test_append_prepend(void)
{
    struct eas_slist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_slist_init(&list);
    eas_slist_append(&list, &a.node);
    eas_slist_append(&list, &b.node);
    eas_slist_prepend(&list, &c.node);

    /* Order: c, a, b */
    assert(eas_slist_length(&list) == 3);

    struct eas_slist_node *n = eas_slist_peek_head(&list);
    assert(eas_slist_entry(n, struct item, node)->v == 3);
    n = eas_slist_peek_next(n);
    assert(eas_slist_entry(n, struct item, node)->v == 1);
    n = eas_slist_peek_next(n);
    assert(eas_slist_entry(n, struct item, node)->v == 2);
    assert(eas_slist_peek_next(n) == NULL);

    assert(eas_slist_entry(eas_slist_peek_tail(&list),
                           struct item, node)->v == 2);

    printf("  append/prepend OK\n");
}

static void test_insert_after(void)
{
    struct eas_slist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_slist_init(&list);
    eas_slist_append(&list, &a.node);
    eas_slist_append(&list, &c.node);

    /* Insert b between a and c */
    eas_slist_insert_after(&a.node, &b.node);
    assert(eas_slist_length(&list) == 3);

    struct eas_slist_node *n = eas_slist_peek_head(&list);
    assert(eas_slist_entry(n, struct item, node)->v == 1);
    n = n->next;
    assert(eas_slist_entry(n, struct item, node)->v == 2);
    n = n->next;
    assert(eas_slist_entry(n, struct item, node)->v == 3);

    /* Insert at the tail via insert_after */
    struct item d = {4, {0}};
    eas_slist_insert_after(&c.node, &d.node);
    assert(eas_slist_entry(eas_slist_peek_tail(&list),
                           struct item, node)->v == 4);

    printf("  insert_after OK\n");
}

static void test_remove(void)
{
    struct eas_slist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_slist_init(&list);
    eas_slist_append(&list, &a.node);
    eas_slist_append(&list, &b.node);
    eas_slist_append(&list, &c.node);

    /* Remove middle */
    assert(eas_slist_remove(&list, &b.node) == true);
    assert(eas_slist_length(&list) == 2);
    /* Removing again should fail */
    assert(eas_slist_remove(&list, &b.node) == false);

    /* Remove head via remove_head */
    assert(eas_slist_remove_head(&list) == &a.node);
    assert(eas_slist_length(&list) == 1);

    /* Remove last remaining */
    assert(eas_slist_remove(&list, &c.node) == true);
    assert(eas_slist_is_empty(&list));

    /* Remove from empty */
    assert(eas_slist_remove_head(&list) == NULL);

    printf("  remove OK\n");
}

static void test_iterate(void)
{
    struct eas_slist list;
    struct item items[5];

    eas_slist_init(&list);
    for (int i = 0; i < 5; i++) {
        items[i].v = i;
        eas_slist_append(&list, &items[i].node);
    }

    int expected = 0;
    struct eas_slist_node *n;
    eas_slist_for_each(&list, n) {
        assert(eas_slist_entry(n, struct item, node)->v == expected++);
    }
    assert(expected == 5);

    /* for_each_entry */
    expected = 0;
    struct item *it;
    eas_slist_for_each_entry(&list, it, struct item, node) {
        assert(it->v == expected++);
    }
    assert(expected == 5);

    /* for_each_safe -- remove every element */
    struct eas_slist_node *tmp;
    eas_slist_for_each_safe(&list, n, tmp) {
        eas_slist_remove(&list, n);
    }
    assert(eas_slist_is_empty(&list));

    printf("  iterate OK\n");
}

int main(void)
{
    test_init_empty();
    test_append_prepend();
    test_insert_after();
    test_remove();
    test_iterate();

    printf("\nAll slist tests passed.\n");
    return 0;
}
