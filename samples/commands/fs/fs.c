/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief "fs" shell command -- VFS (FatFs on SD) exercise
 *
 * One command, subcommand-style, over the VFS root "/" backed by the
 * "fatfs" driver (subsys/fs/fatfs):
 *
 *   fs mkfs            format drive 0 (FAT/FAT32)
 *   fs mount           mount "fatfs" at "/"
 *   fs ls [path]       list a directory
 *   fs cat <path>      dump a text file
 *   fs write <p> <t>   create/overwrite <p> with the words <t>
 *   fs rm <path>       delete a file or (empty) directory
 *   fs mkdir <path>    create a directory
 *   fs info            volume free space
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <eas/compiler.h>
#include <eas/fs/fs.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

static struct eas_fs_mount s_mp = {
	.type = "fatfs",
	.mnt_point = "/",
};

static uint8_t s_buf[512] EAS_EXT_RAM;

static int ensure_mounted(void)
{
	if (eas_fs_is_mounted("/"))
		return 0;
	return eas_fs_mount(&s_mp);
}

static const char *normalize_path(const char *in, char *out, size_t cap)
{
	if (in == NULL || in[0] == '\0')
		return "/";
	if (in[0] == '/')
		return in;
	size_t n = strlen(in);

	if (n + 2u > cap)
		n = cap - 2u;
	out[0] = '/';
	memcpy(out + 1, in, n);
	out[n + 1u] = '\0';
	return out;
}

static const char *basename_of(const char *path)
{
	const char *base = strrchr(path, '/');

	return base != NULL ? base + 1 : path;
}

static void cmd_ls(const char *raw_path)
{
	char pbuf[128];
	const char *path = normalize_path(raw_path, pbuf, sizeof(pbuf));
	struct eas_fs_dir dir;

	eas_fs_dir_init(&dir);
	int rc = eas_fs_opendir(&dir, path);

	if (rc != 0) {
		printk("fs: opendir %s: err %d\n", path, rc);
		return;
	}

	for (;;) {
		struct eas_fs_dirent ent;

		rc = eas_fs_readdir(&dir, &ent);
		if (rc != 0 || ent.name[0] == '\0')
			break;

		printk("  %-12s %8u  %s\n", ent.name, (unsigned)ent.size,
		       ent.type == EAS_FS_DIR_ENTRY_DIR ? "DIR" : "");
	}
	(void)eas_fs_closedir(&dir);
	printk("fs: %s listed\n", path);
}

static void cmd_cat(const char *raw_path)
{
	char pbuf[128];
	const char *path = normalize_path(raw_path, pbuf, sizeof(pbuf));
	struct eas_fs_file fp;

	eas_fs_file_init(&fp);
	int rc = eas_fs_open(&fp, path, EAS_FS_O_READ);

	if (rc != 0) {
		printk("fs: open %s: err %d\n", path, rc);
		return;
	}

	for (;;) {
		int got = eas_fs_read(&fp, s_buf, sizeof(s_buf) - 1u);

		if (got < 0) {
			printk("\nfs: read %s: err %d\n", path, got);
			(void)eas_fs_close(&fp);
			return;
		}
		if (got == 0)
			break;
		s_buf[got] = '\0';
		printk("%s", (const char *)s_buf);
	}
	(void)eas_fs_close(&fp);
	printk("\n");
}

static void cmd_write(uint32_t argc, char *argv[])
{
	char pbuf[128];
	const char *path = normalize_path(argv[2], pbuf, sizeof(pbuf));
	struct eas_fs_file fp;

	eas_fs_file_init(&fp);
	int rc = eas_fs_open(&fp, path, EAS_FS_O_WRITE | EAS_FS_O_CREATE | EAS_FS_O_TRUNC);

	if (rc != 0) {
		printk("fs: open %s: err %d\n", path, rc);
		return;
	}

	unsigned int total = 0;

	for (uint32_t i = 3u; i < argc; i++) {
		int w = eas_fs_write(&fp, argv[i], strlen(argv[i]));

		if (w < 0) {
			rc = w;
			break;
		}
		total += (unsigned int)w;
		if (i + 1u < argc) {
			w = eas_fs_write(&fp, " ", 1u);
			if (w < 0) {
				rc = w;
				break;
			}
			total += (unsigned int)w;
		}
	}

	if (rc == 0) {
		int w = eas_fs_write(&fp, "\n", 1u);

		if (w < 0)
			rc = w;
		else
			total += (unsigned int)w;
	}
	if (rc != 0)
		printk("fs: write %s: err %d\n", path, rc);
	else
		printk("fs: wrote %u bytes to %s\n", total, path);

	(void)eas_fs_close(&fp);
}

static void cmd_info(void)
{
	struct eas_fs_statvfs st;
	int rc = eas_fs_statvfs("/", &st);

	if (rc != 0) {
		printk("fs: statvfs: err %d\n", rc);
		return;
	}

	printk("fs: %lu/%lu clusters free x %lu bytes/cluster\n", st.f_bfree, st.f_blocks,
	       st.f_bsize);
	printk("fs: (card geometry: 'sd' command)\n");
}

static void fs_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;

	if (argc < 2u) {
		printk("usage: fs mkfs|mount|ls [path]|cat <p>|write <p> <t>|"
		       "rm <p>|mkdir <p>|info\n");
		return;
	}

	if (strcmp(argv[1], "mkfs") == 0) {
		if (eas_fs_is_mounted("/")) {
			int urc = eas_fs_unmount(&s_mp);

			if (urc != 0) {
				printk("fs: mkfs: unmount failed (%d)\n", urc);
				return;
			}
		}
		int rc = eas_fs_mkfs("fatfs", "", NULL);

		printk("fs: mkfs: %s (%d)\n", rc == 0 ? "OK" : "ERR", rc);
		return;
	}

	if (strcmp(argv[1], "mount") == 0) {
		int rc = ensure_mounted();

		printk("fs: mount: %s (%d)\n", rc == 0 ? "OK" : "ERR", rc);
		return;
	}

	if (strcmp(argv[1], "ls") == 0) {
		int rc = ensure_mounted();

		if (rc == 0)
			cmd_ls(argc >= 3u ? argv[2] : "/");
		else
			printk("fs: mount: err %d\n", rc);
		return;
	}

	if (strcmp(argv[1], "cat") == 0) {
		if (argc < 3u) {
			printk("usage: fs cat <path>\n");
			return;
		}
		int rc = ensure_mounted();

		if (rc == 0)
			cmd_cat(argv[2]);
		else
			printk("fs: mount: err %d\n", rc);
		return;
	}

	if (strcmp(argv[1], "write") == 0) {
		if (argc < 3u) {
			printk("usage: fs write <path> [words...]\n");
			return;
		}
		int rc = ensure_mounted();

		if (rc == 0)
			cmd_write(argc, argv);
		else
			printk("fs: mount: err %d\n", rc);
		return;
	}

	if (strcmp(argv[1], "rm") == 0 || strcmp(argv[1], "mkdir") == 0) {
		bool is_mkdir = strcmp(argv[1], "mkdir") == 0;

		if (argc < 3u) {
			printk("usage: fs %s <path>\n", argv[1]);
			return;
		}
		int rc = ensure_mounted();

		if (rc != 0) {
			printk("fs: mount: err %d\n", rc);
			return;
		}
		char pbuf[128];
		const char *path = normalize_path(argv[2], pbuf, sizeof(pbuf));

		rc = is_mkdir ? eas_fs_mkdir(path) : eas_fs_unlink(path);
		printk("fs: %s %s: %s (%d)\n", argv[1], basename_of(path), rc == 0 ? "OK" : "ERR",
		       rc);
		return;
	}

	if (strcmp(argv[1], "info") == 0) {
		int rc = ensure_mounted();

		if (rc == 0)
			cmd_info();
		else
			printk("fs: mount: err %d\n", rc);
		return;
	}

	printk("usage: fs mkfs|mount|ls [path]|cat <p>|write <p> <t>|"
	       "rm <p>|mkdir <p>|info\n");
}

EAS_SHELL_CMD_ADD(fs, fs_cmd, "VFS (FatFs on SD): mkfs|mount|ls|cat|write|rm|mkdir|info");
