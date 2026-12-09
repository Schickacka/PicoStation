#include "pp_viz.h"
#include "pp_skin.h"
#include "ps1/gpucmd.h"

static inline int vizClamp(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void vizSolid(DMAChain *chain, int x, int y, int w, int h, Pu20Rgb c) {
    uint32_t *p = allocatePacket(chain, 4);
    p[0] = gp0_rectangle(false, true, false);
    p[1] = gp0_rgb(c.r, c.g, c.b);
    p[2] = gp0_xy(x, y);
    p[3] = gp0_xy(w, h);
}

static void vizLerpColor(Pu20Rgb a, Pu20Rgb b, int t, int tmax, Pu20Rgb *out) {
    out->r = (uint8_t)((int)a.r + (((int)b.r - (int)a.r) * t) / tmax);
    out->g = (uint8_t)((int)a.g + (((int)b.g - (int)a.g) * t) / tmax);
    out->b = (uint8_t)((int)a.b + (((int)b.b - (int)a.b) * t) / tmax);
}

static void vizBuildRamp(Pu20Rgb ramp[32], const PpVizInput *in) {
    Pu20Rgb cA, cB, cHi;
    if (in->skin != 0u) {
        const PpSkinPalette *sk = ppSkinCurrent();
        cA  = sk->vizA;
        cB  = sk->vizB;
        cHi = sk->vizHi;
    } else {
        cA  = in->pal[0];
        cB  = in->pal[2];
        cHi = in->pal[4];
    }
    for (int i = 0; i < 16; i++) {
        vizLerpColor(cA, cB, i, 15, &ramp[i]);
        vizLerpColor(cB, cHi, i, 15, &ramp[16 + i]);
    }
}

bool ppVizModeAllowsTrails(int mode) {
    /* Colunas (23) and Fita (26) redraw clean solid backgrounds without smearing. */
    return (mode != 23 && mode != 26);
}

void ppVizDrawMode(DMAChain *chain, int mode, const PpVizInput *in) {
    static int16_t s_env[128];
    static int16_t s_starX[56];
    static int16_t s_starY[56];
    static int32_t s_starZ[56];
    static int16_t s_starPx[56];
    static int16_t s_starPy[56];
    static uint8_t s_starsInit = 0;
    static Pu20Rgb s_ramp[32];

    if (!chain || !in) return;

    const int gain = 48 + (int)((in->speed >= 1u) ? in->speed : 4u) * 52;
    for (int i = 0; i < 128; i++) {
        int l = (in->scopeL[i * 2] * gain) >> 8;
        int r = (in->scopeR[i * 2] * gain) >> 8;
        s_env[i] = (int16_t)vizClamp((l + r) >> 9, -255, 255);
    }

    const int bass = ((int)in->spectrum[0] + (int)in->spectrum[1] + (int)in->spectrum[2]) / 3;
    vizBuildRamp(s_ramp, in);

    switch (mode) {
        case 22: {
            /* Modo 22 — Maré: 3 perspective wave ribbons (33 pts each). */
            static const int16_t y0[3]   = { 84, 120, 156 };
            static const int16_t kNum[3] = { 3, 3, 1 };
            static const uint8_t kShf[3] = { 5, 4, 2 }; /* /32, /16, /4 -> <=64px swing */
            static const int16_t ampR[3] = { 6, 10, 14 };
            const int palIdx[3]          = { 0, 2, 4 };
            const int f2                 = (int)(in->frame * 2u);

            for (int r = 0; r < 3; r++) {
                Pu20Rgb col = (in->skin != 0u) ? s_ramp[6 + r * 10] : in->pal[palIdx[r]];
                int prevX = 24;
                int prevY = 120;
                for (int n = 0; n < 33; n++) {
                    int idx = (n < 32) ? (n * 4) : 127;
                    int x   = 24 + n * 8;
                    int ang = (11 * n + f2) % 360;
                    int wv  = (pu20SinQ12(ang) * (int)ampR[r]) >> 12;
                    int ev  = ((int)s_env[idx] * (int)kNum[r]) >> kShf[r];
                    int y   = vizClamp((int)y0[r] + ev + wv, 8, 232);
                    if (n > 0) {
                        pu20DrawGradientLine(chain, prevX, prevY, col, x, y, col, false);
                    }
                    prevX = x;
                    prevY = y;
                }
            }
            break;
        }

        case 23: {
            /* Modo 23 — Colunas: 24 smoothed spectrum bars + sustained peak caps. */
            Pu20Rgb capCol = (in->skin != 0u) ? s_ramp[31] : in->pal[2];
            for (int b = 0; b < 24; b++) {
                int x  = 4 + 13 * b;
                int h  = vizClamp(((int)in->spectrum[b] * 140) / 120, 1, 140);
                int hp = vizClamp(((int)in->peak[b] * 140) / 120, 1, 146);
                int ci = (h * 31) / 140;
                vizSolid(chain, x, 232 - h, 10, h, s_ramp[ci]);
                vizSolid(chain, x, 232 - hp, 10, 2, capCol);
            }
            break;
        }

        case 24: {
            /* Modo 24 — Anéis: 3 bass-pulsing rings around screen center. */
            static const int R0[3] = { 36, 68, 104 };
            int p = (bass * 3) >> 4; /* 0..22 px */
            for (int r = 0; r < 3; r++) {
                int pr  = (p * (3 - r)) / 3;
                int rad = R0[r] + pr;
                Pu20Rgb col = (in->skin != 0u)
                    ? s_ramp[((int)((in->frame >> 2) + (uint32_t)(r * 8))) & 31]
                    : in->pal[((in->frame >> 3) + (uint32_t)r) % 6u];
                pu20DrawRing(chain, 160, 120, rad - 1, rad + 1, col, 24);
            }
            break;
        }

        case 25: {
            /* Modo 25 — Túnel: 56 bass-reactive xorshift32 star streaks. */
            uint32_t rng = 0x9E3779B9u ^ (in->frame * 2654435761u);
            if (rng == 0u) rng = 0x9E3779B9u;
            if (!s_starsInit || in->frame == 0u) {
                for (int i = 0; i < 56; i++) {
                    rng ^= rng << 13;
                    rng ^= rng >> 17;
                    rng ^= rng << 15;
                    s_starX[i] = (int16_t)(((int)((rng >> 8) & 0xFFu)) - 128);
                    s_starY[i] = (int16_t)(((int)((rng >> 16) & 0xFFu)) - 128);
                    s_starZ[i] = 256 + ((int)(rng & 0x0FFFu) % 3840);
                    s_starPx[i] = (int16_t)vizClamp(160 + (((int)s_starX[i] << 8) / s_starZ[i]), 0, 319);
                    s_starPy[i] = (int16_t)vizClamp(120 + (((int)s_starY[i] << 8) / s_starZ[i]), 0, 239);
                }
                s_starsInit = 1;
            }

            const int dz = 26 + (bass << 1);
            for (int i = 0; i < 56; i++) {
                s_starZ[i] -= dz;
                bool respawned = false;
                if (s_starZ[i] < 256) {
                    rng ^= rng << 13;
                    rng ^= rng >> 17;
                    rng ^= rng << 15;
                    s_starX[i] = (int16_t)(((int)((rng >> 8) & 0xFFu)) - 128);
                    s_starY[i] = (int16_t)(((int)((rng >> 16) & 0xFFu)) - 128);
                    s_starZ[i] = 4096;
                    respawned = true;
                }
                int sx = vizClamp(160 + (((int)s_starX[i] << 8) / s_starZ[i]), 0, 319);
                int sy = vizClamp(120 + (((int)s_starY[i] << 8) / s_starZ[i]), 0, 239);
                if (respawned) {
                    s_starPx[i] = (int16_t)sx;
                    s_starPy[i] = (int16_t)sy;
                }
                int cidx = vizClamp((4096 - (int)s_starZ[i]) >> 7, 0, 31);
                pu20DrawGradientLine(chain, s_starPx[i], s_starPy[i], s_ramp[cidx >> 1],
                                     sx, sy, s_ramp[cidx], false);
                s_starPx[i] = (int16_t)sx;
                s_starPy[i] = (int16_t)sy;
            }
            break;
        }

        case 26: {
            /* Modo 26 — Fita: filled sinusoidal Gouraud ribbon (31 skewed quads). */
            const int phase = (int)(in->phase % 360u);
            int prevX = 0;
            int prevTop = 120, prevBot = 120;
            for (int i = 0; i < 32; i++) {
                int x    = i * 10;
                int ang1 = (11 * i + phase) % 360;
                int ang2 = (23 * i - 2 * phase + 720) % 360;
                int ci   = 120 + ((pu20SinQ12(ang1) * 36) >> 12) + (((int)s_env[i * 4] * 48) >> 10);
                int ti   = vizClamp(6 + (bass * 20) / 120 + ((pu20SinQ12(ang2) * 4) >> 12), 2, 40);
                int top  = vizClamp(ci - ti, 4, 234);
                int bot  = vizClamp(ci + ti, 6, 236);
                if (i > 0) {
                    Pu20Rgb c0 = s_ramp[i - 1];
                    Pu20Rgb c1 = s_ramp[i];
                    uint32_t *p = allocatePacket(chain, 8);
                    p[0] = gp0_shadedQuad(true, false, false) | gp0_rgb(c0.r, c0.g, c0.b);
                    p[1] = gp0_xy(prevX, prevTop);
                    p[2] = gp0_rgb(c1.r, c1.g, c1.b);
                    p[3] = gp0_xy(x, top);
                    p[4] = gp0_rgb(c0.r, c0.g, c0.b);
                    p[5] = gp0_xy(prevX, prevBot);
                    p[6] = gp0_rgb(c1.r, c1.g, c1.b);
                    p[7] = gp0_xy(x, bot);
                }
                prevX = x;
                prevTop = top;
                prevBot = bot;
            }
            break;
        }
    }
}
