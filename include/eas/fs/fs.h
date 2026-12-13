/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Virtual File System (VFS) public API and filesystem backend contract
 *
 * The VFS lives in subsys/fs/ and decouples applications and subsystems
 * (LVGL font loader, shell commands, ...) from concrete filesystem
 * implementations (such as subsys/fs/fatfs/).
 *
 * Design:
 *   - Concrete filesystems register a @c struct eas_fs_ops table by type
 *     name (e.g. "fatfs") via @c eas_fs_register().
 *   - Volumes are attached to absolute mount points ("/", "/sd", ...) with
 *     @c eas_fs_mount(); path lookups resolve by longest prefix match and
 *     hand the backend a mount-relative path starting with '/'.
 *   - Callers own @c struct eas_fs_file and @c struct eas_fs_dir handles;
 *     all functions return 0 (or byte count / offset >= 0) on success and
 *     negative errno on failure.
 */

#ifndef EAS_FS_H
#define EAS_FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/dlist.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum filename length returned in @c eas_fs_dirent (incl. NUL). */
#define EAS_FS_NAME_MAX 64u

/** File open flags (combinable bitmask). */
#define EAS_FS_O_READ   0x01u /**< Open for reading.                     */
#define EAS_FS_O_WRITE  0x02u /**< Open for writing.                     */
#define EAS_FS_O_RDWR   (EAS_FS_O_READ | EAS_FS_O_WRITE)
#define EAS_FS_O_CREATE 0x04u /**< Create file if it does not exist.     */
#define EAS_FS_O_TRUNC  0x08u /**< Truncate existing file to zero bytes. */
#define EAS_FS_O_APPEND 0x10u /**< Append writes to the end of file.     */

/** Seek origins for @c eas_fs_lseek(). */
#define EAS_FS_SEEK_SET 0
#define EAS_FS_SEEK_CUR 1
#define EAS_FS_SEEK_END 2

/** Mount flags. */
#define EAS_FS_MNT_RDONLY 0x01u /**< Mount read-only (mutations -> -EROFS). */

/** Directory entry kind. */
enum eas_fs_dirent_type {
	EAS_FS_DIR_ENTRY_FILE = 0,
	EAS_FS_DIR_ENTRY_DIR,
};

/** Metadata for one file or directory entry. */
struct eas_fs_dirent {
	enum eas_fs_dirent_type type;
	char name[EAS_FS_NAME_MAX];
	size_t size;
};

/** Volume space statistics (modeled on POSIX statvfs). */
struct eas_fs_statvfs {
	unsigned long f_bsize;  /**< Allocation block / cluster size (bytes). */
	unsigned long f_frsize; /**< Fragment / allocation unit size (bytes). */
	unsigned long f_blocks; /**< Total allocation units on volume.        */
	unsigned long f_bfree;  /**< Free allocation units on volume.         */
};

struct eas_fs_ops;

/**
 * @brief One mounted filesystem instance.
 *
 * Caller allocates and initializes @c type, @c mnt_point (and optionally
 * @c storage_dev / @c flags) before calling @c eas_fs_mount(), and keeps
 * the struct alive until @c eas_fs_unmount().
 */
struct eas_fs_mount {
	struct dlist_node node;
	const char *type;             /**< Registered FS type (e.g. "fatfs").   */
	const char *mnt_point;        /**< Absolute mount path ("/" or "/sd").  */
	size_t mnt_len;               /**< Populated by VFS at mount time.      */
	const struct eas_fs_ops *ops; /**< Populated by VFS at mount time.      */
	void *fs_data;                /**< Backend-private volume state.        */
	void *storage_dev;            /**< Optional backend-specific arg/dev.   */
	uint32_t flags;               /**< EAS_FS_MNT_* flags.                  */
	uint32_t open_count;          /**< Active open file + dir handles.      */
};

/** Open file handle (initialize with @c eas_fs_file_init() or zero-init). */
struct eas_fs_file {
	struct eas_fs_mount *mp; /**< Owning mount (NULL when closed). */
	void *filep;             /**< Backend-private file state.      */
	uint32_t flags;          /**< EAS_FS_O_* flags from open().    */
};

/** Open directory handle (initialize with @c eas_fs_dir_init() or zero-init). */
struct eas_fs_dir {
	struct eas_fs_mount *mp; /**< Owning mount (NULL when closed). */
	void *dirp;              /**< Backend-private dir state.       */
};

/**
 * @brief Filesystem backend operations table.
 *
 * Backends receive @p rel_path already stripped of the mount prefix and
 * always starting with '/'.  Unimplemented optional ops may be left NULL
 * (the VFS returns -ENOTSUP).
 */
struct eas_fs_ops {
	/* File operations */
	int (*open)(struct eas_fs_file *fp, const char *rel_path, uint32_t flags);
	int (*close)(struct eas_fs_file *fp);
	int (*read)(struct eas_fs_file *fp, void *buf, size_t len);
	int (*write)(struct eas_fs_file *fp, const void *buf, size_t len);
	int (*lseek)(struct eas_fs_file *fp, int32_t off, int whence);
	int32_t (*tell)(struct eas_fs_file *fp);
	int (*truncate)(struct eas_fs_file *fp, uint32_t length);
	int (*sync)(struct eas_fs_file *fp);

	/* Directory operations */
	int (*opendir)(struct eas_fs_dir *dp, const char *rel_path);
	int (*readdir)(struct eas_fs_dir *dp, struct eas_fs_dirent *entry);
	int (*closedir)(struct eas_fs_dir *dp);

	/* Volume & namespace operations */
	int (*mount)(struct eas_fs_mount *mp);
	int (*unmount)(struct eas_fs_mount *mp);
	int (*mkfs)(const char *dev_name, void *cfg);
	int (*unlink)(struct eas_fs_mount *mp, const char *rel_path);
	int (*mkdir)(struct eas_fs_mount *mp, const char *rel_path);
	int (*rename)(struct eas_fs_mount *mp, const char *old_rel, const char *new_rel);
	int (*stat)(struct eas_fs_mount *mp, const char *rel_path, struct eas_fs_dirent *entry);
	int (*statvfs)(struct eas_fs_mount *mp, struct eas_fs_statvfs *stat);
};

/* ---- Handle initialization helpers -------------------------------------- */

static inline void eas_fs_file_init(struct eas_fs_file *fp)
{
	fp->mp = NULL;
	fp->filep = NULL;
	fp->flags = 0;
}

static inline void eas_fs_dir_init(struct eas_fs_dir *dp)
{
	dp->mp = NULL;
	dp->dirp = NULL;
}

/* ---- Backend registration ----------------------------------------------- */

/** Register filesystem driver @p ops under @p type (e.g. "fatfs"). */
int eas_fs_register(const char *type, const struct eas_fs_ops *ops);

/** Unregister filesystem driver @p type (refuses if still mounted). */
int eas_fs_unregister(const char *type);

/* ---- Mount & format ----------------------------------------------------- */

/** Mount @p mp at @p mp->mnt_point using registered driver @p mp->type. */
int eas_fs_mount(struct eas_fs_mount *mp);

/** Unmount a previously mounted @p mp. */
int eas_fs_unmount(struct eas_fs_mount *mp);

/** True if a filesystem is currently mounted at exact @p mnt_point. */
bool eas_fs_is_mounted(const char *mnt_point);

/** Format a volume using registered filesystem driver @p type. */
int eas_fs_mkfs(const char *type, const char *dev_name, void *cfg);

/* ---- File operations ---------------------------------------------------- */

int eas_fs_open(struct eas_fs_file *fp, const char *path, uint32_t flags);
int eas_fs_close(struct eas_fs_file *fp);
int eas_fs_read(struct eas_fs_file *fp, void *buf, size_t len);
int eas_fs_write(struct eas_fs_file *fp, const void *buf, size_t len);
int eas_fs_lseek(struct eas_fs_file *fp, int32_t off, int whence);
int32_t eas_fs_tell(struct eas_fs_file *fp);
int eas_fs_truncate(struct eas_fs_file *fp, uint32_t length);
int eas_fs_sync(struct eas_fs_file *fp);

/* ---- Directory & namespace operations ----------------------------------- */

int eas_fs_opendir(struct eas_fs_dir *dp, const char *path);

/**
 * @brief Read the next directory entry into @p entry.
 *
 * Returns 0 on success; end-of-directory is signaled by returning 0 with
 * @c entry->name[0] == '\0'.  Returns negative errno on error.
 */
int eas_fs_readdir(struct eas_fs_dir *dp, struct eas_fs_dirent *entry);

int eas_fs_closedir(struct eas_fs_dir *dp);

int eas_fs_unlink(const char *path);
int eas_fs_mkdir(const char *path);
int eas_fs_rename(const char *old_path, const char *new_path);
int eas_fs_stat(const char *path, struct eas_fs_dirent *entry);
int eas_fs_statvfs(const char *path, struct eas_fs_statvfs *stat);

#ifdef __cplusplus
}
#endif

#endif /* EAS_FS_H */
