#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "gpu.h"
#include "pu20_skin.h"

typedef struct {
    const int16_t *scopeL;
    const int16_t *scopeR;
    const uint8_t *spectrum; /* 24 Goertzel bands, 0..120 */
    const uint8_t *peak;     /* 24 sustained peaks, 0..120 */
    uint8_t        levelL;   /* 0..15 */
    uint8_t        levelR;   /* 0..15 */
    uint8_t        speed;    /* 1..8 (4 = default 1.0x gain) */
    uint8_t        skin;     /* 0 = PU-20, 1 = Studio Prata */
    uint32_t       frame;    /* scopeFrame */
    uint32_t       phase;    /* scopePhase >> 2 */
    Pu20Rgb        pal[6];   /* current SoundScope palette */
} PpVizInput;

bool ppVizModeAllowsTrails(int mode);
void ppVizDrawMode(DMAChain *chain, int mode, const PpVizInput *in);
