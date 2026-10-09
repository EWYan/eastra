/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * eastra syscfg shim for NimBLE.
 *
 * NimBLE reads its build-time configuration through MYNEWT_VAL(x)
 * macros that newt generates into a syscfg/syscfg.h.  Outside a
 * Mynewt build the upstream checkout ships a static default one
 * (porting/nimble/include/syscfg/syscfg.h) whose values are all
 * #ifndef-guarded.
 *
 * This shim shadows that file on the include path and defines the
 * Kconfig-selected values first (so the upstream defaults yield to
 * them), then #include_next's the upstream defaults for everything
 * else -- the NuttX NimBLE integration uses the same trick.
 */

#ifndef EAS_BT_SYSCFG_SHIM_H
#define EAS_BT_SYSCFG_SHIM_H

#include <eas/config.h>

/*
 * Stack shape: host-only, talking to a controller firmware on the
 * network core.  Controller-to-host ACL flow control is mandatory
 * for the hci_ipc peer (it drops ACL otherwise).  Pairing stays
 * off: NimBLE's Security Manager crypto needs mbedTLS, which this
 * tree does not ship (no encryption -- advertising and GATT work).
 */
#define MYNEWT_VAL_BLE_HOST         (1)
#define MYNEWT_VAL_BLE_CONTROLLER   (0)
#define MYNEWT_VAL_BLE_HS_FLOW_CTRL (1)
#define MYNEWT_VAL_BLE_SM_LEGACY    (0)
#define MYNEWT_VAL_BLE_SM_SC        (0)

/* Kconfig bridge. */
#define MYNEWT_VAL_BLE_MAX_CONNECTIONS     (CONFIG_BT_MAX_CONN)
#define MYNEWT_VAL_BLE_VERSION             (CONFIG_BT_BLE_VERSION)
#define MYNEWT_VAL_MSYS_1_BLOCK_COUNT      (CONFIG_BT_MSYS_1_BLOCK_COUNT)
#define MYNEWT_VAL_MSYS_1_BLOCK_SIZE       (CONFIG_BT_MSYS_1_BLOCK_SIZE)
#define MYNEWT_VAL_BLE_TRANSPORT_EVT_SIZE  (CONFIG_BT_EVT_BUF_SIZE)
#define MYNEWT_VAL_BLE_SVC_GAP_DEVICE_NAME CONFIG_BT_DEVICE_NAME

/*
 * Everything else keeps the upstream defaults (transport pool
 * counts, ATT/GATT/GAP feature switches, ...).  #include_next
 * continues the search after this directory, landing on
 * porting/nimble/include/syscfg/syscfg.h.
 */
#include_next <syscfg/syscfg.h>

#endif /* EAS_BT_SYSCFG_SHIM_H */
