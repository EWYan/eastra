/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief SD card subsystem interface: host contract, card context
 *
 * The SD stack is layered the way Zephyr's subsys/sd, NuttX's
 * mmcsd and Linux's MMC core are -- and like Linux's
 * <linux/mmc/host.h>, this header is owned by the subsystem and
 * included by the host drivers that plug into it:
 *
 *   subsys/sd/sd_card.c   the card protocol: SD-spec command
 *                         sequences (bring-up, CID/CSD decode,
 *                         block I/O) spoken ONLY through the host
 *                         contract below.  No controller
 *                         knowledge, no drivers/ include.
 *
 *   drivers under drivers/sdio: host controllers -- implement
 *                         @ref sd_host_ops on their hardware
 *                         and expose the public block API
 *                         (<eas/drivers/sdio.h>) through a
 *                         sdio_driver_ops table that delegates to
 *                         the protocol entry points here.
 *
 * The contract is one command-plus-optional-data request plus
 * clock/bus-width controls -- small enough that a native SDIO
 * controller and a bit-banged SPI-mode host implement it with the
 * same protocol on top (SPI mode answers only short R1 responses,
 * which sidesteps host controllers whose long-response path is
 * unreliable).
 */

#ifndef EAS_SD_H
#define EAS_SD_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Block size the API speaks; forced on the card with CMD16. */
#define SD_BLOCK_SIZE 512u

/** Card family reported in @ref sd_card_info.type. */
#define SD_CARD_SDSC_V1 1u /* standard capacity, spec < 2.0     */
#define SD_CARD_SDSC_V2 2u /* standard capacity, spec >= 2.0    */
#define SD_CARD_SDHC    3u /* high capacity (SDHC/SDXC)         */

/** Card identification and geometry, from CID/CSD. */
struct sd_card_info {
	unsigned type;           /**< SD_CARD_* family               */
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
enum SD_RESP_type {
	SD_RESP_NONE = 0, /* no response expected (CMD0 native)    */
	SD_RESP_SHORT,    /* 48-bit (R1/R6; native CMD8 uses R7)   */
	SD_RESP_LONG,     /* 136-bit (R2: CID/CSD, native only)    */
	SD_RESP_R3,       /* ACMD41: native R3 / SPI R1 + 4 bytes  */
	SD_RESP_R7        /* CMD8: native R7 / SPI R1 + 4 bytes    */
};

/** One host request: a command, optionally followed by a block
 *  data phase.  @p response always receives RESP1..RESP4 for a
 *  responded command (an SPI-mode host normalizes its R1-based
 *  responses into the same shape: R3/R7 payloads assemble into
 *  @c response[0]). */
struct sd_host_req {
	uint8_t opcode;
	uint32_t arg;
	enum SD_RESP_type resp;
	bool raw; /* skip R1 error-bit validation (R6/R7/
		   *  status-style responses)             */
	uint32_t response[4];
	uint8_t *buf;   /* NULL: command only                   */
	uint32_t bytes; /* data-phase length when @p buf set    */
	bool read;      /* data direction when @p buf != NULL   */
};

/** Host controller contract -- the whole card protocol ever sees
 *  of the bus hardware. */
struct sd_host_ops {
	/** @brief Send one command (+ optional data phase). */
	int (*request)(const struct device *dev, struct sd_host_req *req);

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
struct sd_host {
	const struct device *dev;
	const struct sd_host_ops *ops;
};

/* ---------------- card protocol context ---------------------------- */

/** Card context: the protocol layer's state, one per host. */
struct sd_card {
	struct sd_host host;
	bool is_spi;          /**< SPI-mode transfer (short responses,
			       *  token data, no RCA/select)          */
	unsigned type;        /**< SD_CARD_* family                */
	uint32_t rca;         /**< relative card address (native)    */
	uint32_t csd[4];      /**< raw CSD                           */
	uint32_t block_count; /**< logical 512-byte blocks           */
	uint8_t mid;          /**< CID manufacturer ID               */
	uint16_t oid;         /**< CID OEM/application ID            */
	char pnm[6];          /**< CID product name, NUL-terminated  */
	uint32_t psn;         /**< CID product serial number         */
	bool ready;           /**< card identified and selected      */
};

/** Send one command (+ optional data phase) through the host. */
static inline int sd_host_request(struct sd_card *card, struct sd_host_req *req)
{
	return card->host.ops->request(card->host.dev, req);
}

/** Run the card clock at @p hz (see @ref sd_host_ops). */
static inline int sd_host_set_clock(struct sd_card *card, unsigned hz)
{
	return card->host.ops->set_clock(card->host.dev, hz);
}

/** Native bus width (see @ref sd_host_ops). */
static inline int sd_host_set_bus_width(struct sd_card *card, unsigned bits)
{
	return card->host.ops->set_bus_width(card->host.dev, bits);
}

/* Card protocol (subsys/sd/sd_card.c): the public sdio_driver_ops
 * hooks in <eas/drivers/sdio.h> delegate here. */
int sd_card_init(struct sd_card *card);
int sd_card_get_info(struct sd_card *card, struct sd_card_info *info);
int sd_card_read(struct sd_card *card, uint8_t *buf, uint32_t start, uint32_t count);
int sd_card_write(struct sd_card *card, const uint8_t *buf, uint32_t start, uint32_t count);

#ifdef __cplusplus
}
#endif

#endif /* EAS_SD_H */
