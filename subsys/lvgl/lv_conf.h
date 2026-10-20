/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief LVGL configuration for eastra
 *
 * Selected through LV_CONF_INCLUDE_SIMPLE (cmake defines it and
 * puts this directory on the include path for every LVGL source
 * and consumer).  Kept deliberately lean: software rendering to an
 * RGB565 panel, LVGL's built-in string/sprintf implementations
 * (the kernel's minimal libc has no vsnprintf), and allocations
 * routed to the kernel heap through the port's lv_malloc_core.
 *
 * Find the full option reference with defaults in the upstream
 * lv_conf_template.h; anything left undefined here falls back to
 * the upstream default.
 */

#ifndef LV_CONF_H
#define LV_CONF_H

/* ---------------- rendering target -------------------------------- */

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

#define LV_DEF_REFR_PERIOD       16 /* ms between full redraw passes */
#define LV_DPI_DEF               100
#define LV_INDEV_DEF_READ_PERIOD 10 /* ms between input reads */

/* ---------------- memory ------------------------------------------- */

/* The kernel heap backs lv_malloc()/friends through the port's
 * lv_malloc_core implementation (subsys/lvgl/lv_port.c); string
 * and sprintf stay LVGL's freestanding built-ins. */
#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CUSTOM
#define LV_USE_STDLIB_STRING  LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN

/* ---------------- OS / logging -------------------------------------- */

/* One thread (the port's) drives everything; LVGL creates none of
 * its own, so no osal locks are compiled in. */
#define LV_USE_OS  LV_OS_NONE
#define LV_USE_LOG 0

/* ---------------- software draw ------------------------------------- */

#define LV_USE_DRAW_SW                   1
#define LV_DRAW_SW_DRAW_UNIT_CNT         1
#define LV_DRAW_SW_COMPLEX               1 /* masks: rounded corners, shadows */
#define LV_USE_DRAW_SW_COMPLEX_GRADIENTS 0

/* Formats the renderer may be asked to produce: the panel is
 * RGB565; A8/AL88 masks serve font glyphs and opa layers. */
#define LV_DRAW_SW_SUPPORT_RGB565                 1
#define LV_DRAW_SW_SUPPORT_RGB565_SWAPPED         0
#define LV_DRAW_SW_SUPPORT_RGB565A8               0
#define LV_DRAW_SW_SUPPORT_RGB888                 0
#define LV_DRAW_SW_SUPPORT_XRGB8888               0
#define LV_DRAW_SW_SUPPORT_ARGB8888               0
#define LV_DRAW_SW_SUPPORT_ARGB8888_PREMULTIPLIED 0
#define LV_DRAW_SW_SUPPORT_L8                     0
#define LV_DRAW_SW_SUPPORT_AL88                   1
#define LV_DRAW_SW_SUPPORT_A8                     1
#define LV_DRAW_SW_SUPPORT_I1                     0

#define LV_CACHE_DEF_SIZE             0
#define LV_IMAGE_HEADER_CACHE_DEF_CNT 0

/* ---------------- fonts / themes ------------------------------------ */

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT       &lv_font_montserrat_14

#define LV_USE_THEME_DEFAULT  1
#define LV_THEME_DEFAULT_DARK 1
#define LV_USE_THEME_SIMPLE   0
#define LV_USE_THEME_MONO     0

/* ---------------- layouts / widgets --------------------------------- */

#define LV_USE_FLEX 1
#define LV_USE_GRID 0

#define LV_USE_ANIMIMG      0
#define LV_USE_ARC          1
#define LV_USE_BAR          1
#define LV_USE_BUTTON       1
#define LV_USE_BUTTONMATRIX 0
#define LV_USE_CALENDAR     0
#define LV_USE_CANVAS       0
#define LV_USE_CHART        0
#define LV_USE_CHECKBOX     1
#define LV_USE_DROPDOWN     0
#define LV_USE_IMAGE        1
#define LV_USE_IMAGEBUTTON  0
#define LV_USE_IME          0
#define LV_USE_KEYBOARD     0
#define LV_USE_LABEL        1
#define LV_USE_LED          0
#define LV_USE_LINE         0
#define LV_USE_LIST         0
#define LV_USE_MENU         0
#define LV_USE_MSGBOX       0
#define LV_USE_ROLLER       0
#define LV_USE_SCALE        0
#define LV_USE_SLIDER       1
#define LV_USE_SPAN         0
#define LV_USE_SPINBOX      0
#define LV_USE_SPINNER      1
#define LV_USE_SWITCH       1
#define LV_USE_TABLE        0
#define LV_USE_TABVIEW      0
#define LV_USE_TEXTAREA     0
#define LV_USE_TILEVIEW     0
#define LV_USE_WIN          0

#endif /* LV_CONF_H */
