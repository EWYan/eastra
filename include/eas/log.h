/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Structured logging subsystem
 *
 * Design sketch (see subsys/log/log.c for the machinery):
 *
 *   EAS_LOG_REGISTER(gt9, CONFIG_GT9XXX_LOG_LEVEL);   // file scope
 *   ...
 *   EAS_LOG_ERR("bad id %02x", id);
 *   EAS_LOG_WRN / EAS_LOG_INF / EAS_LOG_DBG
 *
 * - Four levels (err/wrn/inf/dbg) with compile-time per-module
 *   filtering: a message whose level exceeds the module's
 *   registered compile-time level is compiled out -- no format,
 *   no call, no stack.
 * - Runtime filtering on top: the shell can narrow (never widen)
 *   a module's level live ("log level gt9 dbg").
 * - Deferred output: every accepted message is pre-formatted
 *   into a lock-free-enough byte ring and a low-priority drain
 *   thread writes it to the backend.  Log calls never block and
 *   never take the console lock -- logging from an ISR or a
 *   workqueue callback is safe (the deadlock that motivated this
 *   subsystem was a workqueue blocked writing the console while
 *   holding the shell's lock path).
 * - When the ring is full messages are dropped and counted; the
 *   drain thread reports the loss once.  Logging must never
 *   back-pressure the system.
 * - printk() stays for early boot and panic paths (before the
 *   drain thread exists); after boot, this subsystem owns
 *   structured output.
 */

#ifndef EAS_LOG_H
#define EAS_LOG_H

#include <eas/config.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Log levels, ordered by severity. */
enum eas_log_level {
	EAS_LOG_LEVEL_OFF = 0,
	EAS_LOG_LEVEL_ERR = 1,
	EAS_LOG_LEVEL_WRN = 2,
	EAS_LOG_LEVEL_INF = 3,
	EAS_LOG_LEVEL_DBG = 4,
};

/** Parse "off"/"err"/... to a level, -1 on no match. */
int eas_log_level_parse(const char *name);

/** One module's state: name is stable static storage, level is
 *  the runtime filter (never above the compile-time cap). */
struct eas_log_module {
	const char *name;
	unsigned char runtime_level;
	unsigned char compile_level;
};

/**
 * @brief Declare a log module for this translation unit.
 *
 * @p mod        short module name (a C identifier, used in output
 *               and the "log level" shell command)
 * @p comp_level compile-time ceiling (a EAS_LOG_LEVEL_* value or a
 *               CONFIG_*_LOG_LEVEL); messages above it vanish at
 *               compile time.
 */
#define EAS_LOG_REGISTER(mod, comp_level)                                            \
	static struct eas_log_module __eas_log_mod_##mod __attribute__((unused)) = { \
		.name = #mod,                                                        \
		.runtime_level = (comp_level),                                       \
		.compile_level = (comp_level),                                       \
	}

/**
 * @brief Define a log module shared across translation units.
 *
 * Like @ref EAS_LOG_REGISTER, but the module object has external
 * linkage so sibling files (e.g. other TUs of the same subsystem)
 * can log through it after @ref EAS_LOG_MODULE_DECLARE -- one
 * name, one runtime-level filter, one entry in "log list".
 * Define once, in the owning TU.
 */
#define EAS_LOG_MODULE_DEFINE(mod, comp_level)        \
	struct eas_log_module __eas_log_mod_##mod = { \
		.name = #mod,                         \
		.runtime_level = (comp_level),        \
		.compile_level = (comp_level),        \
	}

/**
 * @brief Use a module defined with @ref EAS_LOG_MODULE_DEFINE in
 *        another translation unit.
 */
#define EAS_LOG_MODULE_DECLARE(mod) extern struct eas_log_module __eas_log_mod_##mod

/* Internal: the emit entry point (log.c). */
void eas_log_emit(struct eas_log_module *mod, unsigned int level, const char *fmt, ...)
	__attribute__((format(printf, 3, 4)));

/** @cond INTERNAL */
#define EAS_LOG_MOD_OF(mod) ((struct eas_log_module *)&__eas_log_mod_##mod)

#define EAS_LOG_CHECK(mod, lvl) (EAS_LOG_MOD_OF(mod)->runtime_level >= (lvl))
/** @endcond */

/** Emit an error message (severe, unrecoverable states). */
#define EAS_LOG_ERR(mod, ...)                                                              \
	do {                                                                               \
		if (EAS_LOG_CHECK(mod, EAS_LOG_LEVEL_ERR))                                 \
			eas_log_emit(EAS_LOG_MOD_OF(mod), EAS_LOG_LEVEL_ERR, __VA_ARGS__); \
	} while (0)

/** Emit a warning (unusual, worth investigating). */
#define EAS_LOG_WRN(mod, ...)                                                              \
	do {                                                                               \
		if (EAS_LOG_CHECK(mod, EAS_LOG_LEVEL_WRN))                                 \
			eas_log_emit(EAS_LOG_MOD_OF(mod), EAS_LOG_LEVEL_WRN, __VA_ARGS__); \
	} while (0)

/** Emit an informational message. */
#define EAS_LOG_INF(mod, ...)                                                              \
	do {                                                                               \
		if (EAS_LOG_CHECK(mod, EAS_LOG_LEVEL_INF))                                 \
			eas_log_emit(EAS_LOG_MOD_OF(mod), EAS_LOG_LEVEL_INF, __VA_ARGS__); \
	} while (0)

/** Emit a debug message (developer-oriented detail). */
#define EAS_LOG_DBG(mod, ...)                                                              \
	do {                                                                               \
		if (EAS_LOG_CHECK(mod, EAS_LOG_LEVEL_DBG))                                 \
			eas_log_emit(EAS_LOG_MOD_OF(mod), EAS_LOG_LEVEL_DBG, __VA_ARGS__); \
	} while (0)

/** Bring up the drain thread (idempotent).  Registered as a
 *  SYSTEM-level EAS_SYS_INIT entry (prio 5), so it starts with
 *  the system automatically; a manual call from thread context
 *  stays valid.
 *
 *  @return 0 on success (or already up), -1 on thread-create
 *  failure. */
int eas_log_init(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_LOG_H */
