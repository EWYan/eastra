/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/*
 * HCI transport: RPMsg static vrings over the nRF5340 IPC mailbox.
 *
 * Host (driver) side of the OpenAMP RPMsg "static vrings" link
 * Zephyr's hci_ipc firmware (network core) exposes.  Wire protocol
 * facts implemented here, mirroring Zephyr's
 * ipc_rpmsg_static_vrings backend and open-amp's rpmsg_virtio:
 *
 * Shared memory (app-core RAM the linker does not hand out), laid
 * out by a formula both sides compute independently:
 *
 *   shm + 0                STATUS  (u8: host writes DRIVER_OK last)
 *   ROUND_UP(shm + 4, 4)   buffer pool, 2 * num_desc * buf_size:
 *                            first half posted as RX buffers for the
 *                            peer to fill, second half used for TX
 *   pool + 2*num*bufs      RX VRING (host receives)
 *   ROUND_UP(rx_vq + ...)  TX VRING (host transmits)
 *
 * Vrings follow the virtio layout (descriptor table, avail ring,
 * used ring).  The host zeroes them at init, is the only avail-ring
 * writer on both, and consumes the used rings; the peer does the
 * inverse.  Kicks are bare IPC doorbells: host -> net on the TX
 * channel for every avail update, net -> host on the RX channel
 * whenever it fills buffers.
 *
 * Endpoint discovery is the RPMsg name service: the network core
 * announces endpoint "nrf_bt_hci" to address 0x35; the host binds
 * and answers with a zero-length message (the hci_ipc firmware
 * treats that as "bound").  Every other message in both directions
 * is one complete H4-framed HCI packet.
 */

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/config.h>
#include <eas/clock.h>
#include <eas/device.h>
#include <eas/drivers/mailbox.h>
#include <eas/mutex.h>
#include <eas/semaphore.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>
#include <sys_io.h>

#include <generated/dt_devices.h>

#include <nimble/ble.h>
#include <nimble/hci_common.h>
#include <nimble/transport.h>
#include <os/os.h>

#include "hci_rpmsg.h"

/* H4 packet type byte (the wire format the hci_ipc firmware uses). */
#define HCI_H4_CMD 0x01
#define HCI_H4_ACL 0x02
#define HCI_H4_EVT 0x04
#define HCI_H4_ISO 0x05

/* ---- wire constants fixed by the peer (hci_ipc) firmware ------------- */

/* RPMsg buffer size (payload plus the 16-byte RPMsg header):
 * open-amp's RPMSG_BUFFER_SIZE, the size the network-core
 * firmware builds its pools from; fits the largest HCI packet
 * (ACL/ISO 255 bytes) with room to spare. */
#define BT_RPMSG_BUF_SIZE 512u

/* Doorbell channels of the hci_ipc pairing: channel 0 carries
 * app->net kicks, channel 1 net->app (each core wires its own
 * SEND/RECEIVE registers; see the IPC driver header). */
#define BT_RPMSG_TX_CHANNEL 0u
#define BT_RPMSG_RX_CHANNEL 1u

/* ---- virtio wire structures (open-amp layouts, packed) ------------- */

struct vr_desc {
	uint64_t addr;
	uint32_t len;
	uint16_t flags;
	uint16_t next;
} __attribute__((packed));

struct vr_avail {
	uint16_t flags;
	uint16_t idx;
	uint16_t ring[];
} __attribute__((packed));

struct vr_used_elem {
	uint32_t id;
	uint32_t len;
} __attribute__((packed));

struct vr_used {
	uint16_t flags;
	uint16_t idx;
	struct vr_used_elem ring[];
} __attribute__((packed));

#define VR_DESC_F_WRITE     2u
#define VR_USED_F_NO_NOTIFY 1u

#define VIRTIO_CONFIG_STATUS_DRIVER_OK 0x04u

#define RPMSG_NS_EPT_ADDR 0x35u

/** RPMsg message header (payload follows in the same buffer). */
struct rpmsg_hdr {
	uint32_t src;
	uint32_t dst;
	uint32_t reserved;
	uint16_t len;
	uint16_t flags;
} __attribute__((packed));

/** Name-service announcement payload. */
struct rpmsg_ns_msg {
	char name[32];
	uint32_t addr;
	uint32_t flags;
} __attribute__((packed));

#define RPMSG_NS_CREATE  0u
#define RPMSG_NS_DESTROY 1u

/* Local endpoint address: anything but the NS address works, the
 * peer replies to whatever src it observed. */
#define BT_RPMSG_LOCAL_ADDR 0x40u

/** Bounded RX/TX descriptor count (fixed cookie arrays below). */
#define BT_RPMSG_MAX_DESC 64u

/* ---- link geometry (both sides must agree) ------------------------- */

#define VRING_ALIGN 4u
#define STATUS_SIZE VRING_ALIGN
#define VRING_COUNT 2u

static inline size_t vr_align_up(size_t v)
{
	return (v + VRING_ALIGN - 1u) & ~(size_t)(VRING_ALIGN - 1u);
}

/** open-amp vring_size(): descriptor table + avail (padded) + used. */
static size_t vr_vring_size(unsigned int num)
{
	size_t sz = num * sizeof(struct vr_desc) + 4u + 2u * num + 2u;

	sz = vr_align_up(sz);
	return sz + 4u + num * sizeof(struct vr_used_elem) + 2u;
}

/** Zephyr optimal_num_desc(): largest power-of-two desc count that fits. */
static unsigned int vr_optimal_num_desc(size_t shm_size, unsigned int buf_size)
{
	size_t avail = shm_size - STATUS_SIZE;
	unsigned int num = 1;

	while (avail > VRING_COUNT * (vr_align_up((size_t)buf_size * num) +
				      vr_align_up(vr_vring_size(num))))
		num++;
	num--;

	return num <= 1u ? 0u : 1u << (31u - __builtin_clz(num));
}

static inline void vr_barrier(void)
{
	__asm__ volatile("dmb" ::: "memory");
}

/* ---- one virtqueue -------------------------------------------------- */

struct vr_vq {
	volatile struct vr_desc *desc;
	volatile struct vr_avail *avail;
	volatile struct vr_used *used;
	unsigned int num;
	uint16_t used_cons;                     /* next used slot to consume */
	uint16_t desc_stack[BT_RPMSG_MAX_DESC]; /* free descriptor stack */
	uint32_t desc_sp;
	void *cookies[BT_RPMSG_MAX_DESC]; /* desc index -> buffer */
};

static void vr_vq_init(struct vr_vq *vq, uintptr_t addr, unsigned int num)
{
	vq->desc = (volatile struct vr_desc *)addr;
	vq->avail = (volatile struct vr_avail *)(addr + num * sizeof(struct vr_desc));
	vq->used = (volatile struct vr_used *)vr_align_up(addr + num * sizeof(struct vr_desc) + 4u +
							  2u * num + 2u);
	vq->num = num;
	vq->used_cons = 0;
	vq->desc_sp = 0;
	for (unsigned int i = 0; i < num; i++) {
		vq->desc_stack[i] = (uint16_t)i;
		vq->cookies[i] = NULL;
	}
	vq->desc_sp = num;
}

static uint16_t vr_desc_alloc(struct vr_vq *vq)
{
	if (vq->desc_sp == 0)
		return 0xFFFF;
	return vq->desc_stack[--vq->desc_sp];
}

static void vr_desc_free(struct vr_vq *vq, uint16_t idx)
{
	vq->cookies[idx] = NULL;
	vq->desc_stack[vq->desc_sp++] = idx;
}

/** Point @p desc_idx at @p buf and publish it on the avail ring. */
static void vr_avail_publish(struct vr_vq *vq, uint16_t desc_idx, void *buf, uint32_t len,
			     bool writable)
{
	volatile struct vr_desc *d = &vq->desc[desc_idx];

	d->addr = (uint64_t)(uintptr_t)buf;
	d->len = len;
	d->flags = writable ? VR_DESC_F_WRITE : 0;
	d->next = 0;
	vr_barrier();

	uint16_t slot = vq->avail->idx & (uint16_t)(vq->num - 1u);

	vq->avail->ring[slot] = desc_idx;
	vr_barrier();
	vq->avail->idx++;
}

/* ---- link state ----------------------------------------------------- */

struct bt_rpmsg {
	const struct device *ipc;
	uintptr_t shm_base;
	size_t shm_size;
	unsigned int buf_size;
	unsigned int num_desc;

	uintptr_t pool_base;
	struct vr_vq rx;
	struct vr_vq tx;

	void *tx_free[BT_RPMSG_MAX_DESC];
	uint32_t tx_free_cnt;

	uint32_t remote_addr;
	volatile bool bound;

	struct eas_mutex tx_lock; /* serializes the TX buffer path
				   * (host thread sends HCI, the rx
				   * thread sends the NS ack) */
	struct eas_sem rx_sem;

	struct eas_thread rx_thread;
	char rx_thread_stack[CONFIG_BT_RX_STACK_SIZE];
};

static struct bt_rpmsg rpm;

/* The host kicks its single mbox channel whatever vq was updated. */
static void kick_peer(void)
{
	mailbox_signal(rpm.ipc, BT_RPMSG_TX_CHANNEL);
}

/* ---- TX path (host -> network core) --------------------------------- */

/** Recycle buffers the peer returned through the TX vring used ring. */
static void tx_drain_used(void)
{
	while (rpm.tx.used->idx != rpm.tx.used_cons) {
		vr_barrier();

		uint16_t slot = rpm.tx.used_cons & (uint16_t)(rpm.tx.num - 1u);
		uint16_t desc_idx = (uint16_t)rpm.tx.used->ring[slot].id;

		rpm.tx.used_cons++;

		if (rpm.tx.cookies[desc_idx] != NULL && rpm.tx_free_cnt < rpm.num_desc)
			rpm.tx_free[rpm.tx_free_cnt++] = rpm.tx.cookies[desc_idx];
		vr_desc_free(&rpm.tx, desc_idx);
	}
}

/**
 * Acquire a TX buffer (recycling first, the free list second) and a
 * descriptor for it.  Returns the RPMsg header to fill, or NULL
 * when the link is congested.  Caller holds tx_lock.
 */
static struct rpmsg_hdr *tx_acquire(uint16_t *desc_idx)
{
	struct rpmsg_hdr *hdr;

	tx_drain_used();

	if (rpm.tx_free_cnt == 0)
		return NULL;
	hdr = rpm.tx_free[--rpm.tx_free_cnt];

	*desc_idx = vr_desc_alloc(&rpm.tx);
	if (*desc_idx == 0xFFFF) {
		rpm.tx_free[rpm.tx_free_cnt++] = hdr;
		return NULL;
	}

	return hdr;
}

/** Publish a filled buffer and kick the peer.  Caller holds tx_lock. */
static void tx_commit(struct rpmsg_hdr *hdr, uint16_t desc_idx)
{
	vr_avail_publish(&rpm.tx, desc_idx, hdr, rpm.buf_size, false);
	rpm.tx.cookies[desc_idx] = hdr;

	if (!(rpm.tx.used->flags & VR_USED_F_NO_NOTIFY))
		kick_peer();
}

/** Wait for the NS handshake to complete (bounded, milliseconds). */
static bool wait_bound(uint32_t timeout_ms)
{
	for (uint32_t t = 0; t < timeout_ms && !rpm.bound; t += 10u)
		eas_thread_sleep(10);
	return rpm.bound;
}

/**
 * Send @p len bytes of @p payload (HCI packet without the H4 type
 * byte) prefixed with the H4 @p type, or a zero-length message when
 * @p payload is NULL.  Bounded-retries through short link
 * congestion.
 */
static int tx_frame(const void *payload, uint16_t len, uint8_t type)
{
	struct rpmsg_hdr *hdr;
	uint16_t desc_idx;
	int rc = -ENOMEM;

	if (eas_mutex_lock(&rpm.tx_lock, EAS_MUTEX_WAIT_FOREVER) != 0)
		return -EIO;

	for (int tries = 0; tries < 50; tries++) {
		hdr = tx_acquire(&desc_idx);
		if (hdr != NULL) {
			hdr->src = BT_RPMSG_LOCAL_ADDR;
			hdr->dst = rpm.remote_addr;
			hdr->reserved = 0;
			hdr->len = payload == NULL ? 0u : (uint16_t)(len + 1u);
			hdr->flags = 0;
			if (payload != NULL) {
				*(uint8_t *)(hdr + 1) = type;
				memcpy((uint8_t *)(hdr + 1) + 1, payload, len);
			}
			tx_commit(hdr, desc_idx);
			rc = 0;
			break;
		}
		eas_thread_sleep(2);
	}

	eas_mutex_unlock(&rpm.tx_lock);
	return rc;
}

/* ---- RX path (network core -> host) --------------------------------- */

static void handle_ns_msg(struct rpmsg_hdr *hdr)
{
	struct rpmsg_ns_msg *ns = (struct rpmsg_ns_msg *)(hdr + 1);

	if (hdr->len != sizeof(*ns))
		return;

	if (ns->flags == RPMSG_NS_CREATE &&
	    strncmp(ns->name, BT_RCI_EPT_NAME, sizeof(ns->name)) == 0) {
		rpm.remote_addr = ns->addr;

		/* Bind acknowledgement: the zero-length message tells
		 * the remote its endpoint has a peer (hci_ipc treats
		 * len == 0 as bound). */
		if (tx_frame(NULL, 0, 0) == 0) {
			rpm.bound = true;
			printk("[bt] endpoint '%s' bound (addr 0x%02x)\n", BT_RCI_EPT_NAME,
			       (unsigned)rpm.remote_addr);
		}
	} else if (ns->flags == RPMSG_NS_DESTROY) {
		rpm.bound = false;
	}
}

static int evt_is_discardable(const uint8_t *evt, uint16_t len)
{
	/* [0] event code, [1] param len, [2] LE subevent. */
	if (len < 3 || evt[0] != BLE_HCI_EVCODE_LE_META || evt[1] < 1)
		return 0;
	return evt[2] == BLE_HCI_LE_SUBEV_ADV_RPT;
}

static void handle_hci_pkt(const uint8_t *data, uint16_t len)
{
	uint16_t plen = len - 1u;
	int rc;

	switch (data[0]) {
		case HCI_H4_EVT: {
			void *buf = ble_transport_alloc_evt(evt_is_discardable(data + 1, plen));

			if (buf == NULL)
				return;
			memcpy(buf, data + 1, plen);
			rc = ble_transport_to_hs_evt(buf);
			if (rc != 0)
				ble_transport_free(buf);
			break;
		}
		case HCI_H4_ACL: {
			struct os_mbuf *om = ble_transport_alloc_acl_from_ll();

			if (om == NULL)
				return;
			rc = os_mbuf_append(om, data + 1, plen);
			if (rc == 0) {
				rc = ble_transport_to_hs_acl(om);
				if (rc != 0)
					os_mbuf_free_chain(om);
			} else {
				os_mbuf_free_chain(om);
			}
			break;
		}
		case HCI_H4_ISO: {
			struct os_mbuf *om = ble_transport_alloc_iso_from_ll();

			if (om == NULL)
				return;
			rc = os_mbuf_append(om, data + 1, plen);
			if (rc == 0) {
				rc = ble_transport_to_hs_iso(om);
				if (rc != 0)
					os_mbuf_free_chain(om);
			} else {
				os_mbuf_free_chain(om);
			}
			break;
		}
		default:
			break;
	}
}

static void rx_process(void)
{
	bool reposted = false;

	while (rpm.rx.used->idx != rpm.rx.used_cons) {
		vr_barrier();

		uint16_t slot = rpm.rx.used_cons & (uint16_t)(rpm.rx.num - 1u);
		uint16_t desc_idx = (uint16_t)rpm.rx.used->ring[slot].id;
		struct rpmsg_hdr *hdr = rpm.rx.cookies[desc_idx];

		rpm.rx.used_cons++;

		if (hdr != NULL) {
			if (hdr->dst == RPMSG_NS_EPT_ADDR) {
				handle_ns_msg(hdr);
			} else if (hdr->dst == BT_RPMSG_LOCAL_ADDR && hdr->len > 0) {
				handle_hci_pkt((const uint8_t *)(hdr + 1), hdr->len);
			}
			/* Hand the buffer back and republish it. */
			vr_avail_publish(&rpm.rx, desc_idx, hdr, rpm.buf_size, true);
			reposted = true;
		} else {
			vr_desc_free(&rpm.rx, desc_idx);
		}
	}

	if (reposted && !(rpm.rx.used->flags & VR_USED_F_NO_NOTIFY))
		kick_peer();
}

static void ipc_rx_callback(const struct device *dev, unsigned int channel, void *user_data)
{
	(void)dev;
	(void)channel;
	(void)user_data;

	eas_sem_give(&rpm.rx_sem);
}

static void rx_thread_entry(void *arg)
{
	(void)arg;

	for (;;) {
		if (eas_sem_take(&rpm.rx_sem, EAS_SEM_WAIT_FOREVER) != 0)
			continue;
		rx_process();
	}
}

/* ---- NimBLE transport API (LL side, host-only build) ---------------- */

int ble_transport_to_ll_cmd_impl(void *buf)
{
	uint8_t *cmd = buf;
	uint16_t len = (uint16_t)(3u + cmd[2]);
	int rc;

	/* The peer may still be announcing; give the handshake a
	 * moment rather than fail the host's first sync attempt. */
	wait_bound(2000);

	rc = tx_frame(cmd, len, HCI_H4_CMD);
	ble_transport_free(buf);

	return rc == 0 ? 0 : BLE_ERR_MEM_CAPACITY;
}

int ble_transport_to_ll_acl_impl(struct os_mbuf *om)
{
	uint16_t len = 4u + get_le16(&om->om_data[2]);
	uint8_t staging[251 + 4];
	int rc;

	wait_bound(2000);

	/* The rpmsg payload must be contiguous while HCI ACL
	 * packets can span mbufs. */
	if (len > sizeof(staging))
		len = sizeof(staging);
	os_mbuf_copydata(om, 0, len, staging);

	rc = tx_frame(staging, len, HCI_H4_ACL);
	os_mbuf_free_chain(om);

	return rc == 0 ? 0 : BLE_ERR_MEM_CAPACITY;
}

int ble_transport_to_ll_iso_impl(struct os_mbuf *om)
{
	uint16_t len = 4u + BLE_HCI_ISO_LENGTH(get_le16(&om->om_data[2]));
	uint8_t staging[251 + 4];
	int rc;

	wait_bound(2000);

	if (len > sizeof(staging))
		len = sizeof(staging);
	os_mbuf_copydata(om, 0, len, staging);

	rc = tx_frame(staging, len, HCI_H4_ISO);
	os_mbuf_free_chain(om);

	return rc == 0 ? 0 : BLE_ERR_MEM_CAPACITY;
}

/* ---- bring-up ------------------------------------------------------- */

void ble_transport_ll_init(void)
{
	uintptr_t rx_vq_addr, tx_vq_addr;

	rpm.ipc = DT_ALIAS_IPC0;
	rpm.shm_base = CONFIG_BT_HCI_IPC_SHM_BASE;
	rpm.shm_size = CONFIG_BT_HCI_IPC_SHM_SIZE;
	rpm.buf_size = BT_RPMSG_BUF_SIZE;

	rpm.num_desc = vr_optimal_num_desc(rpm.shm_size, rpm.buf_size);
	assert(rpm.num_desc >= 2u && rpm.num_desc <= BT_RPMSG_MAX_DESC);

	/* The layout formula both cores compute (Zephyr's
	 * vr_shm_configure). */
	rpm.pool_base = vr_align_up(rpm.shm_base + STATUS_SIZE);
	rx_vq_addr = rpm.pool_base + VRING_COUNT * vr_align_up(rpm.buf_size * rpm.num_desc);
	tx_vq_addr = vr_align_up(rx_vq_addr + vr_vring_size(rpm.num_desc));
	assert(tx_vq_addr + vr_vring_size(rpm.num_desc) <= rpm.shm_base + rpm.shm_size);

	/* Clear the status word first of all: after a warm reset it
	 * still says DRIVER_OK from the previous session, and the
	 * peer would come up on top of the stale vrings below. */
	sys_write8(rpm.shm_base, 0);

	/* The driver role zeroes both vrings before first use
	 * (open-amp's virtio_create_virtqueues does this for
	 * Zephyr). */
	memset((void *)rx_vq_addr, 0, vr_vring_size(rpm.num_desc));
	memset((void *)tx_vq_addr, 0, vr_vring_size(rpm.num_desc));

	/* Bind the queues by ROLE.  Zephyr's ipc_static_vrings vq_setup
	 * places vrings_info[0] at tx_addr and vrings_info[1] at
	 * rx_addr; open-amp's role mapping then makes the ring at
	 * TX_ADDR the HOST's receive queue (rvq: the host posts empty
	 * buffers there for the peer to fill) and the ring at RX_ADDR
	 * the HOST's send queue (svq: the host publishes outgoing
	 * messages there for the peer to consume). */
	vr_vq_init(&rpm.rx, tx_vq_addr, rpm.num_desc);
	vr_vq_init(&rpm.tx, rx_vq_addr, rpm.num_desc);

	/* Pool halves: RX buffers are posted for the peer to fill;
	 * TX buffers start on the free list. */
	for (unsigned int i = 0; i < rpm.num_desc; i++) {
		void *rx_buf = (void *)(rpm.pool_base + i * rpm.buf_size);
		uint16_t desc_idx = vr_desc_alloc(&rpm.rx);

		rpm.rx.cookies[desc_idx] = rx_buf;
		vr_avail_publish(&rpm.rx, desc_idx, rx_buf, rpm.buf_size, true);
	}
	for (unsigned int i = 0; i < rpm.num_desc; i++)
		rpm.tx_free[i] = (void *)(rpm.pool_base + (rpm.num_desc + i) * rpm.buf_size);
	rpm.tx_free_cnt = rpm.num_desc;

	eas_sem_init(&rpm.rx_sem, 0, 0xFFFF);
	eas_mutex_init(&rpm.tx_lock);

	eas_thread_create(&rpm.rx_thread, "bt_rx", CONFIG_BT_RX_PRIORITY, rpm.rx_thread_stack,
			  sizeof(rpm.rx_thread_stack), rx_thread_entry, NULL);

	mailbox_subscribe(rpm.ipc, BT_RPMSG_RX_CHANNEL, ipc_rx_callback, NULL);

	/* The shared memory is clean and fully set up: release the
	 * network core from force-off now, so it boots straight into
	 * a consistent link instead of racing stale vrings. */
	printk("[bt] network core released\n");
	mailbox_release_peer(rpm.ipc);

	/* Last: publish DRIVER_OK; the peer's rpmsg_virtio busy-wait
	 * releases and the name-service announcement starts flowing. */
	vr_barrier();
	sys_write8(rpm.shm_base, VIRTIO_CONFIG_STATUS_DRIVER_OK);
}
