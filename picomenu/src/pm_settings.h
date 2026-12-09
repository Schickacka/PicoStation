#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "gpu.h"

typedef enum { PM_THEME_PS1_FAT=0, PM_THEME_PSONE_SLIM=1, PM_THEME_MIDNIGHT_OLED=2, PM_THEME_CUSTOM=3 } PmTheme;
typedef enum { PM_SAVE_SD=0, PM_SAVE_MC=1 } PmSaveTarget;

void pmApplyTheme(uint8_t theme);
void pmScreensaverFromIndex(uint8_t idx, uint16_t *secOut);
uint8_t pmScreensaverToIndex(uint16_t sec);
void pmAutostartFromIndex(uint8_t idx, uint8_t *secOut);
uint8_t pmAutostartToIndex(uint8_t sec);

/* Build canonical config.ini body (no rev/crc32). Returns length. */
int pmCfgCanonicalBody(char *out, int cap);
/* Build full config.ini text incl rev + crc32. Returns length. */
int pmCfgToIni(char *out, int cap, uint32_t rev);

uint32_t pmCfgComputeCrc32(void);

/* Boot sync: load MC block and apply settings. Returns true if valid save loaded. */
bool pmSettingsSyncOnBoot(DMAChain *chain, const TextureInfo *font, uint16_t buttons, uint16_t prevButtons);

/* Draw + handle settings screen. Returns true if still open. */
bool pmSettingsDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                              uint16_t buttons, uint16_t prevButtons,
                              void (*sfxClick)(void), void (*sfxSlide)(void));

/* Persist current g_cfg. */
bool pmSettingsSave(void);

/* rev/crc32 for memcard payload. */
void pmCfgFillPayload(void *payloadOut); /* PicoCfgPayload* */
