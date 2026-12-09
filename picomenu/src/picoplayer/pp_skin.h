#pragma once

#include <stdbool.h>
#include "pu20_skin.h"
#include "pm_config.h"

/*
 * Clean-room skin palette table for PicoPlayer 2.0:
 *   skin 0: PlayStation (classic dark navy shell, ex-PU-20)
 *   skin 1: PSone (grey blocked PM-41 aesthetic for 480i/HDMI, ex-Studio Prata)
 */

typedef struct {
    Pu20Rgb bgTop;
    Pu20Rgb bgBot;
    Pu20Rgb panelTop;
    Pu20Rgb panelBot;
    Pu20Rgb edgeHi;
    Pu20Rgb edgeLo;
    Pu20Rgb ink;
    Pu20Rgb inkDim;
    Pu20Rgb inkFaint;
    Pu20Rgb accent;
    Pu20Rgb accentHi;
    Pu20Rgb okGreen;
    Pu20Rgb warnAmber;
    Pu20Rgb alertRed;
    Pu20Rgb trackEmpty;
    Pu20Rgb trackFill;
    Pu20Rgb vizA;
    Pu20Rgb vizB;
    Pu20Rgb vizHi;
} PpSkinPalette;

static inline const PpSkinPalette *ppSkinCurrent(void) {
    static const PpSkinPalette kPu20 = {
        .bgTop      = {  12,  16,  58 },
        .bgBot      = {   6,   8,  32 },
        .panelTop   = {  14,  18,  62 },
        .panelBot   = {  10,  14,  52 },
        .edgeHi     = { 108, 120, 210 },
        .edgeLo     = {  65,  65, 139 },
        .ink        = { 255, 255, 255 },
        .inkDim     = { 184, 196, 255 },
        .inkFaint   = { 156, 232, 255 },
        .accent     = {  65,  65, 139 },
        .accentHi   = {  96, 108, 216 },
        .okGreen    = {  40, 224, 110 },
        .warnAmber  = { 255, 220,  96 },
        .alertRed   = { 232,  64,  72 },
        .trackEmpty = {  26,  34,  88 },
        .trackFill  = {  40, 224, 110 }, /* verde igual ao okGreen (bolinhas) */
        .vizA       = {  36, 110, 230 },
        .vizB       = {  84, 190, 240 },
        .vizHi      = { 235, 250, 255 },
    };
    static const PpSkinPalette kStudioPrata = {
        /* Tons de cinza neutros no mesmo tom do fundo bloqueado PM-41
         * (pedido do usuario): paineis/botoes/accent sem o azul antigo. */
        .bgTop      = { 178, 180, 174 }, /* #B2B4AE */
        .bgBot      = { 104, 106, 102 }, /* #686A66 */
        .panelTop   = { 196, 198, 192 }, /* #C4C6C0 */
        .panelBot   = { 164, 166, 160 }, /* #A4A6A0 */
        .edgeHi     = { 230, 232, 226 }, /* #E6E8E2 */
        .edgeLo     = {  92,  94,  90 }, /* #5C5E5A */
        .ink        = {  32,  34,  32 }, /* #202220 */
        .inkDim     = {  88,  90,  86 }, /* #585A56 */
        .inkFaint   = { 128, 130, 124 }, /* #80827C */
        .accent     = { 104, 108, 104 }, /* #686C68 */
        .accentHi   = { 150, 154, 148 }, /* #969A94 */
        .okGreen    = {  28, 168,  84 }, /* #1CA854 */
        .warnAmber  = { 232, 160,  32 }, /* #E8A020 */
        .alertRed   = { 216,  64,  72 }, /* #D84048 */
        .trackEmpty = { 168, 170, 164 }, /* #A8AAA4 */
        .trackFill  = {  28, 168,  84 }, /* #1CA854 — verde igual ao okGreen */
        .vizA       = {  36, 110, 230 }, /* #246EE6 */
        .vizB       = {  84, 190, 240 }, /* #54BEF0 */
        .vizHi      = { 235, 250, 255 }, /* #EBFAFF */
    };
    return g_cfg.ppSkin ? &kStudioPrata : &kPu20;
}

static inline bool ppSkinIsPrata(void) {
    return g_cfg.ppSkin == 1u;
}
