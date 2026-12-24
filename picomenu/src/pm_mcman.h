#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "gpu.h"

void pmMcManEnter(uint16_t fileCount);
void pmMcManLeave(void);
bool pmMcManDirChanged(void);
bool pmMcManIsBusy(void);
bool pmMcManDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                          uint16_t buttons, uint16_t prevButtons,
                          void (*sfxClick)(void), void (*sfxSlide)(void));
