/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Net-subsystem internal interface
 *
 * Declared in subsys/net (not the public include tree); entries here
 * are only used by other net-subsystem translation units.
 */

#ifndef NET_H_INTERNAL
#define NET_H_INTERNAL

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Allocate an ephemeral port (49152-65535) not bound by any
 *        TCP or UDP socket.
 *
 * Caller must hold net_lock.
 *
 * @return A free port number, or 0 if none available.
 */
uint16_t net_ephemeral_port(void);

#endif /* NET_H_INTERNAL */
