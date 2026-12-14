#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

// QEMU fw_cfg MMIO registers on RISC-V virt machine (0x10100000)
#define FW_CFG_DMA_ADDR ((volatile uint64 *)(FW_CFG + 0x10))

#define FW_CFG_SIGNATURE 0x0000
#define FW_CFG_FILE_DIR  0x0019

#define FW_CFG_DMA_CTL_ERROR  0x01
#define FW_CFG_DMA_CTL_READ   0x02
#define FW_CFG_DMA_CTL_SKIP   0x04
#define FW_CFG_DMA_CTL_SELECT 0x08
#define FW_CFG_DMA_CTL_WRITE  0x10

// DRM_FORMAT_XRGB8888 = fourcc('X','R','2','4')
#define DRM_FORMAT_XRGB8888 0x34325258u

#define FB_SRC_W 320
#define FB_SRC_H 200
#define FB_W     640
#define FB_H     400

struct fw_cfg_dma_access {
  uint32 control;
  uint32 length;
  uint64 address;
} __attribute__((packed));

struct fw_cfg_file {
  uint32 size;
  uint16 select;
  uint16 reserved;
  char name[56];
} __attribute__((packed));

struct ramfb_cfg {
  uint64 addr;
  uint32 fourcc;
  uint32 flags;
  uint32 width;
  uint32 height;
  uint32 stride;
} __attribute__((packed));

static uint32 fb_mem[FB_W * FB_H] __attribute__((aligned(4096)));
static uint32 rowbuf[FB_SRC_W];
static struct spinlock fb_lock;
static int ramfb_ready = 0;

static inline uint16
bswap16(uint16 x)
{
  return (uint16)((x >> 8) | (x << 8));
}

static inline uint32
bswap32(uint32 x)
{
  return ((x & 0x000000ffu) << 24) | ((x & 0x0000ff00u) << 8) |
         ((x & 0x00ff0000u) >> 8) | ((x & 0xff000000u) >> 24);
}

static inline uint64
bswap64(uint64 x)
{
  return ((uint64)bswap32((uint32)x) << 32) | bswap32((uint32)(x >> 32));
}

static int
fw_cfg_dma(void *buf, uint32 len, uint32 ctl)
{
  static volatile struct fw_cfg_dma_access dma __attribute__((aligned(16)));

  dma.control = bswap32(ctl);
  dma.length = bswap32(len);
  dma.address = bswap64((uint64)buf);
  __sync_synchronize();

  *FW_CFG_DMA_ADDR = bswap64((uint64)&dma);
  __sync_synchronize();

  for (int i = 0; i < 10000000; i++) {
    uint32 c = bswap32(dma.control);
    if (c == 0)
      return 0;
    if (c & FW_CFG_DMA_CTL_ERROR)
      return -1;
  }
  return -1;
}

void
ramfbinit(void)
{
  initlock(&fb_lock, "ramfb");

  // Verify QEMU fw_cfg signature ("QEMU")
  char sig[4] = {0, 0, 0, 0};
  if (fw_cfg_dma(sig, 4,
                 ((uint32)FW_CFG_SIGNATURE << 16) | FW_CFG_DMA_CTL_SELECT |
                     FW_CFG_DMA_CTL_READ) < 0) {
    return;
  }
  if (sig[0] != 'Q' || sig[1] != 'E' || sig[2] != 'M' || sig[3] != 'U') {
    return;
  }

  // Read fw_cfg file directory to locate "etc/ramfb"
  uint32 count_be = 0;
  if (fw_cfg_dma(&count_be, 4,
                 ((uint32)FW_CFG_FILE_DIR << 16) | FW_CFG_DMA_CTL_SELECT |
                     FW_CFG_DMA_CTL_READ) < 0) {
    return;
  }
  uint32 count = bswap32(count_be);
  if (count > 256)
    count = 256;

  uint16 ramfb_sel = 0;
  for (uint32 i = 0; i < count; i++) {
    struct fw_cfg_file f;
    if (fw_cfg_dma(&f, sizeof(f), FW_CFG_DMA_CTL_READ) < 0)
      return;
    if (strncmp(f.name, "etc/ramfb", 9) == 0) {
      ramfb_sel = bswap16(f.select);
      break;
    }
  }

  if (ramfb_sel == 0) {
    // QEMU was launched without `-device ramfb` (e.g. -nographic mode)
    return;
  }

  // Clear framebuffer to dark slate
  for (int i = 0; i < FB_W * FB_H; i++)
    fb_mem[i] = 0x00101824u;

  struct ramfb_cfg cfg;
  cfg.addr = bswap64((uint64)fb_mem);
  cfg.fourcc = bswap32(DRM_FORMAT_XRGB8888);
  cfg.flags = 0;
  cfg.width = bswap32(FB_W);
  cfg.height = bswap32(FB_H);
  cfg.stride = bswap32(FB_W * 4);

  if (fw_cfg_dma(&cfg, sizeof(cfg),
                 ((uint32)ramfb_sel << 16) | FW_CFG_DMA_CTL_SELECT |
                     FW_CFG_DMA_CTL_WRITE) < 0) {
    printk("ramfb: failed to configure framebuffer\n");
    return;
  }

  ramfb_ready = 1;
  printk("ramfb: native 640x400 XRGB8888 framebuffer ready!\n");
}

// Present a 320x200 XRGB8888 user buffer scaled 2x -> 640x400 native ramfb.
// Returns 1 if presented to ramfb, 0 if ramfb is not attached, -1 on error.
int
ramfb_present(uint64 uaddr)
{
  if (!ramfb_ready)
    return 0;

  struct proc *p = myproc();
  acquire(&fb_lock);
  for (int y = 0; y < FB_SRC_H; y++) {
    if (copyin(p->pagetable, p->sz, (char *)rowbuf,
               uaddr + (uint64)y * FB_SRC_W * 4, FB_SRC_W * 4) < 0) {
      release(&fb_lock);
      return -1;
    }
    uint32 *dst0 = &fb_mem[(y * 2) * FB_W];
    uint32 *dst1 = &fb_mem[(y * 2 + 1) * FB_W];
    for (int x = 0; x < FB_SRC_W; x++) {
      uint32 px = rowbuf[x];
      dst0[x * 2] = px;
      dst0[x * 2 + 1] = px;
      dst1[x * 2] = px;
      dst1[x * 2 + 1] = px;
    }
  }
  release(&fb_lock);
  return 1;
}
