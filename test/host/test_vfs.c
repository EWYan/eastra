/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host-side unit tests for the VFS core (subsys/fs/vfs.c) and VFS
 * poll/select multiplexing (subsys/fs/poll.c).
 */

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <eas/arch.h>
#include <eas/fs/fs.h>
#include <eas/mm.h>
#include <eas/poll.h>
#include <eas/sched.h>
#include <eas/thread.h>

#include "init.h"
#include "test_host.h"
#include <sched.h>

static uint8_t host_heap_mem[64u * 1024u];
static struct eas_thread main_thread;
static char main_stack[4096];

static void dummy_entry(void *arg)
{
	(void)arg;
}

/* ---- Minimal in-memory mock filesystem (memfs) -------------------------- */

#define MEMFS_MAX_NODES 8
#define MEMFS_DATA_MAX  128

struct memfs_node {
	bool used;
	enum eas_fs_dirent_type type;
	char path[64]; /* mount-relative path, e.g. "/a.txt" */
	uint8_t data[MEMFS_DATA_MAX];
	size_t size;
};

struct memfs_vol {
	struct memfs_node nodes[MEMFS_MAX_NODES];
	int sync_count;
	int mkfs_seen;
};

struct memfs_open_file {
	struct memfs_node *node;
	size_t pos;
};

struct memfs_open_dir {
	struct memfs_vol *vol;
	unsigned int idx;
};

static int g_memfs_mkfs_calls;

static struct memfs_node *memfs_find(struct memfs_vol *vol, const char *rel)
{
	for (int i = 0; i < MEMFS_MAX_NODES; i++) {
		if (vol->nodes[i].used && strcmp(vol->nodes[i].path, rel) == 0)
			return &vol->nodes[i];
	}
	return NULL;
}

static struct memfs_node *memfs_create(struct memfs_vol *vol, const char *rel,
				       enum eas_fs_dirent_type type)
{
	for (int i = 0; i < MEMFS_MAX_NODES; i++) {
		if (!vol->nodes[i].used) {
			memset(&vol->nodes[i], 0, sizeof(vol->nodes[i]));
			vol->nodes[i].used = true;
			vol->nodes[i].type = type;
			strncpy(vol->nodes[i].path, rel, sizeof(vol->nodes[i].path) - 1u);
			return &vol->nodes[i];
		}
	}
	return NULL;
}

static int memfs_mount(struct eas_fs_mount *mp)
{
	if (mp->fs_data == NULL)
		return -EINVAL;
	return 0;
}

static int memfs_unmount(struct eas_fs_mount *mp)
{
	(void)mp;
	return 0;
}

static int memfs_mkfs(const char *dev_name, void *cfg)
{
	(void)dev_name;
	(void)cfg;
	g_memfs_mkfs_calls++;
	return 0;
}

static int memfs_open(struct eas_fs_file *fp, const char *rel, uint32_t flags)
{
	struct memfs_vol *vol = fp->mp->fs_data;
	struct memfs_node *n = memfs_find(vol, rel);

	if (n == NULL) {
		if ((flags & EAS_FS_O_CREATE) == 0u)
			return -ENOENT;
		n = memfs_create(vol, rel, EAS_FS_DIR_ENTRY_FILE);
		if (n == NULL)
			return -ENOSPC;
	} else if (n->type == EAS_FS_DIR_ENTRY_DIR) {
		return -EISDIR;
	}

	if ((flags & EAS_FS_O_TRUNC) != 0u)
		n->size = 0;

	struct memfs_open_file *of = eas_calloc(1, sizeof(*of));

	if (of == NULL)
		return -ENOMEM;
	of->node = n;
	of->pos = ((flags & EAS_FS_O_APPEND) != 0u) ? n->size : 0u;
	fp->filep = of;
	return 0;
}

static int memfs_close(struct eas_fs_file *fp)
{
	eas_free(fp->filep);
	return 0;
}

static int memfs_read(struct eas_fs_file *fp, void *buf, size_t len)
{
	struct memfs_open_file *of = fp->filep;

	if (of->pos >= of->node->size)
		return 0;
	size_t avail = of->node->size - of->pos;
	size_t take = (len < avail) ? len : avail;

	memcpy(buf, of->node->data + of->pos, take);
	of->pos += take;
	return (int)take;
}

static int memfs_write(struct eas_fs_file *fp, const void *buf, size_t len)
{
	struct memfs_open_file *of = fp->filep;

	if ((fp->flags & EAS_FS_O_APPEND) != 0u)
		of->pos = of->node->size;
	if (of->pos + len > MEMFS_DATA_MAX)
		return -ENOSPC;
	memcpy(of->node->data + of->pos, buf, len);
	of->pos += len;
	if (of->pos > of->node->size)
		of->node->size = of->pos;
	return (int)len;
}

static int memfs_lseek(struct eas_fs_file *fp, int32_t off, int whence)
{
	struct memfs_open_file *of = fp->filep;
	int64_t pos = 0;

	if (whence == EAS_FS_SEEK_SET)
		pos = off;
	else if (whence == EAS_FS_SEEK_CUR)
		pos = (int64_t)of->pos + off;
	else if (whence == EAS_FS_SEEK_END)
		pos = (int64_t)of->node->size + off;
	else
		return -EINVAL;

	if (pos < 0 || pos > (int64_t)MEMFS_DATA_MAX)
		return -EINVAL;
	of->pos = (size_t)pos;
	return 0;
}

static int32_t memfs_tell(struct eas_fs_file *fp)
{
	struct memfs_open_file *of = fp->filep;

	return (int32_t)of->pos;
}

static int memfs_truncate(struct eas_fs_file *fp, uint32_t length)
{
	struct memfs_open_file *of = fp->filep;

	if (length > MEMFS_DATA_MAX)
		return -EINVAL;
	of->node->size = length;
	if (of->pos > length)
		of->pos = length;
	return 0;
}

static int memfs_sync(struct eas_fs_file *fp)
{
	struct memfs_vol *vol = fp->mp->fs_data;

	vol->sync_count++;
	return 0;
}

static int memfs_opendir(struct eas_fs_dir *dp, const char *rel)
{
	struct memfs_vol *vol = dp->mp->fs_data;

	if (strcmp(rel, "/") != 0) {
		struct memfs_node *n = memfs_find(vol, rel);

		if (n == NULL)
			return -ENOENT;
		if (n->type != EAS_FS_DIR_ENTRY_DIR)
			return -ENOTDIR;
	}
	struct memfs_open_dir *od = eas_calloc(1, sizeof(*od));

	if (od == NULL)
		return -ENOMEM;
	od->vol = vol;
	od->idx = 0;
	dp->dirp = od;
	return 0;
}

static int memfs_readdir(struct eas_fs_dir *dp, struct eas_fs_dirent *entry)
{
	struct memfs_open_dir *od = dp->dirp;

	while (od->idx < MEMFS_MAX_NODES) {
		struct memfs_node *n = &od->vol->nodes[od->idx++];

		if (!n->used)
			continue;
		entry->type = n->type;
		entry->size = n->size;
		const char *name = (n->path[0] == '/') ? n->path + 1 : n->path;

		strncpy(entry->name, name, sizeof(entry->name) - 1u);
		entry->name[sizeof(entry->name) - 1u] = '\0';
		return 0;
	}
	entry->name[0] = '\0';
	entry->size = 0;
	return 0;
}

static int memfs_closedir(struct eas_fs_dir *dp)
{
	eas_free(dp->dirp);
	return 0;
}

static int memfs_unlink(struct eas_fs_mount *mp, const char *rel)
{
	struct memfs_node *n = memfs_find(mp->fs_data, rel);

	if (n == NULL)
		return -ENOENT;
	n->used = false;
	return 0;
}

static int memfs_mkdir(struct eas_fs_mount *mp, const char *rel)
{
	struct memfs_vol *vol = mp->fs_data;

	if (memfs_find(vol, rel) != NULL)
		return -EEXIST;
	return memfs_create(vol, rel, EAS_FS_DIR_ENTRY_DIR) != NULL ? 0 : -ENOSPC;
}

static int memfs_rename(struct eas_fs_mount *mp, const char *old_rel, const char *new_rel)
{
	struct memfs_node *n = memfs_find(mp->fs_data, old_rel);

	if (n == NULL)
		return -ENOENT;
	strncpy(n->path, new_rel, sizeof(n->path) - 1u);
	n->path[sizeof(n->path) - 1u] = '\0';
	return 0;
}

static int memfs_stat(struct eas_fs_mount *mp, const char *rel, struct eas_fs_dirent *entry)
{
	if (strcmp(rel, "/") == 0) {
		entry->type = EAS_FS_DIR_ENTRY_DIR;
		entry->size = 0;
		strcpy(entry->name, "/");
		return 0;
	}
	struct memfs_node *n = memfs_find(mp->fs_data, rel);

	if (n == NULL)
		return -ENOENT;
	entry->type = n->type;
	entry->size = n->size;
	const char *name = (n->path[0] == '/') ? n->path + 1 : n->path;

	strncpy(entry->name, name, sizeof(entry->name) - 1u);
	entry->name[sizeof(entry->name) - 1u] = '\0';
	return 0;
}

static int memfs_statvfs(struct eas_fs_mount *mp, struct eas_fs_statvfs *st)
{
	struct memfs_vol *vol = mp->fs_data;
	unsigned long used = 0;

	for (int i = 0; i < MEMFS_MAX_NODES; i++) {
		if (vol->nodes[i].used)
			used++;
	}
	st->f_bsize = MEMFS_DATA_MAX;
	st->f_frsize = MEMFS_DATA_MAX;
	st->f_blocks = MEMFS_MAX_NODES;
	st->f_bfree = MEMFS_MAX_NODES - used;
	return 0;
}

static const struct eas_fs_ops memfs_ops = {
	.open = memfs_open,
	.close = memfs_close,
	.read = memfs_read,
	.write = memfs_write,
	.lseek = memfs_lseek,
	.tell = memfs_tell,
	.truncate = memfs_truncate,
	.sync = memfs_sync,
	.opendir = memfs_opendir,
	.readdir = memfs_readdir,
	.closedir = memfs_closedir,
	.mount = memfs_mount,
	.unmount = memfs_unmount,
	.mkfs = memfs_mkfs,
	.unlink = memfs_unlink,
	.mkdir = memfs_mkdir,
	.rename = memfs_rename,
	.stat = memfs_stat,
	.statvfs = memfs_statvfs,
};

/* ---- VFS tests ---------------------------------------------------------- */

static void test_vfs_registry_and_mount(void)
{
	struct eas_fs_ops dummy = {0};

	assert(eas_fs_register("memfs", &memfs_ops) == 0);
	/* Idempotent re-register with same ops succeeds; different ops fails. */
	assert(eas_fs_register("memfs", &memfs_ops) == 0);
	assert(eas_fs_register("memfs", &dummy) == -EEXIST);
	assert(eas_fs_unregister("no_such_fs") == -ENOENT);

	struct memfs_vol root_vol;
	struct memfs_vol sd_vol;

	memset(&root_vol, 0, sizeof(root_vol));
	memset(&sd_vol, 0, sizeof(sd_vol));

	struct eas_fs_mount bad_mp = {.type = "memfs", .mnt_point = "relative", .fs_data = &sd_vol};
	assert(eas_fs_mount(&bad_mp) == -EINVAL);
	bad_mp.mnt_point = "/sd/";
	assert(eas_fs_mount(&bad_mp) == -EINVAL);
	bad_mp.mnt_point = "/sd";
	bad_mp.type = "unknown";
	assert(eas_fs_mount(&bad_mp) == -ENODEV);

	struct eas_fs_mount root_mp = {.type = "memfs", .mnt_point = "/", .fs_data = &root_vol};
	struct eas_fs_mount sd_mp = {.type = "memfs", .mnt_point = "/sd", .fs_data = &sd_vol};

	assert(eas_fs_mount(&root_mp) == 0);
	assert(eas_fs_is_mounted("/"));
	assert(eas_fs_mount(&root_mp) == -EBUSY);
	assert(eas_fs_mount(&sd_mp) == 0);
	assert(eas_fs_is_mounted("/sd"));
	assert(eas_fs_unregister("memfs") == -EBUSY);

	/* Longest-prefix resolution and path boundary safety (/sd vs /sd2). */
	struct eas_fs_file fp;

	eas_fs_file_init(&fp);
	assert(eas_fs_open(&fp, "/root.txt", EAS_FS_O_WRITE | EAS_FS_O_CREATE) == 0);
	assert(eas_fs_write(&fp, "R", 1) == 1);
	assert(eas_fs_close(&fp) == 0);

	assert(eas_fs_open(&fp, "/sd/card.txt", EAS_FS_O_WRITE | EAS_FS_O_CREATE) == 0);
	assert(eas_fs_write(&fp, "S", 1) == 1);
	assert(eas_fs_close(&fp) == 0);

	/* "/sd2/x" must route to "/" (not "/sd"). */
	assert(eas_fs_open(&fp, "/sd2/x", EAS_FS_O_WRITE | EAS_FS_O_CREATE) == 0);
	assert(eas_fs_write(&fp, "X", 1) == 1);
	assert(eas_fs_close(&fp) == 0);

	assert(memfs_find(&root_vol, "/root.txt") != NULL);
	assert(memfs_find(&root_vol, "/sd2/x") != NULL);
	assert(memfs_find(&sd_vol, "/card.txt") != NULL);
	assert(memfs_find(&sd_vol, "/x") == NULL);

	/* Cross-mount rename must fail with -EXDEV. */
	assert(eas_fs_rename("/root.txt", "/sd/moved.txt") == -EXDEV);

	/* Same-mount rename, stat, statvfs, mkfs. */
	assert(eas_fs_rename("/sd/card.txt", "/sd/card2.txt") == 0);
	struct eas_fs_dirent st;

	assert(eas_fs_stat("/sd/card2.txt", &st) == 0);
	assert(st.type == EAS_FS_DIR_ENTRY_FILE && st.size == 1);
	assert(eas_fs_stat("/sd", &st) == 0);
	assert(st.type == EAS_FS_DIR_ENTRY_DIR);

	struct eas_fs_statvfs sv;

	assert(eas_fs_statvfs("/sd", &sv) == 0);
	assert(sv.f_blocks == MEMFS_MAX_NODES && sv.f_bfree == MEMFS_MAX_NODES - 1);

	g_memfs_mkfs_calls = 0;
	assert(eas_fs_mkfs("memfs", "0:", NULL) == 0);
	assert(g_memfs_mkfs_calls == 1);

	assert(eas_fs_unmount(&sd_mp) == 0);
	assert(!eas_fs_is_mounted("/sd"));
	assert(eas_fs_unmount(&root_mp) == 0);
	assert(eas_fs_unregister("memfs") == 0);
	puts("  vfs registry, mount & longest-prefix OK");
}

static void test_vfs_file_dir_and_ro(void)
{
	assert(eas_fs_register("memfs", &memfs_ops) == 0);
	struct memfs_vol vol;

	memset(&vol, 0, sizeof(vol));
	struct eas_fs_mount mp = {.type = "memfs", .mnt_point = "/", .fs_data = &vol};

	assert(eas_fs_mount(&mp) == 0);

	/* File write / seek / tell / read / append / truncate / sync. */
	struct eas_fs_file fp;

	eas_fs_file_init(&fp);
	assert(eas_fs_close(&fp) == -EBADF);
	assert(eas_fs_open(&fp, "/data.bin", EAS_FS_O_RDWR | EAS_FS_O_CREATE | EAS_FS_O_TRUNC) ==
	       0);
	assert(eas_fs_write(&fp, "hello world", 11) == 11);
	assert(eas_fs_tell(&fp) == 11);
	assert(eas_fs_sync(&fp) == 0 && vol.sync_count == 1);
	assert(eas_fs_lseek(&fp, -5, EAS_FS_SEEK_END) == 0);
	assert(eas_fs_tell(&fp) == 6);

	char buf[16];

	assert(eas_fs_read(&fp, buf, sizeof(buf)) == 5);
	assert(memcmp(buf, "world", 5) == 0);
	assert(eas_fs_lseek(&fp, -1, EAS_FS_SEEK_SET) == -EINVAL);
	assert(eas_fs_truncate(&fp, 5) == 0);
	assert(eas_fs_close(&fp) == 0);

	/* Append mode. */
	assert(eas_fs_open(&fp, "/data.bin", EAS_FS_O_RDWR | EAS_FS_O_APPEND) == 0);
	assert(eas_fs_write(&fp, "!", 1) == 1);
	assert(eas_fs_lseek(&fp, 0, EAS_FS_SEEK_SET) == 0);
	assert(eas_fs_read(&fp, buf, sizeof(buf)) == 6);
	assert(memcmp(buf, "hello!", 6) == 0);
	assert(eas_fs_close(&fp) == 0);

	/* Read-only handle rejects write; write-only rejects read. */
	assert(eas_fs_open(&fp, "/data.bin", EAS_FS_O_READ) == 0);
	assert(eas_fs_write(&fp, "x", 1) == -EACCES);
	assert(eas_fs_close(&fp) == 0);

	/* Directory & unlink. */
	assert(eas_fs_mkdir("/sub") == 0);
	struct eas_fs_dir dp;

	eas_fs_dir_init(&dp);
	assert(eas_fs_opendir(&dp, "/") == 0);
	int count = 0;
	struct eas_fs_dirent ent;

	while (eas_fs_readdir(&dp, &ent) == 0 && ent.name[0] != '\0')
		count++;
	assert(count == 2);
	assert(eas_fs_closedir(&dp) == 0);

	/* Active open file or directory blocks unmount with -EBUSY; unmounted
	 * (even garbage-filled) mount struct fails unmount with -EINVAL. */
	struct eas_fs_mount garbage_mp;

	memset(&garbage_mp, 0xA5, sizeof(garbage_mp));
	assert(eas_fs_unmount(&garbage_mp) == -EINVAL);

	assert(eas_fs_open(&fp, "/data.bin", EAS_FS_O_READ) == 0);
	assert(eas_fs_unmount(&mp) == -EBUSY);
	assert(eas_fs_close(&fp) == 0);

	assert(eas_fs_opendir(&dp, "/") == 0);
	assert(eas_fs_unmount(&mp) == -EBUSY);
	assert(eas_fs_closedir(&dp) == 0);

	assert(eas_fs_unlink("/sub") == 0);
	assert(eas_fs_unmount(&mp) == 0);

	/* Read-only mount enforces -EROFS on all mutations. */
	mp.flags = EAS_FS_MNT_RDONLY;
	assert(eas_fs_mount(&mp) == 0);
	assert(eas_fs_open(&fp, "/data.bin", EAS_FS_O_READ) == 0);
	assert(eas_fs_read(&fp, buf, 6) == 6);
	assert(eas_fs_close(&fp) == 0);
	assert(eas_fs_open(&fp, "/data.bin", EAS_FS_O_WRITE) == -EROFS);
	assert(eas_fs_open(&fp, "/new.bin", EAS_FS_O_READ | EAS_FS_O_CREATE) == -EROFS);
	assert(eas_fs_unlink("/data.bin") == -EROFS);
	assert(eas_fs_mkdir("/rodir") == -EROFS);
	assert(eas_fs_rename("/data.bin", "/x") == -EROFS);

	assert(eas_fs_unmount(&mp) == 0);
	assert(eas_fs_unregister("memfs") == 0);
	puts("  vfs file/dir/append/readonly OK");
}

/* ---- VFS poll/select provider tests ------------------------------------- */

struct fake_dev_poll {
	int base;
	short state[4];
	bool notify_on_first_scan;
	bool notify_from_isr;
	int scan_count;
};

static short fake_poll_events(void *ctx, int fd, short events)
{
	struct fake_dev_poll *d = ctx;
	int idx = fd - d->base;

	if (idx < 0 || idx >= 4)
		return POLLNVAL;

	d->scan_count++;
	if (d->notify_on_first_scan && d->scan_count == 1) {
		/* Simulate an event racing the initial scan: readiness becomes
		 * true and eas_poll_notify() fires BEFORE poll() calls
		 * eas_sem_take().  The waiter must NOT lose the wakeup. */
		d->state[idx] = POLLIN;
		if (d->notify_from_isr) {
			eas_host_set_isr(true);
			eas_poll_notify(fd);
			eas_host_set_isr(false);
		} else {
			eas_poll_notify(fd);
		}
		return 0; /* initial scan observed "not ready yet" */
	}
	return (short)(d->state[idx] & (events | POLLERR | POLLHUP | POLLNVAL));
}

static const struct eas_poll_ops fake_poll_ops = {
	.poll_events = fake_poll_events,
};

static void test_vfs_poll_and_select(void)
{
	static struct fake_dev_poll dev_a = {.base = 10};
	static struct fake_dev_poll dev_b = {.base = 20};
	static struct fake_dev_poll dev_hi = {.base = 40};

	assert(eas_poll_register(INT_MAX - 1, 4, &fake_poll_ops, &dev_a) == -EINVAL);
	assert(eas_poll_register(10, 4, &fake_poll_ops, &dev_a) == 0);
	/* Idempotent re-register OK; overlapping range rejected. */
	assert(eas_poll_register(10, 4, &fake_poll_ops, &dev_a) == 0);
	assert(eas_poll_register(12, 4, &fake_poll_ops, &dev_b) == -EEXIST);
	assert(eas_poll_register(20, 4, &fake_poll_ops, &dev_b) == 0);
	assert(eas_poll_register(40, 4, &fake_poll_ops, &dev_hi) == 0);

	/* Unregistered fd reports POLLNVAL immediately; poll() rejected in ISR. */
	struct pollfd pfd = {.fd = 5, .events = POLLIN, .revents = 0};
	assert(poll(&pfd, 1, 0) == 1);
	assert(pfd.revents == POLLNVAL);

	eas_host_set_isr(true);
	assert(poll(&pfd, 1, 0) == -EINVAL);
	eas_host_set_isr(false);

	/* Multiplex across two independent providers (fast path). */
	dev_a.state[0] = POLLIN; /* fd 10 readable */
	dev_b.state[1] = 0;      /* fd 21 idle */

	struct pollfd fds[2] = {
		{.fd = 10, .events = POLLIN, .revents = 0},
		{.fd = 21, .events = POLLIN, .revents = 0},
	};
	assert(poll(fds, 2, 0) == 1);
	assert(fds[0].revents == POLLIN);
	assert(fds[1].revents == 0);

	/* select() across both providers clears non-ready bits. */
	fd_set rfds;
	struct timeval tv = {.tv_sec = 0, .tv_usec = 0};

	FD_ZERO(&rfds);
	FD_SET(10, &rfds);
	FD_SET(21, &rfds);
	assert(select(22, &rfds, NULL, NULL, &tv) == 1);
	assert(FD_ISSET(10, &rfds) != 0);
	assert(FD_ISSET(21, &rfds) == 0);

	/* Slow path 1: notify-during-scan (thread context) must not lose wakeup. */
	dev_b.state[0] = 0;
	dev_b.scan_count = 0;
	dev_b.notify_on_first_scan = true;
	dev_b.notify_from_isr = false;
	pfd.fd = 20;
	pfd.events = POLLIN;
	pfd.revents = 0;
	assert(poll(&pfd, 1, -1) == 1);
	assert(pfd.revents == POLLIN);
	assert(dev_b.scan_count == 2);
	assert(arch_irq_enabled());

	/* Slow path 2: notify-during-scan from ISR on fd >= 32 (watch_high). */
	dev_hi.state[0] = 0;
	dev_hi.scan_count = 0;
	dev_hi.notify_on_first_scan = true;
	dev_hi.notify_from_isr = true;
	pfd.fd = 40;
	pfd.events = POLLIN;
	pfd.revents = 0;
	assert(poll(&pfd, 1, -1) == 1);
	assert(pfd.revents == POLLIN);
	assert(dev_hi.scan_count == 2);
	assert(arch_irq_enabled());

	/* Slow path 3: blocking poll() under eas_sched_lock() returns -EDEADLK
	 * and cleanly unlinks its stack waiter; large timeval does not wrap. */
	dev_b.notify_on_first_scan = false;
	dev_b.state[1] = 0;
	pfd.fd = 21;
	pfd.events = POLLIN;
	pfd.revents = 0;
	eas_sched_lock();
	assert(poll(&pfd, 1, 100) == -EDEADLK);
	FD_ZERO(&rfds);
	FD_SET(21, &rfds);
	struct timeval huge_tv = {.tv_sec = 3000000L, .tv_usec = 999999L};
	assert(select(22, &rfds, NULL, NULL, &huge_tv) == -EDEADLK);
	eas_sched_unlock();
	assert(arch_irq_enabled());

	puts("  vfs poll/select multi-provider + slow path OK");
}

int main(void)
{
	puts("=== test_vfs (host) ===");
	assert(eas_malloc_init(host_heap_mem, sizeof(host_heap_mem)) == 0);
	eas_kernel_init();
	assert(eas_thread_create(&main_thread, "host_main", 20, main_stack, sizeof(main_stack),
				 dummy_entry, NULL) != NULL);
	g_current_thread = &main_thread;

	test_vfs_registry_and_mount();
	test_vfs_file_dir_and_ro();
	test_vfs_poll_and_select();
	puts("test_vfs: ALL PASSED");
	return 0;
}
