#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "gpu.h"

typedef struct {
    uint8_t r, g, b;
} RgbColor;

typedef struct {
    int16_t h;
    uint8_t s;
    uint8_t v;
} HsvColor;

typedef struct {
    RgbColor bg;
    RgbColor frame;
    RgbColor filelist;
    RgbColor text;
    RgbColor cursor;
    HsvColor cursorHsv;
    uint8_t  cursorVMax;
    int8_t   cursorDir;
    uint8_t  style;          // 0 = list + cover (default), 1 = full-width list
    bool     wallpaper;      // 1 = load background.raw
    uint16_t openMask;       // default BUTTON_MASK_X (0x4000)
    uint8_t  openGlyph;      // default 0x91
    uint16_t backMask;       // default BUTTON_MASK_CIRCLE (0x2000)
    uint8_t  backGlyph;      // default 0x94
    bool     optOverclock;   // default true
    bool     optEdc;         // default true
    bool     optBootsector;  // default true on SCEI BIOS, false on A/D/E
    uint16_t screensaverSec; // default 60 (0 = disabled; configurable via config.ini)
    uint8_t  theme;          // 0 PlayStation,1 PSone,2 Midnight/OLED,3 Personalizado
    uint8_t  saveTarget;     // 0 SD(config.ini), 1 Memory Card Slot1
    uint8_t  autostartSec;   // 0=off, 3, 5, 10 seconds to auto-boot last played game
    uint8_t  ppSkin;         // 0 = PlayStation (classic), 1 = PSone (grey PM-41)
    bool     snow;           // default true (Natal: neve + gorro no logo)
    uint32_t rev;            // monotonic revision for SD<->MC<->PicoManager sync
    uint32_t crc32;          // crc32 of canonical config (excl rev/crc32)
    bool     wallpaperAvailable; // SD:/background.raw exists
    bool     sdConfigFound;      // SD:/config.ini was loaded cleanly at boot
    bool     hasWallpaperTex;
    TextureInfo bgTexLeft;   // 256x240 @ (256, 256)
    TextureInfo bgTexRight;  // 64x240  @ (512, 256)
} MenuConfig;

extern MenuConfig g_cfg;

void pmConfigInitDefaults(void);
void pmConfigLoad(void);
bool pmParseKeyNumber(const char *text, const char *key, uint32_t *outVal);

void pmWallpaperLoad(void);
void pmDetectWallpaper(void);
void pmRgbToHsv(const RgbColor *rgb, HsvColor *hsv);
void pmHsvToRgb(const HsvColor *hsv, RgbColor *rgb);
void pmStepCursorAnimation(void);
