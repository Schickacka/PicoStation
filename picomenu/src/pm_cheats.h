#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "gpu.h"
#include "psxproject/spu.h"

void pmCheatsReset(void);
bool pmCheatsHasEnabled(void);
void pmCheatsGetEnabledMask(uint8_t outMask[16]);
bool pmCheatsLoadForLastGame(const uint8_t mask[16]);
void pmCheatsInstallToRam(void);

// Returns: 0 = stay in cheats modal, 1 = close back to options, 2 = launch game with cheats
int pmCheatsDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                           uint16_t buttons, uint16_t prevButtons,
                           uint16_t fileIndex, Sound *sfxClick, Sound *sfxSlide);
