/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * NimBLE NPL logging shim for eastra.
 *
 * nimble_npl_log.h expands BLE_NPL_LOG(lvl, ...) to
 * <module>_<lvl>(...) calls; the modules linked into this build are
 * BLE_HS_LOG and BLE_EATT_LOG.  Route them to printk, or compile
 * them out unless CONFIG_BT_DEBUG_LOG is set.
 */

#ifndef NIMBLE_NPL_OS_LOG_EAS_H
#define NIMBLE_NPL_OS_LOG_EAS_H

#include <eas/config.h>
#include <eas/sys/printk.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef CONFIG_BT_DEBUG_LOG
#define _EAS_BT_LOG_FN(mod, lvl)                             \
	static inline void mod##_##lvl(const char *fmt, ...) \
	{                                                    \
		printk("[bt:%s] " fmt, #lvl, ##__VA_ARGS__); \
	}
#else
#define _EAS_BT_LOG_FN(mod, lvl)                             \
	static inline void mod##_##lvl(const char *fmt, ...) \
	{                                                    \
		(void)fmt;                                   \
	}
#endif

/* The modules present in a host-only build. */
_EAS_BT_LOG_FN(BLE_HS_LOG, DEBUG)
_EAS_BT_LOG_FN(BLE_HS_LOG, INFO)
_EAS_BT_LOG_FN(BLE_HS_LOG, WARN)
_EAS_BT_LOG_FN(BLE_HS_LOG, ERROR)
_EAS_BT_LOG_FN(BLE_HS_LOG, CRITICAL)

_EAS_BT_LOG_FN(BLE_EATT_LOG, DEBUG)
_EAS_BT_LOG_FN(BLE_EATT_LOG, INFO)
_EAS_BT_LOG_FN(BLE_EATT_LOG, WARN)
_EAS_BT_LOG_FN(BLE_EATT_LOG, ERROR)
_EAS_BT_LOG_FN(BLE_EATT_LOG, CRITICAL)

#ifdef __cplusplus
}
#endif

#endif /* NIMBLE_NPL_OS_LOG_EAS_H */
