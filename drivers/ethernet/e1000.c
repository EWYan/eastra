/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Intel e1000 (82540EM) Ethernet driver for the QEMU virt machine
 *
 * Ported from little-os's xv6-derived e1000 driver, reworked for the
 * eastra net stack (net_dev / net_if model) and device framework.
 *
 * Differences from the original:
 *   - Registers as a @c struct net_dev instead of littleIP's netif;
 *     RX frames are handed to @c net_input() via the stack's net
 *     thread instead of littleIP's event queue.
 *   - PCI enumeration is done inline (no PCI subsystem yet): scan bus
 *     0 of the QEMU virt ECAM window for 8086:100e, enable bus
 *     master + memory access, and program BAR0.
 *   - TX buffers are copied into bounce buffers so the stack keeps
 *     ownership of its nbufs and the DMA ring only references
 *     driver-owned memory.
 *   - RX buffers are allocated with @c nbuf_alloc() and recycled; the
 *     net thread frees the delivered nbuf after processing.
 *
 * The driver exposes e1000_init() for hardware bring-up (called from
 * board init with the net stack) and e1000_irq_register() for wiring
 * its ISR into the kernel IRQ table once PLIC is up, mirroring the
 * uart_16550 driver's split.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/config.h>
#include <eas/device.h>
#include <eas/irq.h>
#include <eas/mm.h>
#include <eas/sys/printk.h>
#include <sys_io.h>

#include <eas/net/err.h>
#include <eas/net/net.h>
#include <eas/net/net_dev.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>

#include <eas/drivers/e1000.h>

/* ---------------- e1000 hardware definitions ------------------------ */
/* Registers, from the Intel 82540EP/EM manual.  Indices are in 32-bit
 * words (register byte offset / 4). */

#define E1000_CTL       (0x00000 / 4) /* Device Control - RW          */
#define E1000_ICR       (0x000C0 / 4) /* Interrupt Cause Read - R     */
#define E1000_IMS       (0x000D0 / 4) /* Interrupt Mask Set - RW      */
#define E1000_RCTL      (0x00100 / 4) /* RX Control - RW              */
#define E1000_TCTL      (0x00400 / 4) /* TX Control - RW              */
#define E1000_TIPG      (0x00410 / 4) /* TX Inter-packet gap - RW     */
#define E1000_RDBAL     (0x02800 / 4) /* RX Descriptor Base Low - RW  */
#define E1000_RDLEN     (0x02808 / 4) /* RX Descriptor Length - RW    */
#define E1000_RDH       (0x02810 / 4) /* RX Descriptor Head - RW      */
#define E1000_RDT       (0x02818 / 4) /* RX Descriptor Tail - RW      */
#define E1000_RDTR      (0x02820 / 4) /* RX Delay Timer               */
#define E1000_RADV      (0x0282C / 4) /* RX Int Absolute Delay Timer  */
#define E1000_TDBAL     (0x03800 / 4) /* TX Descriptor Base Low - RW  */
#define E1000_TDLEN     (0x03808 / 4) /* TX Descriptor Length - RW    */
#define E1000_TDH       (0x03810 / 4) /* TX Descriptor Head - RW      */
#define E1000_TDT       (0x03818 / 4) /* TX Descriptor Tail - RW      */
#define E1000_MTA       (0x05200 / 4) /* Multicast Table Array - RW   */
#define E1000_RA        (0x05400 / 4) /* Receive Address - RW Array   */

/* Device Control */
#define E1000_CTL_SLU   0x00000040u /* set link up          */
#define E1000_CTL_RST   0x00400000u /* full reset           */

/* Transmit Control */
#define E1000_TCTL_EN   0x00000002u /* enable tx                */
#define E1000_TCTL_PSP  0x00000008u /* pad short packets        */
#define E1000_TCTL_CT_SHIFT   4     /* collision threshold      */
#define E1000_TCTL_COLD_SHIFT 12    /* collision distance       */

/* Receive Control */
#define E1000_RCTL_EN        0x00000002u /* enable receiver     */
#define E1000_RCTL_BAM       0x00008000u /* broadcast enable    */
#define E1000_RCTL_SECRC     0x04000000u /* strip Ethernet CRC  */

/* Interrupt Cause / Mask: RXDW - Receiver Descriptor Write Back. */
#define E1000_IRQ_RXDW       (1u << 7)

/* Transmit Descriptor (legacy) [E1000 3.3.3] */
struct e1000_tx_desc {
    uint64_t addr;    /* DMA address of the buffer            */
    uint16_t length;  /* bytes to transmit                    */
    uint8_t cso;      /* checksum offset                      */
    uint8_t cmd;      /* command bits                         */
    uint8_t status;   /* status bits                          */
    uint8_t css;      /* checksum start                       */
    uint16_t special; /* offload fields                       */
};

/* Receive Descriptor [E1000 3.2.3] */
struct e1000_rx_desc {
    uint64_t addr;    /* DMA address of the buffer            */
    uint16_t length;  /* bytes DMAed in                       */
    uint16_t csum;    /* packet checksum                      */
    uint8_t status;   /* status bits                          */
    uint8_t errors;   /* error bits                           */
    uint16_t special; /* offload fields                       */
};

#define E1000_TXD_CMD_EOP 0x01u /* End of Packet       */
#define E1000_TXD_STAT_DD 0x01u /* Descriptor Done     */
#define E1000_RXD_STAT_DD 0x01u /* Descriptor Done     */
#define E1000_RXD_STAT_EOP 0x02u /* End of Packet      */

/* ---------------- driver configuration ------------------------------ */

/** Ring sizes; 128-byte aligned as the e1000 requires. */
#define TX_RING_SIZE 16u
#define RX_RING_SIZE 16u

/** RX buffer size (also the RCTL buffer-size encoding). */
#define E1000_RX_BUF_SIZE 2048u

/** QEMU's e1000 MAC (52:54:00:12:34:56); RAL/RAH programming below. */
static const uint8_t e1000_mac[NET_DEV_MAC_LEN] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};

/* ---------------- per-instance state -------------------------------- */

/**
 * Driver-private runtime state, hung off net_dev->state (the single
 * static instance doubles as the struct device "data" slot).
 */
struct e1000_data {
    volatile uint32_t *regs;          /* MMIO register window        */
    struct e1000_tx_desc tx_ring[TX_RING_SIZE] __attribute__((aligned(16)));
    struct e1000_rx_desc rx_ring[RX_RING_SIZE] __attribute__((aligned(16)));
    struct nbuf *rx_nbufs[RX_RING_SIZE];
    uint8_t tx_bounce[TX_RING_SIZE][E1000_RX_BUF_SIZE] __attribute__((aligned(16)));
    struct net_dev *ndev;
};

static struct e1000_data e1000_data;
static struct net_dev e1000_ndev;

/* ---------------- MMIO helpers --------------------------------------- */

static inline uint32_t e1000_rd(struct e1000_data *d, unsigned int reg)
{
    return sys_read32((uintptr_t)&d->regs[reg]);
}

static inline void e1000_wr(struct e1000_data *d, unsigned int reg, uint32_t v)
{
    sys_write32((uintptr_t)&d->regs[reg], v);
}

/* ---------------- PCI enumeration (inline, QEMU virt) ---------------- */

/*
 * QEMU virt places the PCIe ECAM window at CONFIG_E1000_ECAM_BASE.
 * There is no PCI subsystem yet, so probe inline: scan device 0..31 of
 * bus 0 for the e1000's 8086:100e ID, then program BAR0 with the MMIO
 * address from Kconfig and enable the device.
 */

#define PCI_REG_VENDOR_ID 0x0
#define PCI_REG_COMMAND   0x1
#define PCI_REG_BAR0      0x4

#define PCI_CMD_MEM_ENABLE  0x2u
#define PCI_CMD_BUS_MASTER  0x4u

#define E1000_PCI_VENDOR_DEVICE 0x100e8086u

/** Returns the e1000 MMIO base, or 0 if the device was not found. */
static uintptr_t e1000_pci_probe(void)
{
    volatile uint32_t *ecam = (volatile uint32_t *)CONFIG_E1000_ECAM_BASE;
    uintptr_t mmio = CONFIG_E1000_MMIO_BASE;

    for (unsigned int dev = 0; dev < 32; dev++) {
        /* Config word 0 (bus,dev,func 0): [31:16] device, [15:0] vendor. */
        uint32_t off = (dev << 11);
        uint32_t id  = ecam[off + PCI_REG_VENDOR_ID];
        if (id != E1000_PCI_VENDOR_DEVICE)
            continue;

        /* Command register (word 1): I/O + memory + bus master. */
        ecam[off + PCI_REG_COMMAND] = PCI_CMD_MEM_ENABLE | PCI_CMD_BUS_MASTER;

        /* Program BAR0 (word 4) with our MMIO address. */
        ecam[off + PCI_REG_BAR0] = (uint32_t)mmio;
        return mmio;
    }
    return 0;
}

/* ---------------- RX ring management --------------------------------- */

/**
 * Re-arm descriptor @p i with a fresh nbuf.  The nbuf's data area is
 * sized for a full frame with the headroom the stack needs to push
 * headers later.
 */
static int e1000_rx_refill(struct e1000_data *d, unsigned int i)
{
    struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, E1000_RX_BUF_SIZE);
    if (nb == NULL)
        return -ENOMEM;

    d->rx_nbufs[i]       = nb;
    d->rx_ring[i].addr   = (uint64_t)(uintptr_t)nb->payload;
    d->rx_ring[i].status = 0;
    return 0;
}

/* ---------------- net_dev driver ops ---------------------------------- */

/** Driver init callback: probe PCI, reset, and set up both rings. */
static net_err_t e1000_dev_init(struct net_dev *ndev)
{
    struct e1000_data *d = ndev->state;
    uintptr_t mmio;

    mmio = e1000_pci_probe();
    if (mmio == 0) {
        printk("e1000: PCI device 8086:100e not found\n");
        return NET_ERR_IF;
    }
    d->regs = (volatile uint32_t *)mmio;

    /* Reset the device, interrupts masked. */
    e1000_wr(d, E1000_IMS, 0);
    e1000_wr(d, E1000_CTL, e1000_rd(d, E1000_CTL) | E1000_CTL_RST);
    e1000_wr(d, E1000_IMS, 0);

    memset(d->tx_ring, 0, sizeof(d->tx_ring));
    for (unsigned int i = 0; i < TX_RING_SIZE; i++)
        d->tx_ring[i].status = E1000_TXD_STAT_DD;

    memset(d->rx_ring, 0, sizeof(d->rx_ring));
    for (unsigned int i = 0; i < RX_RING_SIZE; i++) {
        if (e1000_rx_refill(d, i) != 0) {
            printk("e1000: RX buffer alloc failed\n");
            return NET_ERR_MEM;
        }
    }

    /* [E1000 14.5] Transmit initialization. */
    e1000_wr(d, E1000_TDBAL, (uint32_t)(uintptr_t)d->tx_ring);
    e1000_wr(d, E1000_TDLEN, sizeof(d->tx_ring));
    e1000_wr(d, E1000_TDH, 0);
    e1000_wr(d, E1000_TDT, 0);
    e1000_wr(d, E1000_TCTL, E1000_TCTL_EN | E1000_TCTL_PSP |
                                (0x10u << E1000_TCTL_CT_SHIFT) |
                                (0x40u << E1000_TCTL_COLD_SHIFT));
    e1000_wr(d, E1000_TIPG, 10u | (8u << 10) | (6u << 20));

    /* [E1000 14.4] Receive initialization. */
    e1000_wr(d, E1000_RDBAL, (uint32_t)(uintptr_t)d->rx_ring);
    e1000_wr(d, E1000_RDLEN, sizeof(d->rx_ring));
    e1000_wr(d, E1000_RDH, 0);
    e1000_wr(d, E1000_RDT, RX_RING_SIZE - 1);
    e1000_wr(d, E1000_RCTL, E1000_RCTL_EN | E1000_RCTL_BAM | E1000_RCTL_SECRC);

    /* Program the unicast MAC filter (RAL/RAH), AVEN bit set. */
    e1000_wr(d, E1000_RA, (uint32_t)e1000_mac[0] | ((uint32_t)e1000_mac[1] << 8) |
                              ((uint32_t)e1000_mac[2] << 16) | ((uint32_t)e1000_mac[3] << 24));
    e1000_wr(d, E1000_RA + 1, (uint32_t)e1000_mac[4] | ((uint32_t)e1000_mac[5] << 8) |
                                  (1u << 31));

    /* Zero the multicast table array. */
    for (unsigned int i = 0; i < 4096 / 32; i++)
        e1000_wr(d, E1000_MTA + i, 0);

    /* Interrupt after every received packet (no delay timers). */
    e1000_wr(d, E1000_RDTR, 0);
    e1000_wr(d, E1000_RADV, 0);

    /* Fill in the net_dev fields net_dev_add() expects from us. */
    memcpy(ndev->hwaddr, e1000_mac, NET_DEV_MAC_LEN);
    ndev->mtu   = 1500;
    ndev->flags = NET_DEV_FLAG_ETHERNET | NET_DEV_FLAG_ETHARP |
                  NET_DEV_FLAG_BROADCAST | NET_DEV_FLAG_LINK_UP;
    return NET_ERR_OK;
}

/** Link output: enqueue one frame on the TX ring (bounce-buffered). */
static net_err_t e1000_linkoutput(struct net_dev *ndev, struct nbuf *nb)
{
    struct e1000_data *d = ndev->state;
    uint32_t tail = e1000_rd(d, E1000_TDT);
    uint32_t next = (tail + 1) % TX_RING_SIZE;

    if (nb == NULL || nb->len > E1000_RX_BUF_SIZE)
        return NET_ERR_BUF;

    /* The previous transmit on this slot must have completed. */
    if (!(d->tx_ring[tail].status & E1000_TXD_STAT_DD) || next == e1000_rd(d, E1000_TDH))
        return NET_ERR_IF;

    memcpy(d->tx_bounce[tail], nb->payload, nb->len);

    d->tx_ring[tail].addr   = (uint64_t)(uintptr_t)d->tx_bounce[tail];
    d->tx_ring[tail].length = nb->len;
    d->tx_ring[tail].cmd    = E1000_TXD_CMD_EOP;
    d->tx_ring[tail].status = 0;

    e1000_wr(d, E1000_TDT, next);

    nbuf_free(nb);
    return NET_ERR_OK;
}

/* ---------------- RX processing --------------------------------------- */

/**
 * Harvest completed RX descriptors and hand each frame to the stack
 * (net_input posts to the net thread; safe from ISR context).
 */
static void e1000_recv(struct e1000_data *d)
{
    unsigned int i = (e1000_rd(d, E1000_RDT) + 1) % RX_RING_SIZE;

    while (d->rx_ring[i].status & E1000_RXD_STAT_DD) {
        struct nbuf *nb = d->rx_nbufs[i];
        uint16_t len    = d->rx_ring[i].length;

        if (nb != NULL && len > 0 && nbuf_put(nb, len) != NULL)
            net_input(net_if_get_by_dev(d->ndev), nb);
        else
            nbuf_free(nb);

        /* Refill; if the heap is exhausted the slot is simply skipped
         * (its descriptor keeps DD set and gets retried next IRQ). */
        if (e1000_rx_refill(d, i) != 0)
            break;

        i = (i + 1) % RX_RING_SIZE;
    }

    e1000_wr(d, E1000_RDT, (i + RX_RING_SIZE - 1) % RX_RING_SIZE);
}

/* ---------------- IRQ -------------------------------------------------- */

static void e1000_irq_entry(int irq, void *arg)
{
    struct e1000_data *d = arg;

    (void)irq;
    if (d == NULL)
        return;

    /* Ack all causes (ICR is write-1-to-clear); without this the
     * e1000 won't raise further interrupts. */
    e1000_wr(d, E1000_ICR, 0xffffffffu);

    e1000_recv(d);
}

/* ---------------- public entry points ---------------------------------- */

/**
 * Bring up the e1000 and register it with the net stack.  Returns the
 * net_dev handle on success, NULL on failure (device absent, RX
 * buffer starvation, ...).
 */
struct net_dev *e1000_init(void)
{
    memset(&e1000_data, 0, sizeof(e1000_data));
    e1000_data.ndev = &e1000_ndev;

    struct net_dev *ndev = net_dev_add(&e1000_ndev, &e1000_data, e1000_dev_init, NULL);
    if (ndev == NULL)
        return NULL;

    ndev->linkoutput = e1000_linkoutput;
    printk("e1000: net device up (mmio %p)\n", e1000_data.regs);
    return ndev;
}

void e1000_irq_register(struct net_dev *ndev)
{
    if (ndev == NULL)
        return;

    /* Register + enable in one call: the handler is in place before
     * the PLIC line is unmasked. */
    eas_irq_connect(CONFIG_E1000_IRQ, 1, e1000_irq_entry, ndev->state);

    /* Unmask RX interrupts only after the handler is in place. */
    struct e1000_data *d = ndev->state;
    e1000_wr(d, E1000_IMS, E1000_IRQ_RXDW);
}
