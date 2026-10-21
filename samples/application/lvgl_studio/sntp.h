/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

#ifndef EAS_SAMPLE_LVGL_STUDIO_SNTP_H
#define EAS_SAMPLE_LVGL_STUDIO_SNTP_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief One SNTP query against @p server ("a.b.c.d").
 *
 * Blocks up to ~3 s (receive timeout).  On success stores the
 * server's UTC time (seconds since 1970) in @p utc_out.
 *
 * @return true when a valid server reply was processed.
 */
bool sntp_fetch(const char *server, unsigned int *utc_out);

#endif /* EAS_SAMPLE_LVGL_STUDIO_SNTP_H */
