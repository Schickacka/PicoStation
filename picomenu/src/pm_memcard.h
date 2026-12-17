#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* PS1 Memory Card slot 1 raw access + PicoStation Config save (1 block, 8 KB). */

#define MC_BLOCK_SIZE        8192u
#define MC_FRAME_SIZE        128u
#define MC_FRAMES_PER_BLOCK  64u
#define MC_MAX_BLOCKS        15u            /* blocks 1..15 */
#define MC_SAVE_NAME         "BIPICO-00001" /* OWMC / MemCard PRO serial */
/* Human-readable label only. The on-card SC title is full-width Shift-JIS
 * (2 bytes/glyph, 56 bytes total, zero-padded to the 64-byte field):
 *   line 1: "Configuracoes do" (16 glyphs / 32 bytes)
 *   line 2: " PicoStation" (12 glyphs / 24 bytes) -> see mc_build_save_head(). */
#define MC_SAVE_TITLE        "Configuracoes do PicoStation"
#define MC_SAVE_GAMEID       "BIPICO-00001"

/* Config payload stored inside the save block (offset 0x100). */
#define PICO_CFG_MAGIC       0x50434F43u    /* 'PCOC' */
#define PICO_CFG_PAYLOAD_OFF 0x100u

typedef struct __attribute__((packed)) {
    uint32_t magic;        /* PICO_CFG_MAGIC */
    uint32_t rev;          /* monotonic revision */
    uint8_t  theme;        /* 0..3 */
    uint8_t  style;        /* 0/1 */
    uint8_t  wallpaper;    /* 0/1 */
    uint8_t  screensaverIdx; /* 0=off,1=30,2=60,3=120,4=300 */
    uint8_t  actopen;      /* button bit index (14=X,13=O) */
    uint8_t  actback;
    uint8_t  optOverclock;
    uint8_t  optEdc;
    uint8_t  optBootsector;
    uint8_t  saveTarget;   /* 0=SD,1=MC */
    uint8_t  lang;
    uint8_t  bg[3];
    uint8_t  frame[3];
    uint8_t  filelist[3];
    uint8_t  text[3];
    uint8_t  cursor[3];
    char     gameId[12];   /* "BIPICO-00001" */
    uint8_t  autostartIdx; /* 0=off,1=3s,2=5s,3=10s (v2; v1 saves default to 0) */
    uint8_t  ppSkin;       /* 0=PU-20,1=Studio Prata (v3; v1/v2 default to 0) */
    uint32_t crc32;        /* crc32 over preceding bytes */
} PicoCfgPayload;

bool pmMcPresent(void);
bool pmMcReadSave(PicoCfgPayload *out);                 /* read our block + verify crc */
bool pmMcWriteSave(const PicoCfgPayload *payload);      /* write 1 block + directory */
