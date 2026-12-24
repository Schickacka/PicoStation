#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "gpu.h"
#include "pm_config.h"

void pmDrawBox(DMAChain *chain, int x, int y, int w, int h, bool bordered,
                RgbColor fill, bool semiTrans);
void pmDrawSolidRect(DMAChain *chain, int x, int y, int w, int h, RgbColor color);
void pmDrawTexture(DMAChain *chain, const TextureInfo *tex, int x, int y);
void pmDrawTextureOpaque(DMAChain *chain, const TextureInfo *tex, int x, int y);
int  pmMeasureString(const char *str);
void pmPrintString(DMAChain *chain, const TextureInfo *font, int x, int y,
                    const char *str, int maxX);
void pmPatchFontArrowGlyphs(const uint8_t *fontTex);
void pmDrawMenuSnow(DMAChain *chain, uint32_t frame);
