/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief FatFs VFS backend ("fatfs") over drive 0 (SD card)
 *
 * Encapsulates ChaN's FatFs completely behind <eas/fs/fs.h>: no consumer
 * outside subsys/fs/fatfs/ needs <ff.h> or ffconf.h.
 *
 * Volume, file, directory, and mkfs scratch objects live in EAS_EXT_RAM
 * (external FSMC SRAM on STM32F407ZG; normal BSS elsewhere) and are
 * explicitly zeroed on allocation/mount since .ext_ram is NOLOAD.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <ff.h>

#include <eas/compiler.h>
#include <eas/config.h>
#include <eas/fs/fs.h>
#include <eas/init.h>

#define FATFS_MAX_FILES CONFIG_FS_FATFS_MAX_FILES
#define FATFS_MAX_DIRS  CONFIG_FS_FATFS_MAX_DIRS

/* Heavy FatFs objects live in EAS_EXT_RAM (NOLOAD on STM32 -> zero
 * internal RAM cost); in-use flags live in zero-initialized .bss. */
static FATFS s_fatfs_vol EAS_EXT_RAM;
static bool s_vol_in_use;

static FIL s_file_pool[FATFS_MAX_FILES] EAS_EXT_RAM;
static bool s_file_used[FATFS_MAX_FILES];

static DIR s_dir_pool[FATFS_MAX_DIRS] EAS_EXT_RAM;
static bool s_dir_used[FATFS_MAX_DIRS];

static uint8_t s_mkfs_work[4096] EAS_EXT_RAM;

static int fatfs_err(FRESULT fr)
{
	switch (fr) {
		case FR_OK:
			return 0;
		case FR_NO_FILE:
		case FR_NO_PATH:
		case FR_INVALID_NAME:
			return -ENOENT;
		case FR_DENIED:
			return -EACCES;
		case FR_EXIST:
			return -EEXIST;
		case FR_INVALID_OBJECT:
			return -EBADF;
		case FR_WRITE_PROTECTED:
			return -EROFS;
		case FR_INVALID_DRIVE:
		case FR_NOT_ENABLED:
		case FR_NO_FILESYSTEM:
			return -ENODEV;
		case FR_NOT_ENOUGH_CORE:
			return -ENOMEM;
		case FR_TOO_MANY_OPEN_FILES:
			return -EMFILE;
		case FR_INVALID_PARAMETER:
			return -EINVAL;
		case FR_LOCKED:
		case FR_TIMEOUT:
		case FR_MKFS_ABORTED:
		case FR_DISK_ERR:
		case FR_INT_ERR:
		case FR_NOT_READY:
		default:
			return -EIO;
	}
}

static FIL *fatfs_alloc_file(void)
{
	for (unsigned int i = 0; i < FATFS_MAX_FILES; i++) {
		if (!s_file_used[i]) {
			s_file_used[i] = true;
			memset(&s_file_pool[i], 0, sizeof(FIL));
			return &s_file_pool[i];
		}
	}
	return NULL;
}

static void fatfs_free_file(FIL *f)
{
	for (unsigned int i = 0; i < FATFS_MAX_FILES; i++) {
		if (&s_file_pool[i] == f) {
			s_file_used[i] = false;
			return;
		}
	}
}

static DIR *fatfs_alloc_dir(void)
{
	for (unsigned int i = 0; i < FATFS_MAX_DIRS; i++) {
		if (!s_dir_used[i]) {
			s_dir_used[i] = true;
			memset(&s_dir_pool[i], 0, sizeof(DIR));
			return &s_dir_pool[i];
		}
	}
	return NULL;
}

static void fatfs_free_dir(DIR *d)
{
	for (unsigned int i = 0; i < FATFS_MAX_DIRS; i++) {
		if (&s_dir_pool[i] == d) {
			s_dir_used[i] = false;
			return;
		}
	}
}

static BYTE fatfs_translate_flags(uint32_t flags)
{
	BYTE mode = 0;

	if ((flags & EAS_FS_O_READ) != 0u)
		mode |= FA_READ;
	if ((flags & EAS_FS_O_WRITE) != 0u)
		mode |= FA_WRITE;

	/* Note: FatFs FA_OPEN_APPEND implies FA_OPEN_ALWAYS (creates missing
	 * files), so only use it when EAS_FS_O_CREATE is set; otherwise open
	 * existing (FA_OPEN_EXISTING = 0) and seek to EOF in fatfs_open(). */
	if ((flags & EAS_FS_O_CREATE) != 0u) {
		if ((flags & EAS_FS_O_TRUNC) != 0u)
			mode |= FA_CREATE_ALWAYS;
		else if ((flags & EAS_FS_O_APPEND) != 0u)
			mode |= FA_OPEN_APPEND;
		else
			mode |= FA_OPEN_ALWAYS;
	}
	return mode;
}

/* ---- Backend ops -------------------------------------------------------- */

static int fatfs_mount(struct eas_fs_mount *mp)
{
	if (s_vol_in_use)
		return -EBUSY;

	memset(&s_fatfs_vol, 0, sizeof(s_fatfs_vol));
	/* Forced mount (opt = 1): validates the volume immediately so a
	 * missing/unformatted card fails at mount time instead of later. */
	FRESULT fr = f_mount(&s_fatfs_vol, "", 1);

	if (fr != FR_OK)
		return fatfs_err(fr);

	s_vol_in_use = true;
	mp->fs_data = &s_fatfs_vol;
	return 0;
}

static int fatfs_unmount(struct eas_fs_mount *mp)
{
	(void)f_mount(NULL, "", 0);
	mp->fs_data = NULL;
	s_vol_in_use = false;
	return 0;
}

static int fatfs_mkfs(const char *dev_name, void *cfg)
{
	(void)dev_name;
	(void)cfg;

	if (s_vol_in_use)
		return -EBUSY;

	/* f_mkfs() formats drive 0 directly (disk_initialize runs inside). */
	FRESULT fr = f_mkfs("", NULL, s_mkfs_work, sizeof(s_mkfs_work));

	return fatfs_err(fr);
}

static int fatfs_open(struct eas_fs_file *fp, const char *rel_path, uint32_t flags)
{
	FIL *f = fatfs_alloc_file();

	if (f == NULL)
		return -EMFILE;

	FRESULT fr = f_open(f, rel_path, fatfs_translate_flags(flags));

	if (fr != FR_OK) {
		fatfs_free_file(f);
		return fatfs_err(fr);
	}

	/* Truncate an existing file when O_TRUNC was passed without O_CREATE. */
	if ((flags & EAS_FS_O_TRUNC) != 0u && (flags & EAS_FS_O_CREATE) == 0u) {
		fr = f_truncate(f);
		if (fr != FR_OK) {
			(void)f_close(f);
			fatfs_free_file(f);
			return fatfs_err(fr);
		}
	}

	/* Seek to EOF when O_APPEND was passed without O_CREATE. */
	if ((flags & EAS_FS_O_APPEND) != 0u && (flags & EAS_FS_O_CREATE) == 0u) {
		fr = f_lseek(f, f_size(f));
		if (fr != FR_OK) {
			(void)f_close(f);
			fatfs_free_file(f);
			return fatfs_err(fr);
		}
	}

	fp->filep = f;
	return 0;
}

static int fatfs_close(struct eas_fs_file *fp)
{
	FIL *f = fp->filep;

	if (f == NULL)
		return -EBADF;

	FRESULT fr = f_close(f);

	fatfs_free_file(f);
	return fatfs_err(fr);
}

static int fatfs_read(struct eas_fs_file *fp, void *buf, size_t len)
{
	UINT br = 0;
	FRESULT fr = f_read((FIL *)fp->filep, buf, (UINT)len, &br);

	return (fr == FR_OK) ? (int)br : fatfs_err(fr);
}

static int fatfs_write(struct eas_fs_file *fp, const void *buf, size_t len)
{
	FIL *f = fp->filep;

	if ((fp->flags & EAS_FS_O_APPEND) != 0u) {
		FRESULT sfr = f_lseek(f, f_size(f));

		if (sfr != FR_OK)
			return fatfs_err(sfr);
	}

	UINT bw = 0;
	FRESULT fr = f_write(f, buf, (UINT)len, &bw);

	return (fr == FR_OK) ? (int)bw : fatfs_err(fr);
}

static int fatfs_lseek(struct eas_fs_file *fp, int32_t off, int whence)
{
	FIL *f = fp->filep;
	int64_t pos = 0;

	switch (whence) {
		case EAS_FS_SEEK_SET:
			pos = (int64_t)off;
			break;
		case EAS_FS_SEEK_CUR:
			pos = (int64_t)f_tell(f) + (int64_t)off;
			break;
		case EAS_FS_SEEK_END:
			pos = (int64_t)f_size(f) + (int64_t)off;
			break;
		default:
			return -EINVAL;
	}
	if (pos < 0 || pos > (int64_t)INT32_MAX)
		return -EINVAL;

	FRESULT fr = f_lseek(f, (FSIZE_t)pos);

	return fatfs_err(fr);
}

static int32_t fatfs_tell(struct eas_fs_file *fp)
{
	return (int32_t)f_tell((FIL *)fp->filep);
}

static int fatfs_truncate(struct eas_fs_file *fp, uint32_t length)
{
	FIL *f = fp->filep;
	FRESULT fr = f_lseek(f, (FSIZE_t)length);

	if (fr != FR_OK)
		return fatfs_err(fr);
	return fatfs_err(f_truncate(f));
}

static int fatfs_sync(struct eas_fs_file *fp)
{
	return fatfs_err(f_sync((FIL *)fp->filep));
}

static int fatfs_opendir(struct eas_fs_dir *dp, const char *rel_path)
{
	DIR *d = fatfs_alloc_dir();

	if (d == NULL)
		return -EMFILE;

	FRESULT fr = f_opendir(d, rel_path);

	if (fr != FR_OK) {
		fatfs_free_dir(d);
		return fatfs_err(fr);
	}
	dp->dirp = d;
	return 0;
}

static int fatfs_readdir(struct eas_fs_dir *dp, struct eas_fs_dirent *entry)
{
	FILINFO fno;
	FRESULT fr = f_readdir((DIR *)dp->dirp, &fno);

	if (fr != FR_OK)
		return fatfs_err(fr);

	if (fno.fname[0] == '\0') {
		entry->name[0] = '\0';
		entry->size = 0;
		entry->type = EAS_FS_DIR_ENTRY_FILE;
		return 0;
	}

	entry->type = ((fno.fattrib & AM_DIR) != 0u) ? EAS_FS_DIR_ENTRY_DIR : EAS_FS_DIR_ENTRY_FILE;
	entry->size = (size_t)fno.fsize;
	size_t n = strlen(fno.fname);

	if (n >= sizeof(entry->name))
		n = sizeof(entry->name) - 1u;
	memcpy(entry->name, fno.fname, n);
	entry->name[n] = '\0';
	return 0;
}

static int fatfs_closedir(struct eas_fs_dir *dp)
{
	DIR *d = dp->dirp;

	if (d == NULL)
		return -EBADF;

	FRESULT fr = f_closedir(d);

	fatfs_free_dir(d);
	return fatfs_err(fr);
}

static int fatfs_unlink(struct eas_fs_mount *mp, const char *rel_path)
{
	(void)mp;
	return fatfs_err(f_unlink(rel_path));
}

static int fatfs_mkdir(struct eas_fs_mount *mp, const char *rel_path)
{
	(void)mp;
	return fatfs_err(f_mkdir(rel_path));
}

static int fatfs_rename(struct eas_fs_mount *mp, const char *old_rel, const char *new_rel)
{
	(void)mp;
	return fatfs_err(f_rename(old_rel, new_rel));
}

static int fatfs_stat(struct eas_fs_mount *mp, const char *rel_path, struct eas_fs_dirent *entry)
{
	(void)mp;

	if (strcmp(rel_path, "/") == 0) {
		entry->type = EAS_FS_DIR_ENTRY_DIR;
		entry->size = 0;
		entry->name[0] = '/';
		entry->name[1] = '\0';
		return 0;
	}

	FILINFO fno;
	FRESULT fr = f_stat(rel_path, &fno);

	if (fr != FR_OK)
		return fatfs_err(fr);

	entry->type = ((fno.fattrib & AM_DIR) != 0u) ? EAS_FS_DIR_ENTRY_DIR : EAS_FS_DIR_ENTRY_FILE;
	entry->size = (size_t)fno.fsize;
	size_t n = strlen(fno.fname);

	if (n >= sizeof(entry->name))
		n = sizeof(entry->name) - 1u;
	memcpy(entry->name, fno.fname, n);
	entry->name[n] = '\0';
	return 0;
}

static int fatfs_statvfs(struct eas_fs_mount *mp, struct eas_fs_statvfs *stat)
{
	(void)mp;
	FATFS *fs_out = NULL;
	DWORD free_clusters = 0;
	FRESULT fr = f_getfree("", &free_clusters, &fs_out);

	if (fr != FR_OK)
		return fatfs_err(fr);

	stat->f_bsize = (unsigned long)fs_out->csize * 512u;
	stat->f_frsize = stat->f_bsize;
	stat->f_blocks = (fs_out->n_fatent > 2u) ? (unsigned long)(fs_out->n_fatent - 2u) : 0u;
	stat->f_bfree = (unsigned long)free_clusters;
	return 0;
}

static const struct eas_fs_ops fatfs_ops = {
	.open = fatfs_open,
	.close = fatfs_close,
	.read = fatfs_read,
	.write = fatfs_write,
	.lseek = fatfs_lseek,
	.tell = fatfs_tell,
	.truncate = fatfs_truncate,
	.sync = fatfs_sync,
	.opendir = fatfs_opendir,
	.readdir = fatfs_readdir,
	.closedir = fatfs_closedir,
	.mount = fatfs_mount,
	.unmount = fatfs_unmount,
	.mkfs = fatfs_mkfs,
	.unlink = fatfs_unlink,
	.mkdir = fatfs_mkdir,
	.rename = fatfs_rename,
	.stat = fatfs_stat,
	.statvfs = fatfs_statvfs,
};

static int fatfs_vfs_init(void)
{
	return eas_fs_register("fatfs", &fatfs_ops);
}
EAS_SYS_INIT(fatfs_vfs_init, SYSTEM, 70);
