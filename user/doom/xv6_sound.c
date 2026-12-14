#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

extern int sndwrite(void *buf, int len);

// Controlled by doomgeneric_xv6.c (-mode v1/v2/v3 disables, v4 enables)
int xv6_sound_enabled = 1;

#define MAX_SFX_CHANNELS 8
#define OUT_RATE         22050
#define MIX_FRAMES       512 // 512 stereo S16 frames = 2048 bytes (~23ms)

typedef struct {
  const uint8_t *samples;
  uint32_t len;
  uint32_t pos_fp;  // 16.16 fixed-point playback position
  uint32_t step_fp; // 16.16 fixed-point step per output sample
  int left_vol;     // 0..127
  int right_vol;    // 0..127
  int active;
} sfx_chan_t;

static sfx_chan_t chans[MAX_SFX_CHANNELS];
static int16_t mixbuf[MIX_FRAMES * 2];
static boolean sfx_use_prefix = true;
static boolean sfx_inited = false;

static snddevice_t xv6_sound_devices[] = {
    SNDDEVICE_SB,
    SNDDEVICE_PAS,
    SNDDEVICE_GUS,
    SNDDEVICE_WAVEBLASTER,
    SNDDEVICE_SOUNDCANVAS,
    SNDDEVICE_AWE32,
};

static boolean
XV6_InitSound(boolean use_sfx_prefix)
{
  if (!xv6_sound_enabled)
    return false;

  sfx_use_prefix = use_sfx_prefix;
  memset(chans, 0, sizeof(chans));

  // Probe kernel VirtIO-Sound device with a 0-length check
  if (sndwrite(mixbuf, 0) < 0)
    return false;

  sfx_inited = true;
  return true;
}

static void
XV6_ShutdownSound(void)
{
  sfx_inited = false;
  memset(chans, 0, sizeof(chans));
}

static int
XV6_GetSfxLumpNum(sfxinfo_t *sfx)
{
  char namebuf[16];
  if (sfx->link != NULL)
    sfx = sfx->link;

  if (sfx_use_prefix)
    snprintf(namebuf, sizeof(namebuf), "ds%s", sfx->name);
  else
    snprintf(namebuf, sizeof(namebuf), "%s", sfx->name);

  return W_CheckNumForName(namebuf);
}

static void
calc_lr_vol(int vol, int sep, int *lvol, int *rvol)
{
  if (vol < 0)
    vol = 0;
  if (vol > 127)
    vol = 127;
  if (sep < 0)
    sep = 0;
  if (sep > 254)
    sep = 254;

  // Classic DOOM stereo panning curve
  *lvol = (vol * (255 - sep)) >> 7;
  *rvol = (vol * sep) >> 7;
  if (*lvol > 127)
    *lvol = 127;
  if (*rvol > 127)
    *rvol = 127;
}

static void
XV6_UpdateSoundParams(int channel, int vol, int sep)
{
  if (!sfx_inited || channel < 0 || channel >= MAX_SFX_CHANNELS)
    return;
  calc_lr_vol(vol, sep, &chans[channel].left_vol, &chans[channel].right_vol);
}

static int
XV6_StartSound(sfxinfo_t *sfxinfo, int channel, int vol, int sep)
{
  if (!sfx_inited || channel < 0 || channel >= MAX_SFX_CHANNELS)
    return -1;

  if (sfxinfo->link != NULL)
    sfxinfo = sfxinfo->link;

  int lump = sfxinfo->lumpnum;
  if (lump <= 0)
    lump = XV6_GetSfxLumpNum(sfxinfo);
  if (lump < 0)
    return -1;

  int lumplen = W_LumpLength(lump);
  if (lumplen < 8)
    return -1;

  const uint8_t *data = (const uint8_t *)W_CacheLumpNum(lump, PU_STATIC);
  if (!data)
    return -1;

  // Parse 1993 DMX SFX header: [format=3:u16][samplerate:u16][samples:u32]
  uint16_t fmt = (uint16_t)(data[0] | (data[1] << 8));
  uint16_t rate = (uint16_t)(data[2] | (data[3] << 8));
  uint32_t count = (uint32_t)(data[4] | (data[5] << 8) | (data[6] << 16) |
                              (data[7] << 24));

  if (fmt != 3 || rate == 0)
    return -1;

  if ((uint32_t)lumplen - 8 < count)
    count = (uint32_t)lumplen - 8;

  // Skip 16-byte DMX padding at start & end when present
  const uint8_t *pcm = data + 8;
  if (count > 32) {
    pcm += 16;
    count -= 32;
  }

  sfx_chan_t *ch = &chans[channel];
  ch->samples = pcm;
  ch->len = count;
  ch->pos_fp = 0;
  ch->step_fp = ((uint32_t)rate << 16) / OUT_RATE;
  if (ch->step_fp == 0)
    ch->step_fp = 1;
  calc_lr_vol(vol, sep, &ch->left_vol, &ch->right_vol);
  ch->active = 1;

  return channel;
}

static void
XV6_StopSound(int channel)
{
  if (channel >= 0 && channel < MAX_SFX_CHANNELS)
    chans[channel].active = 0;
}

static boolean
XV6_SoundIsPlaying(int channel)
{
  if (!sfx_inited || channel < 0 || channel >= MAX_SFX_CHANNELS)
    return false;
  return chans[channel].active ? true : false;
}

static void
XV6_UpdateSound(void)
{
  if (!sfx_inited)
    return;

  int any_active = 0;
  for (int c = 0; c < MAX_SFX_CHANNELS; c++) {
    if (chans[c].active) {
      any_active = 1;
      break;
    }
  }
  if (!any_active)
    return;

  for (int i = 0; i < MIX_FRAMES; i++) {
    int32_t acc_l = 0;
    int32_t acc_r = 0;

    for (int c = 0; c < MAX_SFX_CHANNELS; c++) {
      sfx_chan_t *ch = &chans[c];
      if (!ch->active)
        continue;

      uint32_t idx = ch->pos_fp >> 16;
      if (idx >= ch->len) {
        ch->active = 0;
        continue;
      }

      int32_t s = ((int32_t)ch->samples[idx] - 128) << 8; // 8-bit unsigned -> S16
      acc_l += (s * ch->left_vol) >> 7;
      acc_r += (s * ch->right_vol) >> 7;

      ch->pos_fp += ch->step_fp;
      if ((ch->pos_fp >> 16) >= ch->len)
        ch->active = 0;
    }

    if (acc_l > 32767)
      acc_l = 32767;
    if (acc_l < -32768)
      acc_l = -32768;
    if (acc_r > 32767)
      acc_r = 32767;
    if (acc_r < -32768)
      acc_r = -32768;

    mixbuf[i * 2] = (int16_t)acc_l;
    mixbuf[i * 2 + 1] = (int16_t)acc_r;
  }

  sndwrite(mixbuf, sizeof(mixbuf));
}

static void
XV6_CacheSounds(sfxinfo_t *sounds, int num_sounds)
{
  (void)sounds;
  (void)num_sounds;
}

sound_module_t xv6_sound_module = {
    xv6_sound_devices,
    sizeof(xv6_sound_devices) / sizeof(xv6_sound_devices[0]),
    XV6_InitSound,
    XV6_ShutdownSound,
    XV6_GetSfxLumpNum,
    XV6_UpdateSound,
    XV6_UpdateSoundParams,
    XV6_StartSound,
    XV6_StopSound,
    XV6_SoundIsPlaying,
    XV6_CacheSounds,
};
