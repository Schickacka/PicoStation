#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* PS1 Memory Card raw access (slots 0/1) + PicoStation Config save (1 block, 8 KB). */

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

#ifdef _MSC_VER
#pragma pack(push, 1)
typedef struct {
#else
typedef struct __attribute__((packed)) {
#endif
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
#ifdef _MSC_VER
#pragma pack(pop)
#endif

/* Slot 1 convenience API (used by config sync). */
bool pmMcPresent(void);
bool pmMcReadSave(PicoCfgPayload *out);                 /* read our block + verify crc */
bool pmMcWriteSave(const PicoCfgPayload *payload);      /* write 1 block + directory */

/* Multi-slot raw API (slot: 0 = Slot 1, 1 = Slot 2). */
bool pmMcPresentSlot(int slot);
bool pmMcReadFrame(int slot, uint16_t frame, uint8_t *out128);
bool pmMcWriteFrame(int slot, uint16_t frame, const uint8_t *data128);
bool pmMcWriteFrameNoVerify(int slot, uint16_t frame, const uint8_t *data128);
bool pmMcReadBlock(int slot, uint8_t block /*1..15*/, uint8_t *out8192);
bool pmMcWriteBlock(int slot, uint8_t block /*1..15*/, const uint8_t *data8192);
void pmMcGetLastWriteDiag(uint8_t *stage, uint8_t *val);
void pmMcGetLastWriteMismatch(uint8_t *offset, uint8_t *expected, uint8_t *got);
uint8_t pmMcGetLastWriteFlag(void);
