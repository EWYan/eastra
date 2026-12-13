/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Full-CJK font from the VFS (FatFs on SD) through lv_fs
 *
 * Companion to font_file.h.  Two pieces live here:
 *
 *   - a minimal lv_fs driver (letter EAS_LVGL_FS_LETTER) wrapping the
 *     VFS (<eas/fs/fs.h>: open/close/read/lseek/tell) -- just what
 *     upstream's binfont loader needs;
 *   - eas_lvgl_font_load_fatfs(): mount "/" via "fatfs" if not yet
 *     mounted, register the lv_fs driver, and load the bin font with
 *     dynamic_glyph_load = true.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/fs/fs.h>
#include <eas/log.h>

#include "font_file.h"

EAS_LOG_REGISTER(lvfont, CONFIG_LVGL_LOG_LEVEL);

/* ---- the root FAT volume, mounted once on first use ----------------- */

static struct eas_fs_mount s_mp = {
	.type = "fatfs",
	.mnt_point = "/",
};

static bool mount_once(void)
{
	if (eas_fs_is_mounted("/"))
		return true;

	int rc = eas_fs_mount(&s_mp);

	if (rc != 0) {
		EAS_LOG_WRN(lvfont, "no FAT volume at / (rc %d, card absent?)", rc);
		return false;
	}
	return true;
}

/* ---- lv_fs driver over VFS ------------------------------------------ */

static void *fs_open_cb(lv_fs_drv_t *drv, const char *path, lv_fs_mode_t mode)
{
	(void)drv;

	struct eas_fs_file *f = lv_malloc(sizeof(*f));

	if (f == NULL)
		return NULL;
	eas_fs_file_init(f);

	char vpath[96];

	if (path[0] == '/')
		lv_snprintf(vpath, sizeof(vpath), "%s", path);
	else
		lv_snprintf(vpath, sizeof(vpath), "/%s", path);

	uint32_t flags = (mode == LV_FS_MODE_RD) ? EAS_FS_O_READ : EAS_FS_O_RDWR;

	if (eas_fs_open(f, vpath, flags) != 0) {
		lv_free(f);
		return NULL;
	}
	return f;
}

static lv_fs_res_t fs_close_cb(lv_fs_drv_t *drv, void *file_p)
{
	(void)drv;

	(void)eas_fs_close((struct eas_fs_file *)file_p);
	lv_free(file_p);
	return LV_FS_RES_OK;
}

static lv_fs_res_t fs_read_cb(lv_fs_drv_t *drv, void *file_p, void *buf, uint32_t btr, uint32_t *br)
{
	(void)drv;

	int n = eas_fs_read((struct eas_fs_file *)file_p, buf, (size_t)btr);

	if (n < 0)
		return LV_FS_RES_UNKNOWN;
	*br = (uint32_t)n;
	return LV_FS_RES_OK;
}

static lv_fs_res_t fs_seek_cb(lv_fs_drv_t *drv, void *file_p, uint32_t pos, lv_fs_whence_t whence)
{
	(void)drv;

	/* The binfont loader only seeks absolute positions. */
	if (whence != LV_FS_SEEK_SET)
		return LV_FS_RES_NOT_IMP;
	if (eas_fs_lseek((struct eas_fs_file *)file_p, (int32_t)pos, EAS_FS_SEEK_SET) != 0)
		return LV_FS_RES_UNKNOWN;
	return LV_FS_RES_OK;
}

static lv_fs_res_t fs_tell_cb(lv_fs_drv_t *drv, void *file_p, uint32_t *pos_p)
{
	(void)drv;

	int32_t pos = eas_fs_tell((struct eas_fs_file *)file_p);

	if (pos < 0)
		return LV_FS_RES_UNKNOWN;
	*pos_p = (uint32_t)pos;
	return LV_FS_RES_OK;
}

static lv_fs_drv_t s_fs_drv;

static void fs_register_once(void)
{
	if (s_fs_drv.letter != '\0')
		return;

	lv_fs_drv_init(&s_fs_drv);
	s_fs_drv.letter = EAS_LVGL_FS_LETTER;
	/* Upstream's bit-iterator reads the glyph stream byte by
	 * byte and seeks over bitmaps between glyph headers; the
	 * lv_fs cache makes those sequential hits and turns each
	 * refill into one multi-KB read. */
	s_fs_drv.cache_size = 4096;
	s_fs_drv.open_cb = fs_open_cb;
	s_fs_drv.close_cb = fs_close_cb;
	s_fs_drv.read_cb = fs_read_cb;
	s_fs_drv.seek_cb = fs_seek_cb;
	s_fs_drv.tell_cb = fs_tell_cb;
	lv_fs_drv_register(&s_fs_drv);
}

/* ---- the one-call loader -------------------------------------------- */

const lv_font_t *eas_lvgl_font_load_fatfs(const char *path)
{
	if (!mount_once())
		return NULL;
	fs_register_once();

	char lpath[64];

	lv_snprintf(lpath, sizeof(lpath), "%c:/%s", EAS_LVGL_FS_LETTER, path);

	const lv_binfont_dsc_t dsc = {
		.path = lpath,
		.dynamic_glyph_load = true,
	};
	lv_font_t *font = lv_binfont_create_ex(&dsc);

	if (font == NULL) {
		EAS_LOG_ERR(lvfont, "bin font '%s' unusable", path);
		return NULL;
	}

	lv_mem_monitor_t mon;

	lv_mem_monitor(&mon);
	EAS_LOG_INF(lvfont, "'%s' up; lvgl heap %u free of %u", path, (unsigned)mon.free_size,
		    (unsigned)mon.total_size);
	return font;
}
