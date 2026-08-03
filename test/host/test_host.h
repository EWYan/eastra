/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * Host-side test helpers for the arch stub layer.
 */

#ifndef EAS_TEST_HOST_H
#define EAS_TEST_HOST_H

#include <stdbool.h>

/*
 * Set the ISR context flag used by the host arch_in_isr() stub.
 * Tests call this to simulate running inside / outside an interrupt.
 */
void eas_host_set_isr(bool in_isr);

#endif /* EAS_TEST_HOST_H */
