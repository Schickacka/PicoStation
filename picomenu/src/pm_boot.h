#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "gpu.h"

typedef enum {
    BOOT_MODE_FAST    = 4, // Fast Boot (BIOS LoadExec / softFastReboot)
    BOOT_MODE_REGULAR = 5, // Regular Boot (Full BIOS reboot)
    BOOT_MODE_CHEATS  = 8  // Fast Boot + install GameShark cheats at 0x8000C000
} PmBootMode;

void pmBootStart(PmBootMode mode, uint16_t selectedVisualIdx, uint8_t mcpPresent,
                 bool optOverclock, bool optEdc, bool optBootsector);
void pmBootStartLastGame(PmBootMode mode, const char *displayName, uint8_t mcpPresent,
                         bool optOverclock, bool optEdc, bool optBootsector);
void pmBootStepAndDraw(DMAChain *chain, const TextureInfo *font);
