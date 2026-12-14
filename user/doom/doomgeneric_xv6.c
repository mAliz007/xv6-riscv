#include "doomgeneric.h"
#include "doomkeys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int uptime(void);
extern int pause(int);
extern int setraw(int);
extern int getms(void);
extern int fbpresent(void *);
extern int xv6_sound_enabled;

// Demo progression modes:
//   1 = doomv1: 80x50 point-sampled ANSI, slow per-byte UART sleep, 10Hz uptime(), silent
//   2 = doomv2: 120x72 anti-aliased TrueColor dirty-diff ANSI, fast UART burst, 35 FPS, silent
//   3 = doomv3: Native 640x400 QEMU ramfb graphics window, 35 FPS, silent
//   4 = doomv4: Native 640x400 QEMU ramfb graphics window, 35 FPS + VirtIO-Sound 1993 SFX
static int doom_mode = 4;

#define V1_W   80
#define V1_H   25
#define TERM_W 120
#define TERM_H 36

// Key event queue with automatic key-up release after a few ticks
#define KQ_SIZE 32
static struct {
  unsigned char key;
  int pressed;
} kq[KQ_SIZE];
static int kq_r = 0, kq_w = 0;

static unsigned char held_key = 0;
static int held_ttl = 0;

static void
kq_push(unsigned char key, int pressed)
{
  int next = (kq_w + 1) % KQ_SIZE;
  if (next != kq_r) {
    kq[kq_w].key = key;
    kq[kq_w].pressed = pressed;
    kq_w = next;
  }
}

static unsigned char
translate_key(unsigned char c)
{
  if (c == 'w' || c == 'W')
    return KEY_UPARROW;
  if (c == 's' || c == 'S')
    return KEY_DOWNARROW;
  if (c == 'a' || c == 'A')
    return KEY_LEFTARROW;
  if (c == 'd' || c == 'D')
    return KEY_RIGHTARROW;
  if (c == ' ' || c == 'e' || c == 'E')
    return KEY_USE;
  if (c == 'f' || c == 'F' || c == 'j' || c == 'J')
    return KEY_FIRE;
  if (c == '\r' || c == '\n')
    return KEY_ENTER;
  if (c == 27 || c == 'q' || c == 'Q')
    return KEY_ESCAPE;
  if (c == 'y' || c == 'Y')
    return 'y';
  if (c == 'n' || c == 'N')
    return 'n';
  if (c >= '1' && c <= '7')
    return c;
  return 0;
}

static void
poll_input(void)
{
  unsigned char buf[16];
  int n = read(0, buf, sizeof(buf));

  if (held_key && held_ttl > 0) {
    held_ttl--;
    if (held_ttl == 0) {
      kq_push(held_key, 0);
      held_key = 0;
    }
  }

  for (int i = 0; i < n; i++) {
    unsigned char c = buf[i];
    // Ctrl-C exits DOOM cleanly back to xv6 shell
    if (c == 3) {
      setraw(0);
      write(1, "\033[0m\033[?25h\033[2J\033[H", 17);
      exit(0);
    }
    unsigned char dk = 0;
    // Handle ANSI arrow key escape sequences: ESC [ A/B/C/D
    if (c == 27 && i + 2 < n && buf[i + 1] == '[') {
      unsigned char code = buf[i + 2];
      i += 2;
      if (code == 'A')
        dk = KEY_UPARROW;
      else if (code == 'B')
        dk = KEY_DOWNARROW;
      else if (code == 'C')
        dk = KEY_RIGHTARROW;
      else if (code == 'D')
        dk = KEY_LEFTARROW;
    } else {
      dk = translate_key(c);
    }

    if (dk) {
      if (held_key && held_key != dk) {
        kq_push(held_key, 0);
      }
      kq_push(dk, 1);
      held_key = dk;
      held_ttl = 3;
    }
  }
}

void
DG_Init(void)
{
  // v1 uses raw input (mode 2) with classic sleeping uartwrite() to show the original bottleneck
  setraw(doom_mode == 1 ? 2 : 1);
}

static char framebuf[192 * 1024];
static uint32_t prev_fg[TERM_H][TERM_W];
static uint32_t prev_bg[TERM_H][TERM_W];
static int first_frame = 1;

static int
append_u8(char *dst, int pos, int val)
{
  if (val >= 100) {
    dst[pos++] = '0' + (val / 100);
    val %= 100;
    dst[pos++] = '0' + (val / 10);
    dst[pos++] = '0' + (val % 10);
  } else if (val >= 10) {
    dst[pos++] = '0' + (val / 10);
    dst[pos++] = '0' + (val % 10);
  } else {
    dst[pos++] = '0' + val;
  }
  return pos;
}

static int
append_str(char *dst, int pos, const char *s)
{
  while (*s)
    dst[pos++] = *s++;
  return pos;
}

// 2x2 box-filter anti-aliased sample + 6-bit RGB quantization for v2 TrueColor
static uint32_t
sample_pixel_v2(int tx, int ty)
{
  int x0 = (tx * DOOMGENERIC_RESX) / TERM_W;
  int x1 = ((tx + 1) * DOOMGENERIC_RESX) / TERM_W;
  int y0 = (ty * DOOMGENERIC_RESY) / (TERM_H * 2);
  int y1 = ((ty + 1) * DOOMGENERIC_RESY) / (TERM_H * 2);
  if (x1 <= x0)
    x1 = x0 + 1;
  if (y1 <= y0)
    y1 = y0 + 1;
  if (x1 > DOOMGENERIC_RESX)
    x1 = DOOMGENERIC_RESX;
  if (y1 > DOOMGENERIC_RESY)
    y1 = DOOMGENERIC_RESY;

  int r = 0, g = 0, b = 0, cnt = 0;
  for (int y = y0; y < y1; y++) {
    uint32_t *rowp = &DG_ScreenBuffer[y * DOOMGENERIC_RESX];
    for (int x = x0; x < x1; x++) {
      uint32_t p = rowp[x];
      r += (int)((p >> 16) & 0xFF);
      g += (int)((p >> 8) & 0xFF);
      b += (int)(p & 0xFF);
      cnt++;
    }
  }
  if (cnt > 1) {
    r /= cnt;
    g /= cnt;
    b /= cnt;
  }
  r &= 0xFC;
  g &= 0xFC;
  b &= 0xFC;
  return (uint32_t)((r << 16) | (g << 8) | b);
}

static void
draw_frame_v1(void)
{
  int pos = 0;
  if (first_frame) {
    pos = append_str(framebuf, pos, "\033[?25l\033[2J\033[H");
    first_frame = 0;
  } else {
    pos = append_str(framebuf, pos, "\033[H");
  }

  int last_fg = -1, last_bg = -1;
  for (int row = 0; row < V1_H; row++) {
    int y_top = (row * 2 * DOOMGENERIC_RESY) / (V1_H * 2);
    int y_bot = ((row * 2 + 1) * DOOMGENERIC_RESY) / (V1_H * 2);
    if (y_bot >= DOOMGENERIC_RESY)
      y_bot = DOOMGENERIC_RESY - 1;

    for (int col = 0; col < V1_W; col++) {
      int x = (col * DOOMGENERIC_RESX) / V1_W;
      uint32_t pt = DG_ScreenBuffer[y_top * DOOMGENERIC_RESX + x];
      uint32_t pb = DG_ScreenBuffer[y_bot * DOOMGENERIC_RESX + x];

      int tr = (int)((pt >> 16) & 0xF8);
      int tg = (int)((pt >> 8) & 0xF8);
      int tb = (int)(pt & 0xF8);
      int br = (int)((pb >> 16) & 0xF8);
      int bg = (int)((pb >> 8) & 0xF8);
      int bb = (int)(pb & 0xF8);

      int fg_key = (tr << 16) | (tg << 8) | tb;
      int bg_key = (br << 16) | (bg << 8) | bb;

      if (fg_key != last_fg) {
        pos = append_str(framebuf, pos, "\033[38;2;");
        pos = append_u8(framebuf, pos, tr);
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, tg);
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, tb);
        framebuf[pos++] = 'm';
        last_fg = fg_key;
      }
      if (bg_key != last_bg) {
        pos = append_str(framebuf, pos, "\033[48;2;");
        pos = append_u8(framebuf, pos, br);
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, bg);
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, bb);
        framebuf[pos++] = 'm';
        last_bg = bg_key;
      }

      framebuf[pos++] = (char)0xE2;
      framebuf[pos++] = (char)0x96;
      framebuf[pos++] = (char)0x80;
    }
    pos = append_str(framebuf, pos, "\033[0m\n");
    last_fg = -1;
    last_bg = -1;
  }

  pos = append_str(
      framebuf, pos,
      "\033[1;31m [xv6-Pro DOOM v1 | 80x50 Original Slow UART | 10Hz Timer | Silent] Ctrl-C:Quit \033[0m");

  int off = 0;
  while (off < pos) {
    int n = pos - off;
    if (n > 2048)
      n = 2048;
    int r = write(1, framebuf + off, n);
    if (r <= 0)
      break;
    off += r;
  }
}

static void
draw_frame_v2(void)
{
  int pos = 0;
  if (first_frame) {
    pos = append_str(framebuf, pos, "\033[?25l\033[2J\033[H");
  }

  uint32_t last_fg = 0xFFFFFFFFu, last_bg = 0xFFFFFFFFu;
  int cur_r = -1, cur_c = -1;

  for (int row = 0; row < TERM_H; row++) {
    for (int col = 0; col < TERM_W; col++) {
      uint32_t fg = sample_pixel_v2(col, row * 2);
      uint32_t bg = sample_pixel_v2(col, row * 2 + 1);

      if (!first_frame && prev_fg[row][col] == fg && prev_bg[row][col] == bg)
        continue;

      prev_fg[row][col] = fg;
      prev_bg[row][col] = bg;

      if (cur_r != row || cur_c != col) {
        pos = append_str(framebuf, pos, "\033[");
        pos = append_u8(framebuf, pos, row + 1);
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, col + 1);
        framebuf[pos++] = 'H';
        cur_r = row;
        cur_c = col;
      }

      if (fg != last_fg) {
        pos = append_str(framebuf, pos, "\033[38;2;");
        pos = append_u8(framebuf, pos, (int)((fg >> 16) & 0xFF));
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, (int)((fg >> 8) & 0xFF));
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, (int)(fg & 0xFF));
        framebuf[pos++] = 'm';
        last_fg = fg;
      }
      if (bg != last_bg) {
        pos = append_str(framebuf, pos, "\033[48;2;");
        pos = append_u8(framebuf, pos, (int)((bg >> 16) & 0xFF));
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, (int)((bg >> 8) & 0xFF));
        framebuf[pos++] = ';';
        pos = append_u8(framebuf, pos, (int)(bg & 0xFF));
        framebuf[pos++] = 'm';
        last_bg = bg;
      }

      framebuf[pos++] = (char)0xE2;
      framebuf[pos++] = (char)0x96;
      framebuf[pos++] = (char)0x80;
      cur_c++;
    }
  }

  if (first_frame) {
    pos = append_str(framebuf, pos, "\033[");
    pos = append_u8(framebuf, pos, TERM_H + 1);
    pos = append_str(framebuf, pos, ";1H\033[0m\033[1;33m");
    pos = append_str(
        framebuf, pos,
        " [xv6-Pro DOOM v2 | 120x72 Fast Burst TrueColor | 35 FPS | Silent] WASD/F/Space/Enter Ctrl-C:Quit \033[0m");
    first_frame = 0;
  }

  if (pos > 0) {
    int off = 0;
    while (off < pos) {
      int n = pos - off;
      if (n > 4096)
        n = 4096;
      int r = write(1, framebuf + off, n);
      if (r <= 0)
        break;
      off += r;
    }
  }
}

void
DG_DrawFrame(void)
{
  poll_input();

  if (doom_mode == 1) {
    draw_frame_v1();
    return;
  }
  if (doom_mode == 2) {
    draw_frame_v2();
    return;
  }

  // Modes v3 & v4: use native 640x400 QEMU ramfb framebuffer (fallback to v2 if -nographic)
  if (fbpresent(DG_ScreenBuffer) == 1) {
    if (first_frame) {
      if (doom_mode == 3) {
        printf("\n\033[1;36m[xv6-Pro DOOM v3]\033[0m Native 640x400 QEMU ramfb Graphics (35 FPS, Silent)\n");
      } else {
        printf("\n\033[1;32m[xv6-Pro DOOM v4]\033[0m Native 640x400 ramfb Graphics + VirtIO-Sound 1993 SFX!\n");
      }
      printf("  Keep THIS terminal focused for controls:\n");
      printf("  WASD/Arrows: Move | Space/E: Use | F/J: Fire | Enter: Menu | Q: Pause\n");
      first_frame = 0;
    }
    return;
  }

  // Graceful fallback when booted with `make qemu` (-nographic)
  draw_frame_v2();
}

void
DG_SleepMs(uint32_t ms)
{
  if (doom_mode == 1) {
    if (ms >= 100)
      pause((int)(ms / 100));
    return;
  }
  uint32_t target = (uint32_t)getms() + ms;
  while ((uint32_t)getms() < target) {
    poll_input();
  }
}

uint32_t
DG_GetTicksMs(void)
{
  if (doom_mode == 1)
    return (uint32_t)uptime() * 100;
  return (uint32_t)getms();
}

int
DG_GetKey(int *pressed, unsigned char *key)
{
  if (kq_r == kq_w) {
    poll_input();
    if (kq_r == kq_w)
      return 0;
  }
  *pressed = kq[kq_r].pressed;
  *key = kq[kq_r].key;
  kq_r = (kq_r + 1) % KQ_SIZE;
  return 1;
}

void
DG_SetWindowTitle(const char *title)
{
  (void)title;
}

int
main(int argc, char **argv)
{
  // Parse optional `-mode v1|v2|v3|v4` flag passed by doomv1..doomv4 wrappers
  for (int i = 1; i + 1 < argc; i++) {
    if (strcmp(argv[i], "-mode") == 0) {
      if (strcmp(argv[i + 1], "v1") == 0)
        doom_mode = 1;
      else if (strcmp(argv[i + 1], "v2") == 0)
        doom_mode = 2;
      else if (strcmp(argv[i + 1], "v3") == 0)
        doom_mode = 3;
      else if (strcmp(argv[i + 1], "v4") == 0)
        doom_mode = 4;
    }
  }

  // Enable VirtIO-Sound only in v4 (and default `doom`)
  xv6_sound_enabled = (doom_mode == 4) ? 1 : 0;

  static char *doom_argv[] = {"doom", "-iwad", "doom1.wad", NULL};
  doomgeneric_Create(3, doom_argv);

  for (;;) {
    doomgeneric_Tick();
  }
  return 0;
}
