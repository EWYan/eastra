/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief SD card sample
 *
 * Registers the 'sd' shell command -- the official demo's SD card
 * experiment (实验38) with printk in place of the LCD:
 *
 *   sd                    bring the card up and print its type,
 *                         IDs, capacity and geometry
 *   sd read <sec> [cnt]   hexdump <cnt> sectors from <sec>
 *                         (default 1, capped at 4)
 *   sd write <sec> [cnt]  write the i*3 test pattern over <cnt>
 *                         sectors from <sec> -- DESTRUCTIVE, and
 *                         never write all-0xFF data at a card
 *                         (the official demo's warning)
 *
 * Block I/O rides the sdio device class: the ops this sample
 * calls are exactly what a FATFS port's disk_read()/disk_write()
 * would call.  Card detection is by command timeout, so a boot
 * without a card just means 'sd' reports -ETIMEDOUT.
 */

#include <stdbool.h>
#include <string.h>

#include <eas/drivers/sdio.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <generated/dt_devices.h>

#define SD_DEVICE       DT_SDC
#define MAX_DUMP_BLOCKS 4u

/* Shell-thread stack is tight: the I/O buffer is static, and the
 * shell commands serialize on one thread anyway. */
static uint8_t sdbuf[MAX_DUMP_BLOCKS * SDIO_BLOCK_SIZE];

/* The kernel libc has no stdlib: parse decimal by hand. */
static unsigned parse_dec(const char *s)
{
	unsigned v = 0u;

	for (; *s >= '0' && *s <= '9'; s++)
		v = v * 10u + (unsigned)(*s - '0');
	return v;
}

/* The card bring-up runs once per boot, on first use -- every
 * command path goes through here, so 'sd read' alone works too. */
static bool card_up;

static int card_bring_up(void)
{
	struct sdio_card_info info;
	int rc;

	if (card_up)
		return 0;

	rc = sdio_card_init(SD_DEVICE);
	if (rc != 0) {
		printk("sd: card init failed (%d) -- insert a card?\n", rc);
		return rc;
	}

	rc = sdio_get_info(SD_DEVICE, &info);
	if (rc != 0) {
		printk("sd: get_info failed (%d)\n", rc);
		return rc;
	}

	static const char *type_name[] = {
		"?",
		"SDSC V1",
		"SDSC V2",
		"SDHC/SDXC",
	};

	printk("sd: %s, MID %02x OID %04x, name '%s', serial %08x\n", type_name[info.type],
	       info.manufacturer_id, info.oem_id, info.name, info.serial);
	printk("sd: rca %u, %u blocks x %u bytes = %u MB\n", info.rca, info.block_count,
	       info.block_size, (unsigned)(((uint64_t)info.block_count * info.block_size) >> 20));
	card_up = true;
	return 0;
}

static void sd_dump(const uint8_t *buf, uint32_t bytes)
{
	for (uint32_t i = 0u; i < bytes; i++) {
		printk("%02x ", buf[i]);

		if ((i & 0xFu) == 0xFu || i + 1u == bytes)
			printk("\n");
	}
}

static void sd_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;

	if (argc >= 2u && strcmp(argv[1], "read") == 0) {
		uint32_t sec = argc >= 3u ? parse_dec(argv[2]) : 0u;
		uint32_t cnt = argc >= 4u ? parse_dec(argv[3]) : 1u;
		int rc;

		if (cnt == 0u || cnt > MAX_DUMP_BLOCKS) {
			printk("sd: block count 1..%u\n", MAX_DUMP_BLOCKS);
			return;
		}
		if (card_bring_up() != 0)
			return;

		rc = sdio_read_blocks(SD_DEVICE, sdbuf, sec, cnt);

		if (rc != 0) {
			printk("sd: read %u.. failed (%d)\n", sec, rc);
			return;
		}
		printk("sd: sector %u (%u blocks):\n", sec, cnt);
		sd_dump(sdbuf, cnt * SDIO_BLOCK_SIZE);
		return;
	}

	if (argc >= 2u && strcmp(argv[1], "write") == 0) {
		uint32_t sec = argc >= 3u ? parse_dec(argv[2]) : 0u;
		uint32_t cnt = argc >= 4u ? parse_dec(argv[3]) : 1u;
		int rc;

		if (cnt == 0u || cnt > MAX_DUMP_BLOCKS) {
			printk("sd: block count 1..%u\n", MAX_DUMP_BLOCKS);
			return;
		}
		if (card_bring_up() != 0)
			return;

		printk("sd: writing the i*3 pattern over %u blocks at %u -- data is lost!\n", cnt,
		       sec);

		for (uint32_t i = 0u; i < cnt * SDIO_BLOCK_SIZE; i++)
			sdbuf[i] = (uint8_t)(i * 3u);

		rc = sdio_write_blocks(SD_DEVICE, sdbuf, sec, cnt);

		if (rc != 0)
			printk("sd: write failed (%d)\n", rc);
		else
			printk("sd: write over\n");
		return;
	}

	/* 'sd': bring-up + identification. */
	(void)card_bring_up();
}

EAS_SHELL_CMD_ADD(sd, sd_cmd,
		  "sd [read <sec> [cnt]|write <sec> [cnt]]: card info, sector hexdump, "
		  "test-pattern write (destructive)");
