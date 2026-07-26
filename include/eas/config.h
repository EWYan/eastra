/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Build configuration wrapper
 *
 * When the project is built with Kconfig, <generated/autoconf.h> defines
 * CONFIG_* macros and is included automatically by the build system.
 * For host-side tests (or builds without Kconfig) we provide sensible
 * defaults here so the code compiles standalone.
 */

#ifndef EAS_CONFIG_H
#define EAS_CONFIG_H

#ifdef CONFIG_EAS_KCONFIG
#include <generated/autoconf.h>
#else

/* Defaults for non-Kconfig builds (e.g. host tests). */
#ifndef CONFIG_EAS_HEAP_MAX_REGIONS
#define CONFIG_EAS_HEAP_MAX_REGIONS 1
#endif

#ifndef CONFIG_EAS_HEAP_MIN_SHIFT
#define CONFIG_EAS_HEAP_MIN_SHIFT 5
#endif

#ifndef CONFIG_EAS_HEAP_MAX_SHIFT
#define CONFIG_EAS_HEAP_MAX_SHIFT 22
#endif

#ifndef CONFIG_EAS_HEAP_VALIDATE
#define CONFIG_EAS_HEAP_VALIDATE 0
#endif

#ifndef CONFIG_EAS_HEAP_STATS
#define CONFIG_EAS_HEAP_STATS 1
#endif

#ifndef CONFIG_EAS_HEAP_FREE_CHECK
#define CONFIG_EAS_HEAP_FREE_CHECK 0
#endif

#ifndef CONFIG_EAS_MALLOC_DEFAULT_HEAP
#define CONFIG_EAS_MALLOC_DEFAULT_HEAP 1
#endif

#ifndef CONFIG_EAS_TICKS_PER_SEC
#define CONFIG_EAS_TICKS_PER_SEC 1000
#endif

#ifndef CONFIG_EAS_THREAD_NAME_SIZE
#define CONFIG_EAS_THREAD_NAME_SIZE 16
#endif

#ifndef CONFIG_EAS_IDLE_STACK_SIZE
#define CONFIG_EAS_IDLE_STACK_SIZE 1024
#endif

#ifndef CONFIG_EAS_MAIN_STACK_SIZE
#define CONFIG_EAS_MAIN_STACK_SIZE 4096
#endif

#ifndef CONFIG_EAS_ISR_STACK_SIZE
#define CONFIG_EAS_ISR_STACK_SIZE 4096
#endif

#ifndef CONFIG_EAS_CLINT_TIMER_INTERVAL
#define CONFIG_EAS_CLINT_TIMER_INTERVAL 10000
#endif

#ifndef CONFIG_EAS_PLIC_IRQ_NUM
#define CONFIG_EAS_PLIC_IRQ_NUM 53
#endif

#ifndef CONFIG_EAS_BOARD_UART0_IRQ
#define CONFIG_EAS_BOARD_UART0_IRQ 10
#endif

#ifndef CONFIG_CONSOLE_RX_BUFSIZE
#define CONFIG_CONSOLE_RX_BUFSIZE 128
#endif

#ifndef CONFIG_CONSOLE_TX_BUFSIZE
#define CONFIG_CONSOLE_TX_BUFSIZE 128
#endif

#endif /* CONFIG_EAS_KCONFIG */

#endif /* EAS_CONFIG_H */
