/*
 * Copyright (c) 2026 eastra contributors
 */

#ifndef EAS_DEVICE_H
#define EAS_DEVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct device {
    char     *name;
    uint8_t flags;
};

#ifdef __cplusplus
}
#endif

#endif /* EAS_DEVICE_H */
