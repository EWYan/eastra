/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief SD card device API: block access, host contract, card context
 *
 * The SD stack is layered the way Zephyr's subsys/sd and NuttX's
 * mmcsd are:
 *
 *   - @ref sdio_card_init()/@ref sdio_read_blocks()/... the public
 *     consumer API: 512-byte block semantics, exactly what a FATFS
 *     port's disk_read()/disk_write() would call.
 *
 *   - the card protocol (subsys/sd/sd_card.c) speaks only the
 *     host contract below (@ref sdio_host_ops): one command-plus-
 *     optional-data request, clock and bus-width controls.  It is
 *     controller-agnostic and reusable by any host -- native SDIO
 *     controllers, a bit-bang SPI-mode host (SD over SPI answers
 *     only short R1 responses, sidestepping host controllers whose
 *     long-response path is unreliable), a real SPI bus, ...
 *
 *   - host drivers (under drivers/sdio) implement @c sdio_host_ops on
 *     their hardware and expose the public class through a
 *     @c sdio_driver_ops table that delegates to the protocol.
 *
 * The card context (@ref sd_card) is the protocol layer's state,
 * owned by whichever host driver instantiates the device.
 */

#ifndef EAS_DRIVERS_SDIO_H
#define EAS_DRIVERS_SDIO_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Block size the API speaks; forced on the card with CMD16. */
#define SDIO_BLOCK_SIZE 512u

/** Card family reported in @ref sdio_card_info.type. */
#define SDIO_CARD_SDSC_V1 1u /* standard capacity, spec < 2.0     */
#define SDIO_CARD_SDSC_V2 2u /* standard capacity, spec >= 2.0    */
#define SDIO_CARD_SDHC    3u /* high capacity (SDHC/SDXC)         */

/** Card identification and geometry, from CID/CSD. */
struct sdio_card_info {
	unsigned type;           /**< SDIO_CARD_* family               */
	uint8_t manufacturer_id; /**< CID MID                          */
	uint16_t oem_id;         /**< CID OID (ASCII pair)             */
	char name[6];            /**< CID product name, NUL-terminated */
	uint32_t serial;         /**< CID PSN                          */
	uint32_t rca;            /**< relative card address            */
	uint32_t block_size;     /**< always 512                       */
	uint32_t block_count;    /**< logical 512-byte blocks          */
};

/* ---------------- host contract ------------------------------------ */

/** Expected response kind for one command. */
enum sdio_resp_type {
	SDIO_RESP_NONE = 0, /* no response expected (CMD0 native)    */
	SDIO_RESP_SHORT,    /* 48-bit (R1/R6; native CMD8 uses R7)   */
	SDIO_RESP_LONG,     /* 136-bit (R2: CID/CSD, native only)    */
	SDIO_RESP_R3,       /* ACMD41: native R3 / SPI R1 + 4 bytes  */
	SDIO_RESP_R7        /* CMD8: native R7 / SPI R1 + 4 bytes    */
};

/** One host request: a command, optionally followed by a block
 *  data phase.  @p response always receives RESP1..RESP4 for a
 *  responded command (an SPI-mode host normalizes its R1-based
 *  responses into the same shape: R3/R7 payloads assemble into
 *  @c response[0]). */
struct sdio_host_req {
	uint8_t opcode;
	uint32_t arg;
	enum sdio_resp_type resp;
	bool raw; /* skip R1 error-bit validation (R6/R7/
		   *  status-style responses)             */
	uint32_t response[4];
	uint8_t *buf;   /* NULL: command only                   */
	uint32_t bytes; /* data-phase length when @p buf set    */
	bool read;      /* data direction when @p buf != NULL   */
};

/** Host controller contract -- the whole card protocol ever sees
 *  of the bus hardware. */
struct sdio_host_ops {
	/** @brief Send one command (+ optional data phase). */
	int (*request)(const struct device *dev, struct sdio_host_req *req);

	/** @brief Run the card clock at @p hz (powers the card
	 *         interface up on the way; an SPI host maps this to
	 *         its bit rate). */
	int (*set_clock)(const struct device *dev, unsigned hz);

	/** @brief Native bus width: 1 or 4.  SPI-mode hosts have
	 *        no concept of this and may return 0 unconditionally
	 *        (the card protocol never asks in SPI mode). */
	int (*set_bus_width)(const struct device *dev, unsigned bits);
};

/** Host handle: which device, through which ops. */
struct sdio_host {
	const struct device *dev;
	const struct sdio_host_ops *ops;
};

/* ---------------- card protocol context ---------------------------- */

/** Card context: the protocol layer's state, one per host. */
struct sd_card {
	struct sdio_host host;
	bool is_spi;          /**< SPI-mode transfer (short responses,
			       *  token data, no RCA/select)          */
	unsigned type;        /**< SDIO_CARD_* family                */
	uint32_t rca;         /**< relative card address (native)    */
	uint32_t csd[4];      /**< raw CSD                           */
	uint32_t block_count; /**< logical 512-byte blocks           */
	uint8_t mid;          /**< CID manufacturer ID               */
	uint16_t oid;         /**< CID OEM/application ID            */
	char pnm[6];          /**< CID product name, NUL-terminated  */
	uint32_t psn;         /**< CID product serial number         */
	bool ready;           /**< card identified and selected      */
};
static inline int sd_host_request(struct sd_card *card, struct sdio_host_req *req)
{
	return card->host.ops->request(card->host.dev, req);
}

static inline int sd_host_set_clock(struct sd_card *card, unsigned hz)
{
	return card->host.ops->set_clock(card->host.dev, hz);
}

static inline int sd_host_set_bus_width(struct sd_card *card, unsigned bits)
{
	return card->host.ops->set_bus_width(card->host.dev, bits);
}

/* Card protocol (subsys/sd/sd_card.c) -- the public sdio_driver_ops
 * hooks delegate here. */
int sd_card_init(struct sd_card *card);
int sd_card_get_info(struct sd_card *card, struct sdio_card_info *info);
int sd_card_read(struct sd_card *card, uint8_t *buf, uint32_t start, uint32_t count);
int sd_card_write(struct sd_card *card, const uint8_t *buf, uint32_t start, uint32_t count);

/* ---------------- public block API --------------------------------- */

/** Driver ops table.  Hooks may be NULL when the instance (or
 *  driver) lacks a capability; the wrappers return @c -ENOSYS. */
struct sdio_driver_ops {
	/** @brief Run the card identification/initialization
	 *         sequence.  @return 0 or a negative errno
	 *         (-ENODEV when no card answers). */
	int (*card_init)(const struct device *dev);

	/** @brief Fill @p info with the card's identification and
	 *         geometry (card must be initialized first). */
	int (*get_info)(const struct device *dev, struct sdio_card_info *info);

	/** @brief Read @p count 512-byte blocks starting at LBA
	 *         @p start into @p buf. */
	int (*read_blocks)(const struct device *dev, uint8_t *buf, uint32_t start, uint32_t count);

	/** @brief Write @p count 512-byte blocks from @p buf at
	 *         LBA @p start.  Destructive: no erase guards. */
	int (*write_blocks)(const struct device *dev, const uint8_t *buf, uint32_t start,
			    uint32_t count);
};

/** Fetch the SDIO ops table attached to a device (NULL-safe). */
static inline const struct sdio_driver_ops *sdio_ops(const struct device *dev)
{
	return dev ? (const struct sdio_driver_ops *)dev->api : NULL;
}

/** @brief Run the card bring-up sequence. */
static inline int sdio_card_init(const struct device *dev)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->card_init == NULL)
		return -ENOSYS;
	return ops->card_init(dev);
}

/** @brief Fill @p info with card identification and geometry. */
static inline int sdio_get_info(const struct device *dev, struct sdio_card_info *info)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->get_info == NULL)
		return -ENOSYS;
	return ops->get_info(dev, info);
}

/** @brief Read @p count 512-byte blocks from LBA @p start. */
static inline int sdio_read_blocks(const struct device *dev, uint8_t *buf, uint32_t start,
				   uint32_t count)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->read_blocks == NULL)
		return -ENOSYS;
	return ops->read_blocks(dev, buf, start, count);
}

/** @brief Write @p count 512-byte blocks at LBA @p start. */
static inline int sdio_write_blocks(const struct device *dev, const uint8_t *buf, uint32_t start,
				    uint32_t count)
{
	const struct sdio_driver_ops *ops = sdio_ops(dev);

	if (ops == NULL || ops->write_blocks == NULL)
		return -ENOSYS;
	return ops->write_blocks(dev, buf, start, count);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_SDIO_H */
