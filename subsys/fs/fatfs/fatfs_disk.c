/*-----------------------------------------------------------------------*/
/* FatFs disk I/O layer for eastra -- SD card via include/eas/sd/sd.h */
/*-----------------------------------------------------------------------*/

/**
 * @file
 * @brief FATFS <-> SD card bridge (drive 0 = the SDCARD0 board alias)
 *
 * Drive 0 is wired to the board's SD card slot through the SD card
 * stack: disk_initialize() runs the card bring-up (identification,
 * select) and disk_read()/disk_write() are thin passes over the
 * 512-byte block API -- the exact layering the SD header documents
 * ("a future FATFS port's disk layer").
 *
 * FatFs mounts lazily: disk_initialize() fires on the first volume
 * access (f_mkfs, or a forced f_mount), so a boot without a card is
 * fine -- the first fs command reports the init error instead.
 */

#include <ff.h>
#include <diskio.h>

#include <eas/sd/sd.h>

#include <generated/dt_devices.h>
#include <eas/log.h>

EAS_LOG_REGISTER(fs, CONFIG_FATFS_LOG_LEVEL);

#ifndef DT_ALIAS_SDCARD0
#error "CONFIG_FS_FATFS needs a board SD card alias (DT_ALIAS_SDCARD0)"
#endif

static struct sd_card s_card;
static bool s_ready;

DSTATUS disk_status(BYTE pdrv)
{
	if (pdrv != 0u)
		return STA_NOINIT;
	return s_ready ? 0u : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
	if (pdrv != 0u)
		return STA_NOINIT;
	if (s_ready)
		return 0u;

	/* Card swap detection the cheap way: a re-init re-runs the
	 * whole identification sequence, so an unplug/plug cycle just
	 * works on the next mount attempt. */
	if (sd_init(DT_ALIAS_SDCARD0, &s_card) != 0)
		return STA_NOINIT;

	s_ready = true;
	EAS_LOG_INF(fs, "disk0 up: %u blocks x %u bytes", (unsigned)s_card.block_count,
		    (unsigned)SD_BLOCK_SIZE);
	return 0u;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
	int rc;

	if (pdrv != 0u || !s_ready)
		return RES_NOTRDY;

	rc = sd_read_blocks(&s_card, buff, (uint32_t)sector, count);
	if (rc != 0) {
		EAS_LOG_ERR(fs, "disk read lba %u n%u failed (%d)", (unsigned)sector, count, rc);
		return RES_ERROR;
	}
	return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
	int rc;

	if (pdrv != 0u || !s_ready)
		return RES_NOTRDY;

	rc = sd_write_blocks(&s_card, buff, (uint32_t)sector, count);
	if (rc != 0) {
		EAS_LOG_ERR(fs, "disk write lba %u n%u failed (%d)", (unsigned)sector, count, rc);
		return RES_ERROR;
	}
	return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
	if (pdrv != 0u || !s_ready)
		return RES_NOTRDY;

	switch (cmd) {
		case CTRL_SYNC:
			/* Writes complete inside sd_write_blocks(): nothing
			 * buffered above this layer. */
			return RES_OK;

		case GET_SECTOR_COUNT:
			*(LBA_t *)buff = (LBA_t)s_card.block_count;
			return RES_OK;

		case GET_BLOCK_SIZE:
			/* Erase-block granularity in sectors: 1 = no
			 * alignment constraint (f_mkfs accepts it). */
			*(DWORD *)buff = 1u;
			return RES_OK;

		case GET_SECTOR_SIZE: /* unreachable: FF_MIN_SS == FF_MAX_SS */
			*(WORD *)buff = SD_BLOCK_SIZE;
			return RES_OK;

		default:
			return RES_PARERR;
	}
}
