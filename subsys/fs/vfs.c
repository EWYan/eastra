/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Virtual File System (VFS) core: registry, mount table, and dispatch
 *
 * Manages filesystem driver registrations and mounted volumes with
 * longest-prefix path resolution, read-only mount enforcement, open-handle
 * reference counting (blocking unmount while handles are active), and
 * mount-relative path translation.  Serialized by a recursive VFS mutex
 * initialized lazily on first use.
 */

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/dlist.h>
#include <eas/fs/fs.h>
#include <eas/kernel.h>
#include <eas/mutex.h>

#define VFS_MAX_TYPES 8u

struct vfs_type_entry {
	const char *name;
	const struct eas_fs_ops *ops;
};

static struct vfs_type_entry vfs_types[VFS_MAX_TYPES];
static struct dlist vfs_mounts = DLIST_INIT(vfs_mounts);
static struct eas_mutex vfs_mutex;
static bool vfs_ready;

static int vfs_lock(void)
{
	unsigned int key = eas_enter_critical();

	if (!vfs_ready) {
		eas_mutex_init(&vfs_mutex);
		vfs_ready = true;
	}
	eas_exit_critical(key);

	return eas_mutex_lock(&vfs_mutex, EAS_MUTEX_WAIT_FOREVER);
}

static void vfs_unlock(void)
{
	eas_mutex_unlock(&vfs_mutex);
}

/* ---- Registry helpers (caller holds vfs_lock) --------------------------- */

static const struct eas_fs_ops *vfs_find_type(const char *type)
{
	for (unsigned int i = 0; i < VFS_MAX_TYPES; i++) {
		if (vfs_types[i].name != NULL && strcmp(vfs_types[i].name, type) == 0)
			return vfs_types[i].ops;
	}
	return NULL;
}

static bool vfs_mount_is_linked(const struct eas_fs_mount *mp)
{
	struct eas_fs_mount *it;

	dlist_for_each_entry(&vfs_mounts, it, struct eas_fs_mount, node) {
		if (it == mp)
			return true;
	}
	return false;
}

static bool vfs_valid_mount_point(const char *mp, size_t *out_len)
{
	if (mp == NULL || mp[0] != '/')
		return false;

	size_t len = strlen(mp);

	/* Allow "/" or "/foo" / "/foo/bar", but reject trailing slashes on
	 * non-root mount points so prefix matching stays canonical. */
	if (len > 1u && mp[len - 1u] == '/')
		return false;

	*out_len = len;
	return true;
}

/* Longest-prefix mount lookup (caller holds vfs_lock).  Writes the
 * mount-relative path (always starting with '/') to @p rel_out. */
static struct eas_fs_mount *vfs_resolve(const char *path, const char **rel_out)
{
	if (path == NULL || path[0] != '/')
		return NULL;

	size_t path_len = strlen(path);
	struct eas_fs_mount *best = NULL;
	size_t best_len = 0;
	struct eas_fs_mount *it;

	dlist_for_each_entry(&vfs_mounts, it, struct eas_fs_mount, node) {
		size_t mlen = it->mnt_len;

		if (mlen < best_len || mlen > path_len)
			continue;
		if (mlen > 1u && path[mlen] != '/' && path[mlen] != '\0')
			continue;
		if (strncmp(path, it->mnt_point, mlen) == 0) {
			best = it;
			best_len = mlen;
		}
	}

	if (best == NULL)
		return NULL;

	if (rel_out != NULL) {
		if (best_len == 1u) {
			/* Mounted at "/": path already starts with '/'. */
			*rel_out = path;
		} else if (path[best_len] == '\0') {
			/* Exact mount point (e.g. "/sd"): relative root is "/". */
			*rel_out = "/";
		} else {
			/* "/sd/foo" -> "/foo". */
			*rel_out = path + best_len;
		}
	}
	return best;
}

/* ---- Public registration API -------------------------------------------- */

int eas_fs_register(const char *type, const struct eas_fs_ops *ops)
{
	if (type == NULL || type[0] == '\0' || ops == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	int free_idx = -1;

	for (unsigned int i = 0; i < VFS_MAX_TYPES; i++) {
		if (vfs_types[i].name == NULL) {
			if (free_idx < 0)
				free_idx = (int)i;
			continue;
		}
		if (strcmp(vfs_types[i].name, type) == 0) {
			/* Idempotent if the same driver re-registers. */
			int rc = (vfs_types[i].ops == ops) ? 0 : -EEXIST;

			vfs_unlock();
			return rc;
		}
	}
	if (free_idx < 0) {
		vfs_unlock();
		return -ENOMEM;
	}

	vfs_types[free_idx].name = type;
	vfs_types[free_idx].ops = ops;
	vfs_unlock();
	return 0;
}

int eas_fs_unregister(const char *type)
{
	if (type == NULL || type[0] == '\0')
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	struct eas_fs_mount *it;

	dlist_for_each_entry(&vfs_mounts, it, struct eas_fs_mount, node) {
		if (strcmp(it->type, type) == 0) {
			vfs_unlock();
			return -EBUSY;
		}
	}

	for (unsigned int i = 0; i < VFS_MAX_TYPES; i++) {
		if (vfs_types[i].name != NULL && strcmp(vfs_types[i].name, type) == 0) {
			vfs_types[i].name = NULL;
			vfs_types[i].ops = NULL;
			vfs_unlock();
			return 0;
		}
	}
	vfs_unlock();
	return -ENOENT;
}

/* ---- Mount / unmount / mkfs --------------------------------------------- */

int eas_fs_mount(struct eas_fs_mount *mp)
{
	size_t mlen = 0;

	if (mp == NULL || mp->type == NULL || !vfs_valid_mount_point(mp->mnt_point, &mlen))
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	const struct eas_fs_ops *ops = vfs_find_type(mp->type);

	if (ops == NULL) {
		vfs_unlock();
		return -ENODEV;
	}

	struct eas_fs_mount *it;

	dlist_for_each_entry(&vfs_mounts, it, struct eas_fs_mount, node) {
		if (it == mp || strcmp(it->mnt_point, mp->mnt_point) == 0) {
			vfs_unlock();
			return -EBUSY;
		}
	}

	mp->mnt_len = mlen;
	mp->ops = ops;
	mp->open_count = 0;
	dlist_node_init(&mp->node);

	int rc = (ops->mount != NULL) ? ops->mount(mp) : 0;

	if (rc == 0) {
		dlist_append(&vfs_mounts, &mp->node);
	} else {
		mp->ops = NULL;
		mp->mnt_len = 0;
	}
	vfs_unlock();
	return rc;
}

int eas_fs_unmount(struct eas_fs_mount *mp)
{
	if (mp == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	/* Verify mp is actually in vfs_mounts rather than trusting mp->node
	 * pointers on an uninitialized struct. */
	if (!vfs_mount_is_linked(mp)) {
		vfs_unlock();
		return -EINVAL;
	}
	if (mp->open_count != 0u) {
		vfs_unlock();
		return -EBUSY;
	}

	int rc = (mp->ops != NULL && mp->ops->unmount != NULL) ? mp->ops->unmount(mp) : 0;

	if (rc == 0) {
		dlist_remove(&mp->node);
		mp->ops = NULL;
		mp->mnt_len = 0;
	}
	vfs_unlock();
	return rc;
}

bool eas_fs_is_mounted(const char *mnt_point)
{
	if (mnt_point == NULL)
		return false;

	if (vfs_lock() != 0)
		return false;

	bool found = false;
	struct eas_fs_mount *it;

	dlist_for_each_entry(&vfs_mounts, it, struct eas_fs_mount, node) {
		if (strcmp(it->mnt_point, mnt_point) == 0) {
			found = true;
			break;
		}
	}
	vfs_unlock();
	return found;
}

int eas_fs_mkfs(const char *type, const char *dev_name, void *cfg)
{
	if (type == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	const struct eas_fs_ops *ops = vfs_find_type(type);

	if (ops == NULL) {
		vfs_unlock();
		return -ENODEV;
	}
	if (ops->mkfs == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = ops->mkfs(dev_name, cfg);

	vfs_unlock();
	return rc;
}

/* ---- File operations ---------------------------------------------------- */

int eas_fs_open(struct eas_fs_file *fp, const char *path, uint32_t flags)
{
	if (fp == NULL || path == NULL)
		return -EINVAL;

	/* Default to read when caller passed neither READ nor WRITE. */
	if ((flags & EAS_FS_O_RDWR) == 0u)
		flags |= EAS_FS_O_READ;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp != NULL) {
		vfs_unlock();
		return -EBUSY;
	}

	const char *rel = NULL;
	struct eas_fs_mount *mp = vfs_resolve(path, &rel);

	if (mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if ((mp->flags & EAS_FS_MNT_RDONLY) != 0u &&
	    (flags & (EAS_FS_O_WRITE | EAS_FS_O_CREATE | EAS_FS_O_TRUNC | EAS_FS_O_APPEND)) != 0u) {
		vfs_unlock();
		return -EROFS;
	}
	if (mp->ops == NULL || mp->ops->open == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}

	fp->mp = mp;
	fp->filep = NULL;
	fp->flags = flags;

	int rc = mp->ops->open(fp, rel, flags);

	if (rc == 0) {
		mp->open_count++;
	} else {
		fp->mp = NULL;
		fp->filep = NULL;
		fp->flags = 0;
	}
	vfs_unlock();
	return rc;
}

int eas_fs_close(struct eas_fs_file *fp)
{
	if (fp == NULL)
		return -EBADF;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	struct eas_fs_mount *mp = fp->mp;

	if (mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}

	int rc = (mp->ops != NULL && mp->ops->close != NULL) ? mp->ops->close(fp) : 0;

	if (mp->open_count > 0u)
		mp->open_count--;
	fp->mp = NULL;
	fp->filep = NULL;
	fp->flags = 0;
	vfs_unlock();
	return rc;
}

int eas_fs_read(struct eas_fs_file *fp, void *buf, size_t len)
{
	if (fp == NULL)
		return -EBADF;
	if (buf == NULL && len != 0u)
		return -EINVAL;
	if (len > (size_t)INT_MAX)
		len = (size_t)INT_MAX;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if ((fp->flags & EAS_FS_O_READ) == 0u) {
		vfs_unlock();
		return -EACCES;
	}
	if (fp->mp->ops == NULL || fp->mp->ops->read == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = fp->mp->ops->read(fp, buf, len);

	vfs_unlock();
	return rc;
}

int eas_fs_write(struct eas_fs_file *fp, const void *buf, size_t len)
{
	if (fp == NULL)
		return -EBADF;
	if (buf == NULL && len != 0u)
		return -EINVAL;
	if (len > (size_t)INT_MAX)
		len = (size_t)INT_MAX;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if ((fp->flags & EAS_FS_O_WRITE) == 0u) {
		vfs_unlock();
		return -EACCES;
	}
	if ((fp->mp->flags & EAS_FS_MNT_RDONLY) != 0u) {
		vfs_unlock();
		return -EROFS;
	}
	if (fp->mp->ops == NULL || fp->mp->ops->write == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = fp->mp->ops->write(fp, buf, len);

	vfs_unlock();
	return rc;
}

int eas_fs_lseek(struct eas_fs_file *fp, int32_t off, int whence)
{
	if (fp == NULL)
		return -EBADF;
	if (whence != EAS_FS_SEEK_SET && whence != EAS_FS_SEEK_CUR && whence != EAS_FS_SEEK_END)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if (fp->mp->ops == NULL || fp->mp->ops->lseek == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = fp->mp->ops->lseek(fp, off, whence);

	vfs_unlock();
	return rc;
}

int32_t eas_fs_tell(struct eas_fs_file *fp)
{
	if (fp == NULL)
		return -EBADF;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if (fp->mp->ops == NULL || fp->mp->ops->tell == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int32_t rc = fp->mp->ops->tell(fp);

	vfs_unlock();
	return rc;
}

int eas_fs_truncate(struct eas_fs_file *fp, uint32_t length)
{
	if (fp == NULL)
		return -EBADF;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if ((fp->flags & EAS_FS_O_WRITE) == 0u) {
		vfs_unlock();
		return -EACCES;
	}
	if ((fp->mp->flags & EAS_FS_MNT_RDONLY) != 0u) {
		vfs_unlock();
		return -EROFS;
	}
	if (fp->mp->ops == NULL || fp->mp->ops->truncate == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = fp->mp->ops->truncate(fp, length);

	vfs_unlock();
	return rc;
}

int eas_fs_sync(struct eas_fs_file *fp)
{
	if (fp == NULL)
		return -EBADF;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (fp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if (fp->mp->ops == NULL || fp->mp->ops->sync == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = fp->mp->ops->sync(fp);

	vfs_unlock();
	return rc;
}

/* ---- Directory & namespace operations ----------------------------------- */

int eas_fs_opendir(struct eas_fs_dir *dp, const char *path)
{
	if (dp == NULL || path == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (dp->mp != NULL) {
		vfs_unlock();
		return -EBUSY;
	}

	const char *rel = NULL;
	struct eas_fs_mount *mp = vfs_resolve(path, &rel);

	if (mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if (mp->ops == NULL || mp->ops->opendir == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}

	dp->mp = mp;
	dp->dirp = NULL;
	int rc = mp->ops->opendir(dp, rel);

	if (rc == 0) {
		mp->open_count++;
	} else {
		dp->mp = NULL;
		dp->dirp = NULL;
	}
	vfs_unlock();
	return rc;
}

int eas_fs_readdir(struct eas_fs_dir *dp, struct eas_fs_dirent *entry)
{
	if (dp == NULL)
		return -EBADF;
	if (entry == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	if (dp->mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}
	if (dp->mp->ops == NULL || dp->mp->ops->readdir == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = dp->mp->ops->readdir(dp, entry);

	vfs_unlock();
	return rc;
}

int eas_fs_closedir(struct eas_fs_dir *dp)
{
	if (dp == NULL)
		return -EBADF;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	struct eas_fs_mount *mp = dp->mp;

	if (mp == NULL) {
		vfs_unlock();
		return -EBADF;
	}

	int rc = (mp->ops != NULL && mp->ops->closedir != NULL) ? mp->ops->closedir(dp) : 0;

	if (mp->open_count > 0u)
		mp->open_count--;
	dp->mp = NULL;
	dp->dirp = NULL;
	vfs_unlock();
	return rc;
}

int eas_fs_unlink(const char *path)
{
	if (path == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	const char *rel = NULL;
	struct eas_fs_mount *mp = vfs_resolve(path, &rel);

	if (mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if ((mp->flags & EAS_FS_MNT_RDONLY) != 0u) {
		vfs_unlock();
		return -EROFS;
	}
	if (mp->ops == NULL || mp->ops->unlink == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = mp->ops->unlink(mp, rel);

	vfs_unlock();
	return rc;
}

int eas_fs_mkdir(const char *path)
{
	if (path == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	const char *rel = NULL;
	struct eas_fs_mount *mp = vfs_resolve(path, &rel);

	if (mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if ((mp->flags & EAS_FS_MNT_RDONLY) != 0u) {
		vfs_unlock();
		return -EROFS;
	}
	if (mp->ops == NULL || mp->ops->mkdir == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = mp->ops->mkdir(mp, rel);

	vfs_unlock();
	return rc;
}

int eas_fs_rename(const char *old_path, const char *new_path)
{
	if (old_path == NULL || new_path == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	const char *old_rel = NULL;
	const char *new_rel = NULL;
	struct eas_fs_mount *old_mp = vfs_resolve(old_path, &old_rel);
	struct eas_fs_mount *new_mp = vfs_resolve(new_path, &new_rel);

	if (old_mp == NULL || new_mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if (old_mp != new_mp) {
		vfs_unlock();
		return -EXDEV;
	}
	if ((old_mp->flags & EAS_FS_MNT_RDONLY) != 0u) {
		vfs_unlock();
		return -EROFS;
	}
	if (old_mp->ops == NULL || old_mp->ops->rename == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = old_mp->ops->rename(old_mp, old_rel, new_rel);

	vfs_unlock();
	return rc;
}

int eas_fs_stat(const char *path, struct eas_fs_dirent *entry)
{
	if (path == NULL || entry == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	const char *rel = NULL;
	struct eas_fs_mount *mp = vfs_resolve(path, &rel);

	if (mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if (mp->ops == NULL || mp->ops->stat == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = mp->ops->stat(mp, rel, entry);

	vfs_unlock();
	return rc;
}

int eas_fs_statvfs(const char *path, struct eas_fs_statvfs *stat)
{
	if (path == NULL || stat == NULL)
		return -EINVAL;

	int lrc = vfs_lock();

	if (lrc != 0)
		return lrc;

	struct eas_fs_mount *mp = vfs_resolve(path, NULL);

	if (mp == NULL) {
		vfs_unlock();
		return -ENOENT;
	}
	if (mp->ops == NULL || mp->ops->statvfs == NULL) {
		vfs_unlock();
		return -ENOTSUP;
	}
	int rc = mp->ops->statvfs(mp, stat);

	vfs_unlock();
	return rc;
}
