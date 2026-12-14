#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "virtio.h"

// VirtIO-MMIO Sound Device (Device ID 25) at VIRTIO1 (0x10002000)
#define SR(r) ((volatile uint32 *)(VIRTIO1 + (r)))

#define VIRTIO_ID_SOUND 25

// VirtIO Sound queues (Spec 5.14.2)
#define SND_Q_CONTROL 0
#define SND_Q_EVENT   1
#define SND_Q_TX      2

// VirtIO Sound control request codes (Spec 5.14.6)
#define VIRTIO_SND_R_PCM_SET_PARAMS 0x0101
#define VIRTIO_SND_R_PCM_PREPARE    0x0102
#define VIRTIO_SND_R_PCM_RELEASE    0x0103
#define VIRTIO_SND_R_PCM_START      0x0104
#define VIRTIO_SND_R_PCM_STOP       0x0105

#define VIRTIO_SND_S_OK 0x8000

// PCM format & rate constants (Spec 5.14.6.8)
#define VIRTIO_SND_PCM_FMT_S16    5 // Signed 16-bit little-endian
#define VIRTIO_SND_PCM_RATE_22050 4 // 22050 Hz

#define SND_QNUM    16
#define TX_SLOTS    4
#define TX_BUF_SIZE 2048 // 512 stereo S16 frames (~23ms @ 22050Hz)

struct snd_vq_avail {
  uint16 flags;
  uint16 idx;
  uint16 ring[SND_QNUM];
  uint16 unused;
};

struct snd_vq_used {
  uint16 flags;
  uint16 idx;
  struct virtq_used_elem ring[SND_QNUM];
};

struct snd_vq {
  struct virtq_desc *desc;
  struct snd_vq_avail *avail;
  struct snd_vq_used *used;
  uint16 used_idx;
};

struct virtio_snd_hdr {
  uint32 code;
} __attribute__((packed));

struct virtio_snd_pcm_hdr {
  uint32 code;
  uint32 stream_id;
} __attribute__((packed));

struct virtio_snd_pcm_set_params {
  uint32 code;
  uint32 stream_id;
  uint32 buffer_bytes;
  uint32 period_bytes;
  uint32 features;
  uint8 channels;
  uint8 format;
  uint8 rate;
  uint8 padding;
} __attribute__((packed));

struct virtio_snd_pcm_xfer {
  uint32 stream_id;
} __attribute__((packed));

struct virtio_snd_pcm_status {
  uint32 status;
  uint32 latency_bytes;
} __attribute__((packed));

static struct {
  struct spinlock lock;
  int ready;
  struct snd_vq ctrlq;
  struct snd_vq eventq;
  struct snd_vq txq;

  // Pre-allocated TX slot buffers (4 slots x 3 chained descriptors = 12 < 16)
  struct virtio_snd_pcm_xfer tx_hdr[TX_SLOTS];
  uint8 tx_pcm[TX_SLOTS][TX_BUF_SIZE] __attribute__((aligned(16)));
  struct virtio_snd_pcm_status tx_stat[TX_SLOTS];
  int tx_busy[TX_SLOTS];
} vsnd;

static int
snd_init_queue(int qidx, struct snd_vq *vq)
{
  *SR(VIRTIO_MMIO_QUEUE_SEL) = qidx;
  if (*SR(VIRTIO_MMIO_QUEUE_READY))
    return -1;

  uint32 max = *SR(VIRTIO_MMIO_QUEUE_NUM_MAX);
  if (max < SND_QNUM)
    return -1;

  vq->desc = (struct virtq_desc *)kalloc();
  vq->avail = (struct snd_vq_avail *)kalloc();
  vq->used = (struct snd_vq_used *)kalloc();
  if (!vq->desc || !vq->avail || !vq->used)
    return -1;

  memset(vq->desc, 0, PGSIZE);
  memset(vq->avail, 0, PGSIZE);
  memset(vq->used, 0, PGSIZE);
  vq->used_idx = 0;

  *SR(VIRTIO_MMIO_QUEUE_NUM) = SND_QNUM;
  *SR(VIRTIO_MMIO_QUEUE_DESC_LOW) = (uint64)vq->desc;
  *SR(VIRTIO_MMIO_QUEUE_DESC_HIGH) = (uint64)vq->desc >> 32;
  *SR(VIRTIO_MMIO_DRIVER_DESC_LOW) = (uint64)vq->avail;
  *SR(VIRTIO_MMIO_DRIVER_DESC_HIGH) = (uint64)vq->avail >> 32;
  *SR(VIRTIO_MMIO_DEVICE_DESC_LOW) = (uint64)vq->used;
  *SR(VIRTIO_MMIO_DEVICE_DESC_HIGH) = (uint64)vq->used >> 32;
  *SR(VIRTIO_MMIO_QUEUE_READY) = 1;
  return 0;
}

static int
snd_ctrl_cmd(void *req, uint32 req_len)
{
  static struct virtio_snd_hdr resp;
  resp.code = 0;

  struct snd_vq *q = &vsnd.ctrlq;
  q->desc[0].addr = (uint64)req;
  q->desc[0].len = req_len;
  q->desc[0].flags = VRING_DESC_F_NEXT;
  q->desc[0].next = 1;

  q->desc[1].addr = (uint64)&resp;
  q->desc[1].len = sizeof(resp);
  q->desc[1].flags = VRING_DESC_F_WRITE;
  q->desc[1].next = 0;

  q->avail->ring[q->avail->idx % SND_QNUM] = 0;
  __sync_synchronize();
  q->avail->idx++;
  __sync_synchronize();

  *SR(VIRTIO_MMIO_QUEUE_NOTIFY) = SND_Q_CONTROL;

  // Poll for completion during init
  for (int i = 0; i < 50000000; i++) {
    __sync_synchronize();
    if (q->used->idx != q->used_idx) {
      q->used_idx++;
      *SR(VIRTIO_MMIO_INTERRUPT_ACK) = *SR(VIRTIO_MMIO_INTERRUPT_STATUS) & 0x3;
      return (resp.code == VIRTIO_SND_S_OK) ? 0 : -1;
    }
  }
  return -1;
}

void
virtio_snd_init(void)
{
  initlock(&vsnd.lock, "virtio_snd");
  vsnd.ready = 0;

  // Probe VIRTIO1 for VirtIO Sound (Device ID 25)
  if (*SR(VIRTIO_MMIO_MAGIC_VALUE) != 0x74726976 ||
      *SR(VIRTIO_MMIO_VERSION) != 2 ||
      *SR(VIRTIO_MMIO_DEVICE_ID) != VIRTIO_ID_SOUND ||
      *SR(VIRTIO_MMIO_VENDOR_ID) != 0x554d4551) {
    return;
  }

  uint32 status = 0;
  *SR(VIRTIO_MMIO_STATUS) = status;

  status |= VIRTIO_CONFIG_S_ACKNOWLEDGE;
  *SR(VIRTIO_MMIO_STATUS) = status;

  status |= VIRTIO_CONFIG_S_DRIVER;
  *SR(VIRTIO_MMIO_STATUS) = status;

  *SR(VIRTIO_MMIO_DRIVER_FEATURES) = 0;

  status |= VIRTIO_CONFIG_S_FEATURES_OK;
  *SR(VIRTIO_MMIO_STATUS) = status;
  if (!(*SR(VIRTIO_MMIO_STATUS) & VIRTIO_CONFIG_S_FEATURES_OK))
    return;

  if (snd_init_queue(SND_Q_CONTROL, &vsnd.ctrlq) < 0)
    return;
  if (snd_init_queue(SND_Q_EVENT, &vsnd.eventq) < 0)
    return;
  if (snd_init_queue(SND_Q_TX, &vsnd.txq) < 0)
    return;

  status |= VIRTIO_CONFIG_S_DRIVER_OK;
  *SR(VIRTIO_MMIO_STATUS) = status;

  // Configure playback stream 0: 22050Hz stereo signed 16-bit PCM
  static struct virtio_snd_pcm_set_params params;
  params.code = VIRTIO_SND_R_PCM_SET_PARAMS;
  params.stream_id = 0;
  params.buffer_bytes = TX_BUF_SIZE * TX_SLOTS;
  params.period_bytes = TX_BUF_SIZE;
  params.features = 0;
  params.channels = 2;
  params.format = VIRTIO_SND_PCM_FMT_S16;
  params.rate = VIRTIO_SND_PCM_RATE_22050;
  params.padding = 0;

  if (snd_ctrl_cmd(&params, sizeof(params)) < 0) {
    printk("virtio-snd: SET_PARAMS failed\n");
    return;
  }

  static struct virtio_snd_pcm_hdr hdr;
  hdr.code = VIRTIO_SND_R_PCM_PREPARE;
  hdr.stream_id = 0;
  if (snd_ctrl_cmd(&hdr, sizeof(hdr)) < 0) {
    printk("virtio-snd: PREPARE failed\n");
    return;
  }

  hdr.code = VIRTIO_SND_R_PCM_START;
  hdr.stream_id = 0;
  if (snd_ctrl_cmd(&hdr, sizeof(hdr)) < 0) {
    printk("virtio-snd: START failed\n");
    return;
  }

  for (int i = 0; i < TX_SLOTS; i++) {
    vsnd.tx_busy[i] = 0;
    vsnd.tx_hdr[i].stream_id = 0;
  }

  vsnd.ready = 1;
  printk("virtio-snd: 22050Hz stereo S16 PCM audio stream ready!\n");
}

// Reclaim completed TX audio slots (caller must hold vsnd.lock)
static void
snd_reclaim_locked(void)
{
  struct snd_vq *q = &vsnd.txq;
  __sync_synchronize();
  while (q->used_idx != q->used->idx) {
    uint32 head = q->used->ring[q->used_idx % SND_QNUM].id;
    int slot = (int)(head / 3);
    if (slot >= 0 && slot < TX_SLOTS)
      vsnd.tx_busy[slot] = 0;
    q->used_idx++;
  }
  uint32 isr = *SR(VIRTIO_MMIO_INTERRUPT_STATUS);
  if (isr)
    *SR(VIRTIO_MMIO_INTERRUPT_ACK) = isr & 0x3;
}

// Submit up to TX_BUF_SIZE bytes of stereo S16 PCM audio (non-blocking).
// Returns bytes queued, 0 if queue is full, or -1 if audio device not attached.
int
virtio_snd_write(uint64 uaddr, int len)
{
  if (!vsnd.ready)
    return -1;
  if (len <= 0)
    return 0;
  if (len > TX_BUF_SIZE)
    len = TX_BUF_SIZE;

  struct proc *p = myproc();
  acquire(&vsnd.lock);
  snd_reclaim_locked();

  int slot = -1;
  for (int i = 0; i < TX_SLOTS; i++) {
    if (!vsnd.tx_busy[i]) {
      slot = i;
      vsnd.tx_busy[i] = 1;
      break;
    }
  }
  release(&vsnd.lock);

  if (slot < 0)
    return 0; // All slots currently playing; caller can skip/retry next tick

  if (copyin(p->pagetable, p->sz, (char *)vsnd.tx_pcm[slot], uaddr, len) < 0) {
    acquire(&vsnd.lock);
    vsnd.tx_busy[slot] = 0;
    release(&vsnd.lock);
    return -1;
  }

  acquire(&vsnd.lock);
  struct snd_vq *q = &vsnd.txq;
  int d0 = slot * 3;
  int d1 = d0 + 1;
  int d2 = d0 + 2;

  vsnd.tx_hdr[slot].stream_id = 0;
  vsnd.tx_stat[slot].status = 0;
  vsnd.tx_stat[slot].latency_bytes = 0;

  q->desc[d0].addr = (uint64)&vsnd.tx_hdr[slot];
  q->desc[d0].len = sizeof(struct virtio_snd_pcm_xfer);
  q->desc[d0].flags = VRING_DESC_F_NEXT;
  q->desc[d0].next = d1;

  q->desc[d1].addr = (uint64)vsnd.tx_pcm[slot];
  q->desc[d1].len = (uint32)len;
  q->desc[d1].flags = VRING_DESC_F_NEXT;
  q->desc[d1].next = d2;

  q->desc[d2].addr = (uint64)&vsnd.tx_stat[slot];
  q->desc[d2].len = sizeof(struct virtio_snd_pcm_status);
  q->desc[d2].flags = VRING_DESC_F_WRITE;
  q->desc[d2].next = 0;

  q->avail->ring[q->avail->idx % SND_QNUM] = (uint16)d0;
  __sync_synchronize();
  q->avail->idx++;
  __sync_synchronize();

  *SR(VIRTIO_MMIO_QUEUE_NOTIFY) = SND_Q_TX;
  release(&vsnd.lock);
  return len;
}
