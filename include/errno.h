/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Minimal errno definitions
 *
 * The bare-metal riscv64-unknown-elf toolchain has no libc headers, so
 * we provide just the errno constants the kernel uses.  On hosted
 * builds (host tests) the system <errno.h> is preferred via the
 * __has_include guard below.
 */

#ifndef EAS_ERRNO_H
#define EAS_ERRNO_H

#ifndef __ASSEMBLER__

#if defined(__has_include_next)
#if __has_include_next(<errno.h>)
#include_next <errno.h>
#endif
#endif

#ifndef EINVAL
#define EINVAL  22
#endif

#ifndef ENOMEM
#define ENOMEM  12
#endif

#ifndef ENOSPC
#define ENOSPC  28
#endif

#ifndef ETIMEDOUT
#define ETIMEDOUT  110
#endif

#endif /* __ASSEMBLER__ */

#endif /* EAS_ERRNO_H */
