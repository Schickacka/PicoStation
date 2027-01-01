#include "pp_mdec.h"
#include "pm_lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PP_MDEC_HOST_TEST
#include <stdatomic.h>
#include "ps1/cdrom.h"
#include "ps1/gpucmd.h"
#include "ps1/registers.h"
#include "psxproject/cdrom.h"
#include "psxproject/delay.h"
#include "psxproject/irq.h"
#include "psxproject/spu.h"
#include "psxproject/system.h"
#include "gpu.h"
#include "pm_config.h"
#endif

/* ========================================================================= */
/* 1. PS1 MDEC Bitstream (BS v1 / v2 / v3) VLC Decoder                       */
/* ========================================================================= */

typedef struct {
    uint16_t code;
    uint8_t  bits;
    uint8_t  run;
    uint8_t  level;
} AcVlcDef;

/* Complete MPEG-1 Table B.14 (dct_coeff_next) used by PS1 MDEC BS v1/v2/v3.
 * Codes exclude the trailing 1-bit sign (handled immediately after lookup),
 * except EOB (code=0b10, bits=2) and Escape (code=0b000001, bits=6). */
static const AcVlcDef kAcVlcDefs[] = {
    /* 2..6 bits */
    { 0x0003u,  2,  0,  1 }, /* 11s */
    { 0x0003u,  3,  1,  1 }, /* 011s */
    { 0x0004u,  4,  0,  2 }, /* 0100s */
    { 0x0005u,  4,  2,  1 }, /* 0101s */
    { 0x0005u,  5,  0,  3 }, /* 00101s */
    { 0x0007u,  5,  3,  1 }, /* 00111s */
    { 0x0006u,  5,  4,  1 }, /* 00110s */
    { 0x0006u,  6,  1,  2 }, /* 000110s */
    { 0x0007u,  6,  5,  1 }, /* 000111s */
    { 0x0005u,  6,  6,  1 }, /* 000101s */
    { 0x0004u,  6,  7,  1 }, /* 000100s */
    /* 7 bits */
    { 0x0006u,  7,  0,  4 }, /* 0000110s */
    { 0x0004u,  7,  2,  2 }, /* 0000100s */
    { 0x0007u,  7,  8,  1 }, /* 0000111s */
    { 0x0005u,  7,  9,  1 }, /* 0000101s */
    /* 8 bits (prefix 00100xxx) */
    { 0x0026u,  8,  0,  5 },
    { 0x0021u,  8,  0,  6 },
    { 0x0025u,  8,  1,  3 },
    { 0x0024u,  8,  3,  2 },
    { 0x0027u,  8, 10,  1 },
    { 0x0023u,  8, 11,  1 },
    { 0x0022u,  8, 12,  1 },
    { 0x0020u,  8, 13,  1 },
    /* 10 bits (prefix 0000001xxx) */
    { 0x000Au, 10,  0,  7 },
    { 0x000Cu, 10,  1,  4 },
    { 0x000Bu, 10,  2,  3 },
    { 0x000Fu, 10,  4,  2 },
    { 0x0009u, 10,  5,  2 },
    { 0x000Eu, 10, 14,  1 },
    { 0x000Du, 10, 15,  1 },
    { 0x0008u, 10, 16,  1 },
    /* 12 bits (prefix 00000001xxxx) */
    { 0x001Du, 12,  0,  8 },
    { 0x0018u, 12,  0,  9 },
    { 0x0013u, 12,  0, 10 },
    { 0x0010u, 12,  0, 11 },
    { 0x001Bu, 12,  1,  5 },
    { 0x0014u, 12,  2,  4 },
    { 0x001Cu, 12,  3,  3 },
    { 0x0012u, 12,  4,  3 },
    { 0x001Eu, 12,  6,  2 },
    { 0x0015u, 12,  7,  2 },
    { 0x0011u, 12,  8,  2 },
    { 0x001Fu, 12, 17,  1 },
    { 0x001Au, 12, 18,  1 },
    { 0x0019u, 12, 19,  1 },
    { 0x0017u, 12, 20,  1 },
    { 0x0016u, 12, 21,  1 },
    /* 13 bits (prefix 000000001xxxx: codes 0x10..0x1F) */
    { 0x0010u, 13, 10,  2 },
    { 0x0011u, 13,  9,  2 },
    { 0x0012u, 13,  5,  3 },
    { 0x0013u, 13,  3,  4 },
    { 0x0014u, 13,  2,  5 },
    { 0x0015u, 13,  1,  7 },
    { 0x0016u, 13,  1,  6 },
    { 0x0017u, 13,  0, 15 },
    { 0x0018u, 13,  0, 14 },
    { 0x0019u, 13,  0, 13 },
    { 0x001Au, 13,  0, 12 },
    { 0x001Bu, 13, 26,  1 },
    { 0x001Cu, 13, 25,  1 },
    { 0x001Du, 13, 24,  1 },
    { 0x001Eu, 13, 23,  1 },
    { 0x001Fu, 13, 22,  1 },
    /* 14 bits (prefix 0000000001xxxx: codes 0x10..0x1F) */
    { 0x0010u, 14,  0, 31 },
    { 0x0011u, 14,  0, 30 },
    { 0x0012u, 14,  0, 29 },
    { 0x0013u, 14,  0, 28 },
    { 0x0014u, 14,  0, 27 },
    { 0x0015u, 14,  0, 26 },
    { 0x0016u, 14,  0, 25 },
    { 0x0017u, 14,  0, 24 },
    { 0x0018u, 14,  0, 23 },
    { 0x0019u, 14,  0, 22 },
    { 0x001Au, 14,  0, 21 },
    { 0x001Bu, 14,  0, 20 },
    { 0x001Cu, 14,  0, 19 },
    { 0x001Du, 14,  0, 18 },
    { 0x001Eu, 14,  0, 17 },
    { 0x001Fu, 14,  0, 16 },
    /* 15 bits (prefix 00000000001xxxx: codes 0x10..0x1F) */
    { 0x0010u, 15,  0, 40 },
    { 0x0011u, 15,  0, 39 },
    { 0x0012u, 15,  0, 38 },
    { 0x0013u, 15,  0, 37 },
    { 0x0014u, 15,  0, 36 },
    { 0x0015u, 15,  0, 35 },
    { 0x0016u, 15,  0, 34 },
    { 0x0017u, 15,  0, 33 },
    { 0x0018u, 15,  0, 32 },
    { 0x0019u, 15,  1, 14 },
    { 0x001Au, 15,  1, 13 },
    { 0x001Bu, 15,  1, 12 },
    { 0x001Cu, 15,  1, 11 },
    { 0x001Du, 15,  1, 10 },
    { 0x001Eu, 15,  1,  9 },
    { 0x001Fu, 15,  1,  8 },
    /* 16 bits (prefix 000000000001xxxx: codes 0x10..0x1F) */
    { 0x0010u, 16,  1, 18 },
    { 0x0011u, 16,  1, 17 },
    { 0x0012u, 16,  1, 16 },
    { 0x0013u, 16,  1, 15 },
    { 0x0014u, 16,  6,  3 },
    { 0x0015u, 16, 16,  2 },
    { 0x0016u, 16, 15,  2 },
    { 0x0017u, 16, 14,  2 },
    { 0x0018u, 16, 13,  2 },
    { 0x0019u, 16, 12,  2 },
    { 0x001Au, 16, 11,  2 },
    { 0x001Bu, 16, 31,  1 },
    { 0x001Cu, 16, 30,  1 },
    { 0x001Du, 16, 29,  1 },
    { 0x001Eu, 16, 28,  1 },
    { 0x001Fu, 16, 27,  1 },
};

/* Packed 2-level AC lookup tables (built once at init — total ~2.5 KB):
 * Entry format (uint32_t):
 *   bits  0..15 : MDEC RLE halfword ((run << 10) | (signed_level & 0x3FF))
 *                 or 0xFE00 for EOB
 *   bits 16..23 : total bits consumed (including sign bit; 0 = use escape/long)
 *   bits 24..25 : tag (0 = normal, 1 = EOB, 2 = ESCAPE, 3 = LONG > 9 bits) */
#define VLC_TAG_NORMAL (0u << 24)
#define VLC_TAG_EOB    (1u << 24)
#define VLC_TAG_ESCAPE (2u << 24)
#define VLC_TAG_LONG   (3u << 24)

static uint32_t s_acFast[512];  /* 9-bit peek covers all 2..8 bit codes + sign! */
static uint32_t s_acLong10[16]; /* prefix 0000001xxx + s (bits 7..10 -> 4 bits) */
static uint32_t s_acLong12[32]; /* prefix 00000001xxxx + s */
static uint32_t s_acLong13[32]; /* prefix 000000001xxxx + s */
static uint32_t s_acLong14[32]; /* prefix 0000000001xxxx + s */
static uint32_t s_acLong15[32]; /* prefix 00000000001xxxx + s */
static uint32_t s_acLong16[32]; /* prefix 000000000001xxxx + s */
static bool     s_vlcTablesBuilt = false;

static inline uint32_t packVlcEntry(uint8_t run, int level, uint8_t totalBits) {
    uint16_t rle = (uint16_t) (((uint16_t) (run & 0x3Fu) << 10) | ((uint16_t) level & 0x3FFu));
    return (uint32_t) rle | ((uint32_t) totalBits << 16) | VLC_TAG_NORMAL;
}

static void buildVlcTables(void) {
    if (s_vlcTablesBuilt) return;

    memset(s_acFast,   0, sizeof(s_acFast));
    memset(s_acLong10, 0, sizeof(s_acLong10));
    memset(s_acLong12, 0, sizeof(s_acLong12));
    memset(s_acLong13, 0, sizeof(s_acLong13));
    memset(s_acLong14, 0, sizeof(s_acLong14));
    memset(s_acLong15, 0, sizeof(s_acLong15));
    memset(s_acLong16, 0, sizeof(s_acLong16));

    /* Mark 000000xxx (indices 0..7) as LONG */
    for (int i = 0; i < 8; i++) {
        s_acFast[i] = VLC_TAG_LONG;
    }

    /* Mark ESCAPE: 000001xxx (6 bits = 0x01 -> 9-bit indices 0x008..0x00F) */
    for (int i = 8; i < 16; i++) {
        s_acFast[i] = (6u << 16) | VLC_TAG_ESCAPE;
    }

    /* Mark EOB: 10xxxxxxx (2 bits = 0x02 -> 9-bit indices 0x100..0x17F) */
    for (int i = 0x100; i < 0x180; i++) {
        s_acFast[i] = 0xFE00u | (2u << 16) | VLC_TAG_EOB;
    }

    /* Populate all AC codes (excluding the invalid last placeholder entry 0x000F/16) */
    size_t nDefs = sizeof(kAcVlcDefs) / sizeof(kAcVlcDefs[0]);
    for (size_t i = 0; i < nDefs; i++) {
        const AcVlcDef *d = &kAcVlcDefs[i];
        if (d->bits == 16 && d->code < 0x10u) continue;

        for (int sign = 0; sign <= 1; sign++) {
            int lvl = sign ? -(int) d->level : (int) d->level;
            uint8_t totalBits = (uint8_t) (d->bits + 1u);
            uint32_t entry = packVlcEntry(d->run, lvl, totalBits);

            if (totalBits <= 9u) {
                uint32_t prefix = ((uint32_t) d->code << 1) | (uint32_t) sign;
                uint32_t shift  = 9u - totalBits;
                uint32_t base   = prefix << shift;
                uint32_t span   = 1u << shift;
                for (uint32_t k = 0; k < span; k++) {
                    s_acFast[base + k] = entry;
                }
            } else if (d->bits == 10u) {
                uint32_t idx = (((uint32_t) d->code & 7u) << 1) | (uint32_t) sign;
                s_acLong10[idx] = entry;
            } else if (d->bits == 12u) {
                uint32_t idx = (((uint32_t) d->code & 15u) << 1) | (uint32_t) sign;
                s_acLong12[idx] = entry;
            } else if (d->bits == 13u) {
                uint32_t idx = (((uint32_t) d->code & 15u) << 1) | (uint32_t) sign;
                s_acLong13[idx] = entry;
            } else if (d->bits == 14u) {
                uint32_t idx = (((uint32_t) d->code & 15u) << 1) | (uint32_t) sign;
                s_acLong14[idx] = entry;
            } else if (d->bits == 15u) {
                uint32_t idx = (((uint32_t) d->code & 15u) << 1) | (uint32_t) sign;
                s_acLong15[idx] = entry;
            } else if (d->bits == 16u) {
                uint32_t idx = (((uint32_t) d->code & 15u) << 1) | (uint32_t) sign;
                s_acLong16[idx] = entry;
            }
        }
    }

    s_vlcTablesBuilt = true;
}

typedef struct {
    const uint16_t *src;
    const uint16_t *end;
    uint32_t        buf;
    int             bitsLeft;
} BsReader;

static inline void bsRefill(BsReader *r) {
    while (r->bitsLeft <= 16) {
        uint32_t w = 0;
        if (r->src < r->end) {
            /* Aligned fast path (all standard SMJ/STR streams). Odd offsets
             * (IKI with odd GT-ZIP lzSize) must NOT use a halfword load:
             * the R3000 raises an address-error exception on an odd lh. */
            if (((uintptr_t) r->src & 1u) == 0u) {
                uint16_t hw; __builtin_memcpy(&hw, r->src, sizeof(hw)); w = hw;
            } else {
                const uint8_t *p = (const uint8_t *) r->src;
                w = (uint32_t) p[0] | ((uint32_t) p[1] << 8);
            }
            r->src++;
        }
        r->buf |= w << (16 - r->bitsLeft);
        r->bitsLeft += 16;
    }
}

static inline uint32_t bsPeek(BsReader *r, int n) {
    bsRefill(r);
    return r->buf >> (32 - n);
}

static inline void bsDrop(BsReader *r, int n) {
    r->buf <<= n;
    r->bitsLeft -= n;
}

static inline uint32_t bsRead(BsReader *r, int n) {
    uint32_t v = bsPeek(r, n);
    bsDrop(r, n);
    return v;
}

/* BS v3 DC DPCM Huffman decoder (MPEG-1 intra DC luminance/chrominance).
 * `isLuma`: true for Y0..Y3, false for Cr/Cb. */
static inline __attribute__((always_inline)) int bsDecodeV3DcDiff(BsReader *r, bool isLuma) {
    uint32_t peek = bsPeek(r, 9);
    int size = 0;
    int bits = 0;

    if (isLuma) {
        if ((peek >> 7) == 0x0u)      { size = 1; bits = 2; } /* 00 */
        else if ((peek >> 7) == 0x1u) { size = 2; bits = 2; } /* 01 */
        else if ((peek >> 6) == 0x4u) { size = 0; bits = 3; } /* 100 */
        else if ((peek >> 6) == 0x5u) { size = 3; bits = 3; } /* 101 */
        else if ((peek >> 6) == 0x6u) { size = 4; bits = 3; } /* 110 */
        else if ((peek >> 5) == 0xEu) { size = 5; bits = 4; } /* 1110 */
        else if ((peek >> 4) == 0x1Eu){ size = 6; bits = 5; } /* 11110 */
        else if ((peek >> 3) == 0x3Eu){ size = 7; bits = 6; } /* 111110 */
        else if ((peek >> 2) == 0x7Eu){ size = 8; bits = 7; } /* 1111110 */
        else                          { size = 0; bits = 7; }
    } else {
        if ((peek >> 7) == 0x0u)      { size = 0; bits = 2; } /* 00 */
        else if ((peek >> 7) == 0x1u) { size = 1; bits = 2; } /* 01 */
        else if ((peek >> 7) == 0x2u) { size = 2; bits = 2; } /* 10 */
        else if ((peek >> 6) == 0x6u) { size = 3; bits = 3; } /* 110 */
        else if ((peek >> 5) == 0xEu) { size = 4; bits = 4; } /* 1110 */
        else if ((peek >> 4) == 0x1Eu){ size = 5; bits = 5; } /* 11110 */
        else if ((peek >> 3) == 0x3Eu){ size = 6; bits = 6; } /* 111110 */
        else if ((peek >> 2) == 0x7Eu){ size = 7; bits = 7; } /* 1111110 */
        else if ((peek >> 1) == 0xFEu){ size = 8; bits = 8; } /* 11111110 */
        else                          { size = 0; bits = 8; }
    }
    bsDrop(r, bits);

    if (size == 0) return 0;
    int val = (int) bsRead(r, size);
    int half = 1 << (size - 1);
    if (val < half) {
        val -= (1 << size) - 1;
    }
    return val;
}

/* Polyphony Digital GT-ZIP LZSS decompressor for IKI DC/Quant tables
 * (Gran Turismo 1 & 2, Legend of Dragoon, Legend of Legaia, Omega Boost).
 * Decompresses `src` into `dst` (exactly totalBlocks * 2 bytes: high bytes
 * [0..totalBlocks-1] followed by low bytes [totalBlocks..2*totalBlocks-1]). */
static uint8_t s_ikiDcBuf[8192];

static size_t ikiGtZipUncompress(const uint8_t *src, size_t srcLen,
                                 uint8_t *dst, size_t dstLen) {
    size_t sp = 0, dp = 0;
    while (dp < dstLen && sp < srcLen) {
        uint8_t flags = src[sp++];
        for (int bit = 0; bit < 8 && dp < dstLen && sp < srcLen; bit++) {
            if ((flags & (1u << bit)) == 0u) {
                dst[dp++] = src[sp++];
            } else {
                if (sp + 1u >= srcLen) return dp;
                size_t  len = (size_t) src[sp] + 3u;
                uint8_t b1  = src[sp + 1u];
                sp += 2u;
                size_t dist;
                if (b1 & 0x80u) {
                    if (sp >= srcLen) return dp;
                    dist = ((((size_t) (b1 & 0x7Fu)) << 8) | (size_t) src[sp++]) + 1u;
                } else {
                    dist = (size_t) b1 + 1u;
                }
                for (size_t k = 0; k < len && dp < dstLen; k++) {
                    dst[dp] = (dist <= dp) ? dst[dp - dist] : 0u;
                    dp++;
                }
            }
        }
    }
    return dp;
}

/* Decode one PS1 BS frame (v1/v2/v3, FF7 +0x28 camera prefix, Square SMJ, or
 * Polyphony IKI) into MDEC RLE halfwords in `outRle` (capacity `maxOutHalfwords`,
 * MUST be even). Returns 32-bit MDEC words written, or 0 on invalid frame. */
typedef struct {
    BsReader br;
    uint16_t *dst;
    uint16_t *dstEnd;
    uint16_t *outRle;
    size_t maxOutHalfwords;
    int blk;
    int totalBlocks;
    uint16_t qBits;
    uint16_t version;
    uint16_t hdrWords;
    int dcCr, dcCb, dcY;
    bool isIki;
} VlcDec;

static bool vlcDecInit(VlcDec *d, const uint8_t *bsData, size_t bsBytes,
                       uint16_t width, uint16_t height,
                       uint16_t *outRle, size_t maxOutHalfwords) {
    if (!bsData || !outRle || bsBytes < 12u || maxOutHalfwords < 16u) return false;
    buildVlcTables();
    memset(d, 0, sizeof(*d));

    /* BS header (8 bytes):
     *   Standard BS v1/v2/v3: [rleWords, 0x3800, qscale (0..63), version (1..3)]
     *   Polyphony IKI:        [rleWords, 0x3800, width (16..640), height (16..256), lzSize]
     *   Final Fantasy VII:    40-byte (0x28) 3D camera header right before standard BS */
    uint16_t hdrWords = (uint16_t) bsData[0] | ((uint16_t) bsData[1] << 8);
    uint16_t bsMagic  = (uint16_t) bsData[2] | ((uint16_t) bsData[3] << 8);
    uint16_t qscale   = (uint16_t) bsData[4] | ((uint16_t) bsData[5] << 8);
    uint16_t version  = (uint16_t) bsData[6] | ((uint16_t) bsData[7] << 8);

    bool isIki = (bsMagic == 0x3800u && version >= 16u && version <= 256u &&
                  qscale >= 16u && qscale <= 640u && (qscale & 15u) == 0u);

    if (!isIki && (bsMagic != 0x3800u || version < 1u || version > 3u) && bsBytes >= 0x34u) {
        uint16_t altMagic = (uint16_t) bsData[0x2Au] | ((uint16_t) bsData[0x2Bu] << 8);
        uint16_t altVer   = (uint16_t) bsData[0x2Eu] | ((uint16_t) bsData[0x2Fu] << 8);
        if (altMagic == 0x3800u && altVer >= 1u && altVer <= 3u) {
            bsData   += 0x28u;
            bsBytes  -= 0x28u;
            hdrWords  = (uint16_t) bsData[0] | ((uint16_t) bsData[1] << 8);
            bsMagic   = altMagic;
            qscale    = (uint16_t) bsData[4] | ((uint16_t) bsData[5] << 8);
            version   = altVer;
        }
    }

    if (bsMagic != 0x3800u) return false;

    int      totalBlocks = 0;
    uint16_t qBits       = 0u;
    BsReader br;
    br.buf      = 0u;
    br.bitsLeft = 0;

    if (isIki) {
        uint16_t ikiW   = qscale;
        uint16_t ikiH   = version;
        uint16_t lzSize = (uint16_t) bsData[8] | ((uint16_t) bsData[9] << 8);
        if (10u + (size_t) lzSize >= bsBytes) return false;
        totalBlocks = ((int) ((ikiW + 15u) >> 4)) * ((int) ((ikiH + 15u) >> 4)) * 6;
        if (totalBlocks <= 0 || totalBlocks > 4096) return false;
        size_t wantBytes = (size_t) totalBlocks * 2u;
        if (ikiGtZipUncompress(bsData + 10u, lzSize, s_ikiDcBuf, wantBytes) < wantBytes) {
            return false;
        }
        br.src = (const uint16_t *) (bsData + 10u + lzSize);
        br.end = (const uint16_t *) (bsData + (bsBytes & ~1u));
    } else {
        if (version < 1u || version > 3u || qscale > 63u) return false;
        qBits = (uint16_t) ((qscale & 0x3Fu) << 10);
        totalBlocks = ((int) (width >> 4)) * ((int) (height >> 4)) * 6;
        if (totalBlocks <= 0 || totalBlocks > 12000) return false;
        br.src = (const uint16_t *) (bsData + 8u);
        br.end = (const uint16_t *) (bsData + (bsBytes & ~1u));
    }

    d->outRle = outRle;
    d->maxOutHalfwords = maxOutHalfwords;
    d->dst = outRle;
    d->dstEnd = outRle + (maxOutHalfwords - 4u);
    d->blk = 0;
    d->totalBlocks = totalBlocks;
    d->qBits = qBits;
    d->version = version;
    d->hdrWords = hdrWords;
    d->dcCr = 0; d->dcCb = 0; d->dcY = 0;
    d->isIki = isIki;
    d->br = br;
    return true;
}

/* Decode at most maxBlocks macroblocks of an initialized VlcDec. Returns
 * true when the whole frame is decoded (blk == totalBlocks). State lives
 * in *d between calls, so the FS overlap pipeline can interleave slices. */
static bool vlcDecStep(VlcDec *d, int maxBlocks) {
    BsReader br = d->br;
    uint16_t *dst = d->dst;
    uint16_t *dstEnd = d->dstEnd;
    const int totalBlocks = d->totalBlocks;
    const uint16_t qBits = d->qBits;
    const uint16_t version = d->version;
    const bool isIki = d->isIki;
    int dcCr = d->dcCr, dcCb = d->dcCb, dcY = d->dcY;
    int blk = d->blk;
    int steps = 0;
    while (steps < maxBlocks && blk < totalBlocks && dst < dstEnd) {
        /* 1. Decode DC (+ per-block qscale for IKI) */
        uint16_t dcWord;
        if (isIki) {
            dcWord = ((uint16_t) s_ikiDcBuf[blk] << 8)
                   | (uint16_t) s_ikiDcBuf[totalBlocks + blk];
        } else if (version == 3u) {
            int sub = blk % 6;
            if (sub == 0) {
                dcCr += bsDecodeV3DcDiff(&br, false);
                dcWord = (uint16_t) (qBits | (((uint32_t) (int32_t) dcCr << 2) & 0x3FFu));
            } else if (sub == 1) {
                dcCb += bsDecodeV3DcDiff(&br, false);
                dcWord = (uint16_t) (qBits | (((uint32_t) (int32_t) dcCb << 2) & 0x3FFu));
            } else {
                dcY += bsDecodeV3DcDiff(&br, true);
                dcWord = (uint16_t) (qBits | (((uint32_t) (int32_t) dcY << 2) & 0x3FFu));
            }
        } else {
            /* BS v1 / v2: only pad remaining blocks if input bitstream truly ended */
            if (br.src >= br.end && br.bitsLeft < 10) {
                while (blk < totalBlocks && dst < dstEnd) {
                    *dst++ = qBits;
                    *dst++ = 0xFE00u;
                    blk++;
                }
                break;
            }
            /* 10-bit raw signed DC */
            uint32_t dc = bsRead(&br, 10);
            dcWord = (uint16_t) (qBits | (dc & 0x3FFu));
        }
        *dst++ = dcWord;

        /* 2. Decode AC coefficients until EOB (max 63 coeffs per 8x8 block) */
        int coeffCount = 1;
        while (dst < dstEnd) {
            uint32_t p9 = bsPeek(&br, 9);
            uint32_t e  = s_acFast[p9];
            uint32_t tag = e & (3u << 24);

            if (tag == VLC_TAG_NORMAL) {
                uint8_t nbits = (uint8_t) ((e >> 16) & 0xFFu);
                if (nbits == 0u) {
                    /* Invalid bit sequence — terminate block safely */
                    *dst++ = 0xFE00u;
                    break;
                }
                bsDrop(&br, nbits);
                *dst++ = (uint16_t) (e & 0xFFFFu);
                coeffCount += 1 + (int) ((e >> 10) & 0x3Fu);
                if (coeffCount > 64) {
                    *dst++ = 0xFE00u;
                    break;
                }
            } else if (tag == VLC_TAG_EOB) {
                bsDrop(&br, 2);
                *dst++ = 0xFE00u;
                break;
            } else if (tag == VLC_TAG_ESCAPE) {
                bsDrop(&br, 6);
                uint32_t esc = bsRead(&br, 16);
                *dst++ = (uint16_t) esc;
                coeffCount += 1 + (int) ((esc >> 10) & 0x3Fu);
                if (coeffCount > 64) {
                    *dst++ = 0xFE00u;
                    break;
                }
            } else {
                /* VLC_TAG_LONG: 6 or more leading zeroes */
                uint32_t p17 = bsPeek(&br, 17);
                uint32_t le = 0;
                if (p17 & (1u << 10)) {
                    /* 0000001xxx s (11 bits total) */
                    le = s_acLong10[(p17 >> 6) & 0xFu];
                } else if (p17 & (1u << 9)) {
                    /* 00000001xxxx s (13 bits total) */
                    le = s_acLong12[(p17 >> 4) & 0x1Fu];
                } else if (p17 & (1u << 8)) {
                    /* 000000001xxxx s (14 bits total) */
                    le = s_acLong13[(p17 >> 3) & 0x1Fu];
                } else if (p17 & (1u << 7)) {
                    /* 0000000001xxxx s (15 bits total) */
                    le = s_acLong14[(p17 >> 2) & 0x1Fu];
                } else if (p17 & (1u << 6)) {
                    /* 00000000001xxxx s (16 bits total) */
                    le = s_acLong15[(p17 >> 1) & 0x1Fu];
                } else if (p17 & (1u << 5)) {
                    /* 000000000001xxxx s (17 bits total) */
                    le = s_acLong16[p17 & 0x1Fu];
                }

                uint8_t nbits = (uint8_t) ((le >> 16) & 0xFFu);
                if (nbits == 0u) {
                    *dst++ = 0xFE00u;
                    break;
                }
                bsDrop(&br, nbits);
                *dst++ = (uint16_t) (le & 0xFFFFu);
                coeffCount += 1 + (int) ((le >> 10) & 0x3Fu);
                if (coeffCount > 64) {
                    *dst++ = 0xFE00u;
                    break;
                }
            }
        }
        blk++;
        steps++;
    }
    d->br = br;
    d->dst = dst;
    d->blk = blk;
    d->dcCr = dcCr; d->dcCb = dcCb; d->dcY = dcY;
    return blk >= totalBlocks;
}

static uint32_t vlcDecFinish(VlcDec *d) {
    uint16_t *dst = d->dst;
    uint16_t *outRle = d->outRle;
    if (d->blk < d->totalBlocks) return 0;
    size_t minHalfwords = (size_t) d->hdrWords * 2u;
    if (minHalfwords > d->maxOutHalfwords) minHalfwords = d->maxOutHalfwords;
    while ((size_t) (dst - outRle) < minHalfwords) {
        *dst++ = 0xFE00u;
    }
    while (((size_t) (dst - outRle) & 63u) != 0u && (size_t) (dst - outRle) < d->maxOutHalfwords) {
        *dst++ = 0xFE00u;
    }
    d->dst = dst;
    return (uint32_t) ((size_t) (dst - outRle) >> 1);
}

uint32_t ppVlcDecodeFrame(const uint8_t *bsData, size_t bsBytes,
                          uint16_t width, uint16_t height,
                          uint16_t *outRle, size_t maxOutHalfwords) {
    VlcDec d;
    if (!vlcDecInit(&d, bsData, bsBytes, width, height, outRle, maxOutHalfwords)) return 0;
    vlcDecStep(&d, 0x7FFFFFFF);
    return vlcDecFinish(&d);
}

#ifndef PP_MDEC_HOST_TEST

/* ========================================================================= */
/* 1b. Tick instrumentation clock (Timer2, sysclk/8 = 4.2336 MHz)            */
/* ========================================================================= */

/* One-shot Timer2 overflow IRQ (armed in ppMdecInit) extends the 16-bit
 * counter in g_timer2Ext, giving exact microsecond intervals for the
 * VLC/tick measurements below. Read with a consistent high-half retry. */
static uint32_t ppNowTicks(void) {
    uint32_t hi1, hi2, lo;
    do {
        hi1 = g_timer2Ext;
        lo  = TIMER_VALUE(2);
        hi2 = g_timer2Ext;
    } while (hi1 != hi2);
    return (hi1 << 16) | lo;
}

static uint32_t ppTicksToUs(uint32_t ticks) {
    return (uint32_t) (((uint64_t) ticks * 1000000ULL) / 4233600ULL);
}

/* ========================================================================= */
/* 2. Hardware MDEC Tables & Constants                                       */
/* ========================================================================= */

/* Standard PS1 MDEC zigzag quantization table (Luma & Chroma identical) */
static const uint8_t kMdecQuantTable[64] __attribute__((aligned(4))) = {
     2, 16, 16, 19, 16, 19, 22, 22,
    22, 22, 22, 22, 26, 24, 26, 27,
    27, 27, 26, 26, 26, 26, 27, 27,
    27, 29, 29, 29, 34, 34, 34, 29,
    29, 29, 27, 27, 29, 29, 32, 32,
    34, 34, 37, 38, 37, 35, 35, 34,
    35, 38, 38, 40, 40, 40, 48, 48,
    46, 46, 56, 56, 58, 69, 69, 83
};

/* Standard PS1 MDEC IDCT scale table */
static const int16_t kMdecIdctTable[64] __attribute__((aligned(4))) = {
     23170,  23170,  23170,  23170,  23170,  23170,  23170,  23170,
     32138,  27245,  18204,   6392,  -6393, -18205, -27246, -32139,
     30273,  12539, -12540, -30274, -30274, -12540,  12539,  30273,
     27245,  -6393, -32139, -18205,  18204,  32138,   6392, -27246,
     23170, -23171, -23171,  23170,  23170, -23171, -23171,  23170,
     18204, -32139,   6392,  27245, -27246,  -6393,  32138, -18205,
     12539, -30274,  30273, -12540, -12540,  30273, -30274,  12539,
      6392, -18205,  27245, -32139,  32138, -27246,  18204,  -6393
};

/* Free VRAM scratch column for 16bpp PiP slice upload:
 *   x = 896..959, y = 0..255 (TPage tx=14, ty=0, 64x256 16bpp — 100% free
 *   in 640x480i mode: PicoMenu font/logo end at x=767, PU-20 assets start at y=256,
 *   dirty-rect snapshots live in x=960..1023). */
#define PP_MDEC_PIP_VRAM_X  896
#define PP_MDEC_PIP_VRAM_Y  0
#define PP_MDEC_PIP_TPAGE   gp0_page(14, 0, GP0_BLEND_SEMITRANS, GP0_COLOR_16BPP)

/* Ring buffer & decode buffer sizing (dynamically allocated in ppMdecInit) */
#define PP_MDEC_RING_SLOTS    3
#define PP_MDEC_SLOT_BYTES    (PP_MDEC_MAX_CHUNKS * 2040u) /* 48,960 bytes (supports 2016 STR & 2040 SMJ) */
#define PP_MDEC_RLE_HALFWORDS 32768u                       /* 64 KB RLE buffer */
#define PP_MDEC_SLICE_BYTES   (16u * PP_MDEC_MAX_HEIGHT * 3u) /* 12 KB max 24bpp slice */

typedef struct {
    uint8_t *data;
    uint32_t frameNum;
    uint32_t dataBytes;
    uint16_t width;
    uint16_t height;
    volatile bool ready;
} MdecFrameSlot;

static struct {
    bool     inited;
    volatile bool playing;
    volatile bool paused;
    volatile bool eof;
    bool     fullscreen;
    bool     fsWide16;       /* true when fullscreen uses 512/640x240p 16bpp (w > 320) */
    uint16_t fsMaxW;         /* 320 (24bpp), 512 (16bpp) or 640 (16bpp, e.g. FF7 640x192) */
    bool     doubleSpeed;    /* Auto-detected CD-ROM speed: true=2x (150/s), false=1x (75/s) */
    uint8_t  fsBuf;          /* 0 -> y=0, 1 -> y=240 (256 PAL) */
    bool     pendingFsFlip;
    int      pendingFsBaseY;
    int      curDispBaseY;
    uint32_t fsFlipVb;       /* g_vblankCounter captured when the FS flip was armed */
    uint32_t lastInt1Vb;     /* g_vblankCounter captured on the last CD-ROM INT1 */

    /* Tick instrumentation (Timer2 extension, shown on the paused FS OSD) */
    bool     dbgValid;
    uint32_t dbgVlcUs;       /* last ppVlcDecodeFrame duration */
    uint32_t dbgVlcMaxUs;
    uint32_t dbgTickUs;      /* last ppMdecTick render duration */
    uint32_t dbgTickMaxUs;
    uint32_t dbgVbDelta;     /* hardware VBlanks spanned by the last tick */
    uint32_t dbgTickMaxVb;   /* VBlanks spanned by the longest tick */
    uint32_t dbgRingDrops;   /* frames discarded by the INT1 assembler (ring full) */
    uint32_t dbgChunkAborts;/* sectors discarded: chunk/frame mismatch in assembler */
    uint32_t dbgAkaoUnderruns; /* SPU IRQ underrun entries (audible pops) */
    uint32_t dbgAkaoUpFails;   /* upload() entry-wait failures in ppAkaoPump */
    uint32_t dbgAkaoPairs;     /* completed stereo pairs staged by INT1 */
    int      dbgUnderrunBuffered; /* spuBuffered snapshot at last underrun */
    int      dbgUnderrunStaging;  /* ready RAM staging slots at last underrun */
    uint32_t dbgLostSectors;   /* DRQ timeouts + AKAO stage rejects (lost sectors) */
    int      lastPlayError; /* ppMdecPlay failure stage: 1=init/malloc, 2=stream start */

    /* FS overlap pipeline (<=320px 24bpp): VLC of the next frame runs on the
     * CPU while the MDEC uploads the current one, slice by slice. */
    uint16_t *rleBufAlt;     /* second RLE buffer (ping-pong with rleBuf) */
    VlcDec   vlc;            /* stepper state for the in-flight VLC */
    bool     vlcActive;
    bool     mdecBusy;       /* FS slice upload in progress */
    uint16_t *pendBuf;       /* buffer holding the finished VLC result */
    uint16_t *mdecBuf;       /* buffer currently feeding DMA0 */
    uint32_t pendRleWords;
    uint16_t pendW, pendRawH;
    uint32_t vlcAccUs;       /* pure VLC CPU time accumulated for current frame */
    uint32_t frameT0, frameVb0;   /* stamps at VLC init of the pending frame */
    uint32_t mdecT0, mdecVb0;     /* stamps carried into the MDEC phase */
    int      fsCol, fsNumCols, fsFirstCol, fsVisCols, fsOffXhw, fsColHw, fsOffY, fsBaseY, fsRawH;
    int      fsMaxVisW, fsFbH;
    bool     fsOverlapWideScale;
    uint32_t fsOutBlocks;

    uint32_t dbgPipMdecUs;   /* last PiP decode-to-scratch WALL time (startDecode->finish) */
    uint16_t dbgPipDstW, dbgPipDstH; /* last presented PiP quad size (px) */
    uint32_t dbgPipMdecMaxUs;
    uint32_t dbgPipPhaseUs;  /* last PiP wall from VLC init to decode start */
    uint32_t dbgPipPhaseMaxUs;
    uint32_t dbgPresentUs;   /* last ppMdecPresentPip duration */
    uint32_t dbgPresentMaxUs;
    uint32_t pipT0;          /* ppNowTicks at pipStartDecode */
    uint32_t pipVlcDuringUs; /* (legacy) VLC step time while pipBusy */
    bool     sliceSawBusy;   /* DMA1 enable-bit seen since last arm (poll race guard) */

    /* PiP overlap pipeline (same stepper/buffers, decode-to-scratch slices) */
    uint8_t  pipKind;        /* pipFrameBuf source: 1=malloc40 2=malloc20 3=static */
    bool     pipBusy;        /* MDEC -> pipFrameBuf decode in progress */
    int      pipSrcCol;      /* source column currently armed on DMA1 */
    int      pipNumCols, pipColStep;
    uint32_t pipOutBlocks;
    uint32_t dbgVlcRejects;  /* rendered slots rejected before MDEC DMA (bad dims/VLC) */
    uint32_t dbgDma3Timeouts;/* DMA3 spins aborted by timeout in the INT1 paths */

    /* Pending PiP frame (VLC decoded on CPU; MDEC+GPU upload deferred until
     * right after the UI DMA chain finishes inside VBlank!) */
    bool     pendingPipRender;
    uint16_t pendingPipW;
    uint16_t pendingPipH;     /* MDEC-rounded height (multiple of 16) */
    uint16_t pendingPipRawH;  /* Visible height (e.g. 216 for GT2 640x216) */
    uint32_t pendingPipRleWords;
    uint16_t *pipFrameBuf;    /* PSRAM: frame PiP em fatias 16x256 (ate 40 fatias) */
    bool     pipFrameReady;   /* frame ja decodificado no pipFrameBuf */
    uint16_t pipColsCap;      /* colunas alocadas (40 ou fallback 20) */
    uint16_t pipStoredCols;   /* colunas gravadas no frame atual */

    /* Fullscreen 24bpp top-left OSD state */
    char     curLabel[36];
    char     osdText[36];
    bool     osdActive;      /* True while temporary Fullscreen OSD is shown */
    uint32_t osdEndVb;       /* Hardware VBlank counter target (exact 3.0s!) */
    uint8_t  osdClearFrames; /* Remaining frames to clear letterbox OSD trace */

    uint32_t startLba;
    uint32_t endLba;
    uint32_t curLba;
    uint32_t sectorsPerFrame; /* Measured real stride (video + XA) for exact Pause/Resume */
    uint32_t curFrame;
    uint32_t totalFrames;
    uint16_t width;
    uint16_t height;

    /* Streaming ISR assembly state */
    volatile bool cdSectorPending;
    uint32_t hdrBuf[8];
    MdecFrameSlot slots[PP_MDEC_RING_SLOTS];
    volatile int ringWrite;
    volatile int ringRead;
    uint32_t asmFrameNum;
    uint32_t asmLastFrameNum;
    uint16_t asmExpectChunk;
    uint16_t asmTotalChunks;
    uint16_t asmWidth;
    uint16_t asmHeight;
    uint16_t asmChunkStride; /* 2016 for standard STR/IKI, 2040 for Square SMJ */
    uint32_t asmIkiBytes;    /* Exact frame payload size for IKI (0 for STR/SMJ) */
    uint32_t nonStrCount;
    uint32_t sectorsSeen;
    bool     asmActive;

    /* Decode buffers (freed on ppMdecShutdown) */
    uint8_t  *ringRaw;
    uint16_t *rleBuf;
    uint32_t *sliceBuf;
} s_mdec;

/* ========================================================================= */
/* 2b. Square AKAO SPU-ADPCM FMV Audio Streamer (Chrono Cross Disc 1 & 2)    */
/* ========================================================================= */
/* Upper 256 KB of 512 KB SPU RAM (0x40000..0x7FFFF) is 100% free — PicoMenu
 * click/slide SFX live near 0x01010 and reverb volume is 0.
 * Voices 22 (Left) & 23 (Right) are dedicated to AKAO FMV streaming so they
 * never collide with UI SFX voices allocated from channel 0 upward. */
#define PP_AKAO_VOX_L           22
#define PP_AKAO_VOX_R           23
#define PP_AKAO_VOX_MASK        ((1u << PP_AKAO_VOX_L) | (1u << PP_AKAO_VOX_R))
#define PP_AKAO_SPU_BASE        0x40000u
#define PP_AKAO_HALF_STRIDE     0x0700u  /* 1792 bytes (Chrono Cross = 0x690 = 1680) */
#define PP_AKAO_SLOT_STRIDE     0x0E00u  /* 3584 bytes stereo slot */
#define PP_AKAO_SPU_SLOTS       10       /* 35 KB SPU RAM (0.67s @ 15fps) */
#define PP_AKAO_RAM_SLOTS       8        /* 28.7 KB RAM staging ring */
#define PP_AKAO_PREBUF_SLOTS    3        /* 200 ms pre-buffer before KEY_ON */
#define PP_AKAO_SEC_PAYLOAD     2016u    /* 2048 - 32 byte STR header */
#define PP_AKAO_HDR_OFF         0x60u    /* sector +0x80 minus 32-byte STR header */
#define PP_AKAO_DATA_OFF        0xB0u    /* sector +0xD0 minus 32-byte STR header */

typedef struct {
    uint8_t *left;
    uint8_t *right;
    uint16_t size;
    uint16_t pitch;
    volatile bool ready;
} AkaoRamSlot;

static struct {
    uint8_t      *ramRaw;
    uint8_t      *secBuf;
    AkaoRamSlot   ramSlots[PP_AKAO_RAM_SLOTS];
    volatile int  ramWrite;
    volatile int  ramRead;

    /* ISR stereo-pair assembler */
    bool          asmHasLeft;
    uint32_t      asmFrameNum;
    uint16_t      asmSize;
    uint16_t      asmPitch;

    /* SPU RAM ring & IRQ state */
    volatile bool spuPlaying;
    volatile bool irqArmed;
    volatile bool irqIsUnderrun; /* True when IRQ_ADDR is parked on DUMMY_BLOCK_OFFSET */
    volatile int  spuHead;
    volatile int  spuTail;
    volatile int  spuBuffered;
    uint16_t      curPitch;
} s_akao;


static inline uint32_t akaoRd32(const uint8_t *p) {
    return (uint32_t) p[0]
         | ((uint32_t) p[1] << 8)
         | ((uint32_t) p[2] << 16)
         | ((uint32_t) p[3] << 24);
}

static void ppAkaoMuteVoices(void) {
    SPU_FLAG_OFF2 = (uint16_t) (PP_AKAO_VOX_MASK >> 16);
    SPU_CH_VOL_L(PP_AKAO_VOX_L) = 0;
    SPU_CH_VOL_R(PP_AKAO_VOX_L) = 0;
    SPU_CH_VOL_L(PP_AKAO_VOX_R) = 0;
    SPU_CH_VOL_R(PP_AKAO_VOX_R) = 0;
    SPU_CH_FREQ(PP_AKAO_VOX_L)  = 0x1000u;
    SPU_CH_FREQ(PP_AKAO_VOX_R)  = 0x1000u;
    SPU_CH_ADDR(PP_AKAO_VOX_L)  = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
    SPU_CH_ADDR(PP_AKAO_VOX_R)  = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
    SPU_CH_LOOP_ADDR(PP_AKAO_VOX_L) = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
    SPU_CH_LOOP_ADDR(PP_AKAO_VOX_R) = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
    SPU_FLAG_ON2 = (uint16_t) (PP_AKAO_VOX_MASK >> 16);
}

/* Must be called with interrupts disabled (or inside IRQ_SPU handler). */
static void ppAkaoArmIrqLocked(void) {
    if (s_akao.spuBuffered >= 2) {
        int nextHead = (s_akao.spuHead + 1) % PP_AKAO_SPU_SLOTS;
        uint32_t addrL = PP_AKAO_SPU_BASE + (uint32_t) nextHead * PP_AKAO_SLOT_STRIDE;
        uint32_t addrR = addrL + PP_AKAO_HALF_STRIDE;
        SPU_CTRL &= ~SPU_CTRL_IRQ_ENABLE;
        SPU_CH_LOOP_ADDR(PP_AKAO_VOX_L) = (uint16_t) (addrL >> 3);
        SPU_CH_LOOP_ADDR(PP_AKAO_VOX_R) = (uint16_t) (addrR >> 3);
        SPU_IRQ_ADDR = (uint16_t) (addrL >> 3);
        SPU_CTRL |= SPU_CTRL_IRQ_ENABLE;
        s_akao.irqArmed      = true;
        s_akao.irqIsUnderrun = false;
    } else {
        /* Last buffered chunk playing: park LOOP_ADDR *and* SPU_IRQ_ADDR on
         * DUMMY_BLOCK_OFFSET! If a new chunk arrives before this one ends,
         * ppAkaoPump() seamlessly redirects LOOP_ADDR. If an underrun really
         * happens, entering DUMMY_BLOCK_OFFSET fires IRQ_SPU so we cleanly
         * clear spuPlaying and automatically re-KEY_ON when audio resumes! */
        SPU_CTRL &= ~SPU_CTRL_IRQ_ENABLE;
        SPU_CH_LOOP_ADDR(PP_AKAO_VOX_L) = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
        SPU_CH_LOOP_ADDR(PP_AKAO_VOX_R) = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
        SPU_IRQ_ADDR = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
        SPU_CTRL |= SPU_CTRL_IRQ_ENABLE;
        s_akao.irqArmed      = true;
        s_akao.irqIsUnderrun = true;
    }
}

static void ppAkaoStop(void) {
    bool irqWas = disableInterrupts();
    SPU_CTRL &= ~SPU_CTRL_IRQ_ENABLE;
    s_akao.spuPlaying    = false;
    s_akao.irqArmed      = false;
    s_akao.irqIsUnderrun = false;
    s_akao.spuHead       = 0;
    s_akao.spuTail       = 0;
    s_akao.spuBuffered   = 0;
    s_akao.ramWrite      = 0;
    s_akao.ramRead       = 0;
    s_akao.asmHasLeft    = false;
    for (int i = 0; i < PP_AKAO_RAM_SLOTS; i++) {
        s_akao.ramSlots[i].ready = false;
    }
    if (irqWas) enableInterrupts();

    ppAkaoMuteVoices();
}

static bool ppAkaoInit(void) {
    memset(&s_akao, 0, sizeof(s_akao));
    s_akao.ramRaw = (uint8_t *) malloc(PP_AKAO_RAM_SLOTS * PP_AKAO_SLOT_STRIDE);
    s_akao.secBuf = (uint8_t *) malloc(PP_AKAO_SEC_PAYLOAD);
    if (!s_akao.ramRaw || !s_akao.secBuf) {
        if (s_akao.ramRaw) { free(s_akao.ramRaw); s_akao.ramRaw = NULL; }
        if (s_akao.secBuf) { free(s_akao.secBuf); s_akao.secBuf = NULL; }
        return false;
    }
    for (int i = 0; i < PP_AKAO_RAM_SLOTS; i++) {
        s_akao.ramSlots[i].left  = s_akao.ramRaw + ((uint32_t) i * PP_AKAO_SLOT_STRIDE);
        s_akao.ramSlots[i].right = s_akao.ramSlots[i].left + PP_AKAO_HALF_STRIDE;
        s_akao.ramSlots[i].ready = false;
    }
    s_akao.curPitch = 0x1000u;
    return true;
}

static void ppAkaoShutdown(void) {
    ppAkaoStop();
    if (s_akao.ramRaw) { free(s_akao.ramRaw); s_akao.ramRaw = NULL; }
    if (s_akao.secBuf) { free(s_akao.secBuf); s_akao.secBuf = NULL; }
}

bool ppMdecHandleSpuIrq(void) {
    if (!s_akao.spuPlaying) return false;

    /* Acknowledge SPU IRQ by clearing IRQ_ENABLE first (PS1 hardware rule). */
    SPU_CTRL &= ~SPU_CTRL_IRQ_ENABLE;
    s_akao.irqArmed = false;

    {
        int rs = 0;
        for (int i = 0; i < PP_AKAO_RAM_SLOTS; i++) if (s_akao.ramSlots[i].ready) rs++;
        s_mdec.dbgUnderrunStaging = rs;
    }
    if (s_akao.irqIsUnderrun) {
        /* Voices just entered DUMMY_BLOCK_OFFSET (real underrun or EOF).
         * Mark spuPlaying=false so ppAkaoPump() will cleanly re-KEY_ON as soon
         * as fresh AKAO chunks arrive — audio can NEVER stay stuck silent! */
        s_mdec.dbgAkaoUnderruns++;
        s_mdec.dbgUnderrunBuffered = s_akao.spuBuffered;
        s_akao.irqIsUnderrun = false;
        s_akao.spuHead       = s_akao.spuTail;
        s_akao.spuBuffered   = 0;
        s_akao.spuPlaying    = false;
        return true;
    }

    if (s_akao.spuBuffered > 0) {
        s_akao.spuHead = (s_akao.spuHead + 1) % PP_AKAO_SPU_SLOTS;
        s_akao.spuBuffered--;
    }

    if (s_akao.spuBuffered == 0) {
        s_mdec.dbgAkaoUnderruns++;
        s_mdec.dbgUnderrunBuffered = s_akao.spuBuffered;
        SPU_CH_LOOP_ADDR(PP_AKAO_VOX_L) = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
        SPU_CH_LOOP_ADDR(PP_AKAO_VOX_R) = (uint16_t) (DUMMY_BLOCK_OFFSET >> 3);
        s_akao.spuPlaying = false;
        return true;
    }

    ppAkaoArmIrqLocked();
    return true;
}

/* Sanitize a chunk of 16-byte SPU-ADPCM blocks so no interior block prematurely
 * loops or overwrites LOOP_ADDR, and the final block jumps cleanly via 0x03. */
static void ppAkaoFixChunkFlags(uint8_t *buf, uint16_t sz) {
    if (sz < 16u) return;
    for (uint16_t off = 0; off + 16u < sz; off += 16u) {
        buf[off + 1u] = 0x02u; /* LOOP_SUSTAIN only */
    }
    buf[sz - 15u] = 0x03u;     /* LOOP_END | LOOP_SUSTAIN on final block */
}

/* Drain SPU's internal 64-byte DMA write FIFO with IRQs enabled before issuing
 * the next upload(), preventing truncation of the trailing 0x03 LOOP_END block. */
static inline void ppAkaoWaitSpuFifo(void) {
    for (int w = 0; w < 2000 && (SPU_STAT & SPU_STAT_BUSY); w++) {
        __asm__ volatile("");
    }
    delayMicroseconds(60);
}

static void ppAkaoPump(void) {
    if (!s_akao.ramRaw) return;

    /* Drain staged stereo ADPCM pairs into SPU RAM via DMA4, always keeping
     * >= 2 free SPU slots so spuTail NEVER overlaps spuHead or SPU_IRQ_ADDR! */
    while (s_akao.ramSlots[s_akao.ramRead].ready) {
        if (s_akao.spuBuffered >= PP_AKAO_SPU_SLOTS - 2) {
            break;
        }

        atomic_signal_fence(memory_order_acquire);
        AkaoRamSlot *slot = &s_akao.ramSlots[s_akao.ramRead];
        uint16_t sz    = slot->size;
        uint16_t pitch = slot->pitch;

        ppAkaoFixChunkFlags(slot->left,  sz);
        ppAkaoFixChunkFlags(slot->right, sz);

        uint32_t addrL = PP_AKAO_SPU_BASE + (uint32_t) s_akao.spuTail * PP_AKAO_SLOT_STRIDE;
        uint32_t addrR = addrL + PP_AKAO_HALF_STRIDE;

        /* Wrap each SPU DMA4 upload with IRQs masked so an SPU IRQ can NEVER
         * race with upload()'s read-modify-write of SPU_CTRL!
         * IMPORTANT: Do NOT clear SPU_CTRL_XFER_BITMASK immediately after DMA4
         * finishes — the SPU's internal 64-byte write FIFO is still draining
         * the final 4 ADPCM blocks to SPU RAM! Clearing it prematurely truncates
         * the end of every chunk and causes 15 Hz crackling on real PU-8 hardware! */
        bool irqWas = disableInterrupts();
        if (upload(addrL, slot->left,  sz, true) == 0) s_mdec.dbgAkaoUpFails++;
        if (irqWas) enableInterrupts();
        ppAkaoWaitSpuFifo();

        irqWas = disableInterrupts();
        if (upload(addrR, slot->right, sz, true) == 0) s_mdec.dbgAkaoUpFails++;
        if (irqWas) enableInterrupts();
        ppAkaoWaitSpuFifo();

        s_akao.curPitch = pitch;
        s_akao.ramRead  = (s_akao.ramRead + 1) % PP_AKAO_RAM_SLOTS;
        atomic_signal_fence(memory_order_release);
        slot->ready = false;

        irqWas = disableInterrupts();
        s_akao.spuTail = (s_akao.spuTail + 1) % PP_AKAO_SPU_SLOTS;
        s_akao.spuBuffered++;
        if (s_akao.spuPlaying && (!s_akao.irqArmed || s_akao.irqIsUnderrun) && s_akao.spuBuffered >= 2) {
            ppAkaoArmIrqLocked();
        }
        if (irqWas) enableInterrupts();
    }

    /* Pre-buffer 3 stereo chunks (~200 ms) before KEY_ON so VLC/VBlank
     * jitter can never starve the SPU voices! */
    if (!s_akao.spuPlaying && s_akao.spuBuffered >= PP_AKAO_PREBUF_SLOTS) {
        uint32_t addrL = PP_AKAO_SPU_BASE + (uint32_t) s_akao.spuHead * PP_AKAO_SLOT_STRIDE;
        uint32_t addrR = addrL + PP_AKAO_HALF_STRIDE;
        uint16_t pitch = s_akao.curPitch ? s_akao.curPitch : 0x1000u;

        /* Ensure SPU master volume & unmute are active */
        SPU_MASTER_VOL_L = 0x3FFF;
        SPU_MASTER_VOL_R = 0x3FFF;
        SPU_CTRL |= SPU_CTRL_ENABLE | SPU_CTRL_UNMUTE;

        SPU_CH_VOL_L(PP_AKAO_VOX_L) = 0x3FFF;
        SPU_CH_VOL_R(PP_AKAO_VOX_L) = 0x0000;
        SPU_CH_VOL_L(PP_AKAO_VOX_R) = 0x0000;
        SPU_CH_VOL_R(PP_AKAO_VOX_R) = 0x3FFF;
        SPU_CH_FREQ(PP_AKAO_VOX_L)  = pitch;
        SPU_CH_FREQ(PP_AKAO_VOX_R)  = pitch;
        SPU_CH_ADSR1(PP_AKAO_VOX_L) = 0x00FF;
        SPU_CH_ADSR2(PP_AKAO_VOX_L) = 0x0000;
        SPU_CH_ADSR1(PP_AKAO_VOX_R) = 0x00FF;
        SPU_CH_ADSR2(PP_AKAO_VOX_R) = 0x0000;
        SPU_CH_ADDR(PP_AKAO_VOX_L)  = (uint16_t) (addrL >> 3);
        SPU_CH_ADDR(PP_AKAO_VOX_R)  = (uint16_t) (addrR >> 3);

        SPU_FLAG_ON2 = (uint16_t) (PP_AKAO_VOX_MASK >> 16);

        /* Real PS1 hardware rule (CXD2922Q): KEY_ON overwrites SPU_CH_LOOP_ADDR
         * with SPU_CH_ADDR on the next 44.1 kHz tick (~23 us). Wait 100 us
         * before programming LOOP_ADDR to the next ring slot! */
        delayMicroseconds(100);

        bool irqWas = disableInterrupts();
        s_akao.spuPlaying = true;
        ppAkaoArmIrqLocked();
        if (irqWas) enableInterrupts();
    }
}

/* ========================================================================= */
/* 3. Low-level Hardware Helpers (MDEC, GPU, CD-ROM XA)                      */
/* ========================================================================= */

static void mdecWaitIdle(void) {
    for (int t = 0; t < 200000; t++) {
        if ((MDEC1 & MDEC_STAT_BUSY) == 0u) return;
    }
}

static void mdecInitHardware(void) {
    /* Enable MDEC_IN (DMA0), MDEC_OUT (DMA1), GPU (DMA2) and CDROM (DMA3) */
    DMA_DPCR |= DMA_DPCR_CH_ENABLE(DMA_MDEC_IN)
              | DMA_DPCR_CH_ENABLE(DMA_MDEC_OUT)
              | DMA_DPCR_CH_ENABLE(DMA_GPU)
              | DMA_DPCR_CH_ENABLE(DMA_CDROM);
    DMA_DPCR = (DMA_DPCR & ~0x000FF000u) | 0x00088000u;

    DMA_CHCR(DMA_MDEC_IN)  = 0;
    DMA_CHCR(DMA_MDEC_OUT) = 0;

    /* Reset MDEC */
    MDEC1 = MDEC_CTRL_RESET;
    mdecWaitIdle();

    /* Load Luma + Chroma Quantization Tables via MDEC0 FIFO */
    MDEC0 = MDEC_CMD_OP_SET_QUANT_TABLE | MDEC_CMD_USE_CHROMA;
    const uint32_t *qw = (const uint32_t *) kMdecQuantTable;
    for (int i = 0; i < 16; i++) MDEC0 = qw[i]; /* Luma (64 bytes) */
    for (int i = 0; i < 16; i++) MDEC0 = qw[i]; /* Chroma (64 bytes) */
    mdecWaitIdle();

    /* Load IDCT Scale Table via MDEC0 FIFO */
    MDEC0 = MDEC_CMD_OP_SET_IDCT_TABLE;
    const uint32_t *iw = (const uint32_t *) kMdecIdctTable;
    for (int i = 0; i < 32; i++) MDEC0 = iw[i];
    mdecWaitIdle();

    /* Enable DMA0 (IN) and DMA1 (OUT) requests on MDEC */
    MDEC1 = MDEC_CTRL_DMA_IN | MDEC_CTRL_DMA_OUT;
}

static void mdecEnableXaAudio(void) {
    /* Route CD/XA audio through SPU mixer (matches GameShark CDX 0x801621B4) */
    SPU_MASTER_VOL_L = 0x3FFF;
    SPU_MASTER_VOL_R = 0x3FFF;
    SPU_CDDA_VOL_L   = 0x5FFF;
    SPU_CDDA_VOL_R   = 0x5FFF;
    SPU_CTRL         = SPU_CTRL_ENABLE | SPU_CTRL_UNMUTE | SPU_CTRL_CDDA;

    CDROM_ADDRESS = 2;
    CDROM_ATV0    = 0x80;
    CDROM_ATV1    = 0x00;
    CDROM_ADDRESS = 3;
    CDROM_ATV2    = 0x80;
    CDROM_ATV3    = 0x00;
    CDROM_ADPCTL  = CDROM_ADPCTL_CHNGATV;
    CDROM_ADDRESS = 0;
}

static void mdecMuteXaAudio(void) {
    SPU_CDDA_VOL_L = 0;
    SPU_CDDA_VOL_R = 0;
}

static void mdecDmaUploadVram(const void *src, int x, int y, int wHalfwords, int hLines) {
    waitForGP0Ready();
    waitForDMADone();

    GPU_GP1 = gp1_dmaRequestMode(GP1_DREQ_GP0_WRITE);
    GPU_GP0 = gp0_vramWrite();
    GPU_GP0 = gp0_xy(x, y);
    GPU_GP0 = gp0_xy(wHalfwords, hLines);

    uint32_t totalWords = ((uint32_t) wHalfwords * (uint32_t) hLines) >> 1;
    uint32_t bsize = 16u;
    uint32_t blocks = totalWords / bsize;
    if (blocks * bsize != totalWords) {
        /* Fallback for non-16-word-multiple widths */
        bsize = 4u;
        blocks = totalWords / bsize;
    }

    DMA_MADR(DMA_GPU) = (uint32_t) src;
    DMA_BCR(DMA_GPU)  = bsize | (blocks << 16);
    DMA_CHCR(DMA_GPU) = DMA_CHCR_WRITE | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
    waitForDMADone();
    waitForGP0Ready();
}

static void mdecDrawScratchQuad(int dstX0, int dstX1, int dstY0, int dstY1,
                                int srcW, int srcH,
                                int clipX0, int clipY0, int clipX1, int clipY1,
                                int restoreW, int restoreH) {
    waitForGP0Ready();

    /* Flush GPU texture cache because we reuse VRAM (896..959, 0) per 4-col batch.
     * Keep GP0 writes strictly <= 12 words between waitForGP0Ready() barriers
     * and ALWAYS keep unlockFB=true (GP0 E1h bit 10 = 1) for 480i! */
    GPU_GP0 = gp0_flushCache();
    GPU_GP0 = gp0_texpage(PP_MDEC_PIP_TPAGE, false, true);
    GPU_GP0 = gp0_fbOffset1(clipX0, clipY0);
    GPU_GP0 = gp0_fbOffset2(clipX1, clipY1);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    waitForGP0Ready();

    int quadW = dstX1 - dstX0;
    int quadH = dstY1 - dstY0;
    uint8_t uMax = (uint8_t) ((quadW <= srcW) ? srcW : (srcW - 1));
    uint8_t vMax = (srcH > 255) ? 255u
                                : (uint8_t) ((quadH < srcH) ? srcH : (srcH - 1));
    GPU_GP0 = gp0_quad(true, false) | gp0_rgb(0x80, 0x80, 0x80);
    GPU_GP0 = gp0_xy(dstX0, dstY0);
    GPU_GP0 = gp0_uv(0, 0, 0);
    GPU_GP0 = gp0_xy(dstX1, dstY0);
    GPU_GP0 = gp0_uv(uMax, 0, PP_MDEC_PIP_TPAGE);
    GPU_GP0 = gp0_xy(dstX0, dstY1);
    GPU_GP0 = gp0_uv(0, vMax, 0);
    GPU_GP0 = gp0_xy(dstX1, dstY1);
    GPU_GP0 = gp0_uv(uMax, vMax, 0);
    waitForGP0Ready();

    GPU_GP0 = gp0_texpage(0, false, true);
    GPU_GP0 = gp0_fbOffset1(0, 0);
    GPU_GP0 = gp0_fbOffset2(restoreW - 1, restoreH - 1);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    waitForGP0Ready();
}

static inline uint16_t mdecTargetFsW(uint16_t w) {
    /* Use 512x240p 16bpp for ALL w > 320 (Syphon Filter 512x160, FF7 640x192,
     * GT2 640x216/224)! Never switch to 640x240p progressive (13.4 MHz dotclock
     * triggers HDMI mod re-sync/blackout on PU-8); w > 512 is cleanly scaled
     * 640 -> 512 via GPU textured quads into the hidden 512x240p backbuffer! */
    return (w > 320u) ? 512u : 320u;
}

static void mdecSetFullscreenVideoMode(void) {
    bool isPal  = (GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL;
    int  fbH    = isPal ? 256 : 240;
    uint16_t maxW = mdecTargetFsW(s_mdec.width);
    bool wide16 = (maxW > 320u);
    s_mdec.fsWide16 = wide16;
    s_mdec.fsMaxW   = maxW;

    GPU_GP1 = gp1_dispBlank(true);
    waitForDMADone();
    waitForGP0Ready();

    /* Switch to non-interlaced 320x240p 24bpp (w <= 320), 512x240p 16bpp
     * (320 < w <= 512, e.g. Syphon Filter 2/3 512x160), or 640x240p 16bpp
     * (w > 512, e.g. FF7 Disc 3 640x192) — ALL keep VRAM x >= 640 untouched! */
    GP1HorizontalRes hRes = (maxW >= 640u) ? GP1_HRES_640
                          : (maxW >= 512u) ? GP1_HRES_512
                                           : GP1_HRES_320;
    int resW   = (int) maxW;
    int clearW = wide16 ? (int) maxW : 480;
    int offX   = (resW * (int) gp1_clockMultiplierH(hRes)) / 2;
    int offY   = (fbH / (int) gp1_clockDividerV(GP1_VRES_256)) / 2;

    GPU_GP1 = gp1_fbRangeH(0x760 - offX, 0x760 + offX);
    GPU_GP1 = gp1_fbRangeV((isPal ? 0xA3 : 0x88) - offY,
                           (isPal ? 0xA3 : 0x88) + offY);
    GPU_GP1 = gp1_fbMode(hRes, GP1_VRES_256,
                         isPal ? GP1_MODE_PAL : GP1_MODE_NTSC,
                         false, wide16 ? GP1_COLOR_16BPP : GP1_COLOR_24BPP);
    GPU_GP1 = gp1_fbOffset(0, 0);
    GPU_GP0 = gp0_texpage(0, false, true);
    waitForGP0Ready();

    /* Clear both vertical buffers (y=0..fbH-1 and y=fbH..2*fbH-1).
     * Never touches x>=640 where PicoMenu & PU-20 VRAM textures live! */
    GPU_GP0 = gp0_vramFill();
    GPU_GP0 = gp0_xy(0, 0);
    GPU_GP0 = gp0_xy(clearW, fbH);
    waitForGP0Ready();

    GPU_GP0 = gp0_vramFill();
    GPU_GP0 = gp0_xy(0, fbH);
    GPU_GP0 = gp0_xy(clearW, fbH);
    waitForGP0Ready();

    GPU_GP1 = gp1_dispBlank(false);
    /* Start displaying y=0 while the first decoded fullscreen frame renders
     * strictly into the hidden backbuffer y=fbH (zero first-frame tear!). */
    s_mdec.fsBuf        = 1;
    s_mdec.curDispBaseY = 0;
}

/* ========================================================================= */
/* 3b. Fullscreen 24-bit True Color Top-Left OSD (zero extra RAM: reuses     */
/*     sliceBuf — 208x16x3 = 9,984 bytes <= 12,288 bytes!)                   */
/* ========================================================================= */

#define PP_OSD_X_PX   12
#define PP_OSD_X_HW   18   /* 12 * 3 / 2 */
#define PP_OSD_Y_PX   10
#define PP_OSD_W_PX   208
#define PP_OSD_W_HW   312  /* 208 * 3 / 2 (divisible by 16 words for DMA2) */
#define PP_OSD_H_PX   16

/* Compact 5x7 uppercase/digit/symbol font (5 bytes per glyph, LSB = top row) */
static const uint8_t *osdGlyph5x7(char ch) {
    static const uint8_t kSpace[5] = { 0x00,0x00,0x00,0x00,0x00 };
    static const uint8_t kDot[5]   = { 0x00,0x60,0x60,0x00,0x00 };
    static const uint8_t kDash[5]  = { 0x08,0x08,0x08,0x08,0x08 };
    static const uint8_t kUnder[5] = { 0x40,0x40,0x40,0x40,0x40 };
    static const uint8_t kSlash[5] = { 0x20,0x10,0x08,0x04,0x02 };
    static const uint8_t kColon[5] = { 0x00,0x36,0x36,0x00,0x00 };
    static const uint8_t kLParen[5]= { 0x00,0x1C,0x22,0x41,0x00 };
    static const uint8_t kRParen[5]= { 0x00,0x41,0x22,0x1C,0x00 };
    static const uint8_t kDigits[10][5] = {
        { 0x3E,0x51,0x49,0x45,0x3E }, /* 0 */
        { 0x00,0x42,0x7F,0x40,0x00 }, /* 1 */
        { 0x42,0x61,0x51,0x49,0x46 }, /* 2 */
        { 0x21,0x41,0x45,0x4B,0x31 }, /* 3 */
        { 0x18,0x14,0x12,0x7F,0x10 }, /* 4 */
        { 0x27,0x45,0x45,0x45,0x39 }, /* 5 */
        { 0x3C,0x4A,0x49,0x49,0x30 }, /* 6 */
        { 0x01,0x71,0x09,0x05,0x03 }, /* 7 */
        { 0x36,0x49,0x49,0x49,0x36 }, /* 8 */
        { 0x06,0x49,0x49,0x29,0x1E }  /* 9 */
    };
    static const uint8_t kAlpha[26][5] = {
        { 0x7E,0x11,0x11,0x11,0x7E }, /* A */
        { 0x7F,0x49,0x49,0x49,0x36 }, /* B */
        { 0x3E,0x41,0x41,0x41,0x22 }, /* C */
        { 0x7F,0x41,0x41,0x22,0x1C }, /* D */
        { 0x7F,0x49,0x49,0x49,0x41 }, /* E */
        { 0x7F,0x09,0x09,0x09,0x01 }, /* F */
        { 0x3E,0x41,0x49,0x49,0x7A }, /* G */
        { 0x7F,0x08,0x08,0x08,0x7F }, /* H */
        { 0x00,0x41,0x7F,0x41,0x00 }, /* I */
        { 0x20,0x40,0x41,0x3F,0x01 }, /* J */
        { 0x7F,0x08,0x14,0x22,0x41 }, /* K */
        { 0x7F,0x40,0x40,0x40,0x40 }, /* L */
        { 0x7F,0x02,0x0C,0x02,0x7F }, /* M */
        { 0x7F,0x04,0x08,0x10,0x7F }, /* N */
        { 0x3E,0x41,0x41,0x41,0x3E }, /* O */
        { 0x7F,0x09,0x09,0x09,0x06 }, /* P */
        { 0x3E,0x41,0x51,0x21,0x5E }, /* Q */
        { 0x7F,0x09,0x19,0x29,0x46 }, /* R */
        { 0x46,0x49,0x49,0x49,0x31 }, /* S */
        { 0x01,0x01,0x7F,0x01,0x01 }, /* T */
        { 0x3F,0x40,0x40,0x40,0x3F }, /* U */
        { 0x1F,0x20,0x40,0x20,0x1F }, /* V */
        { 0x3F,0x40,0x38,0x40,0x3F }, /* W */
        { 0x63,0x14,0x08,0x14,0x63 }, /* X */
        { 0x07,0x08,0x70,0x08,0x07 }, /* Y */
        { 0x61,0x51,0x49,0x45,0x43 }  /* Z */
    };
    if (ch >= 'a' && ch <= 'z') ch = (char) (ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return kAlpha[ch - 'A'];
    if (ch >= '0' && ch <= '9') return kDigits[ch - '0'];
    if (ch == '.') return kDot;
    if (ch == '-') return kDash;
    if (ch == '_') return kUnder;
    if (ch == '/') return kSlash;
    if (ch == ':') return kColon;
    if (ch == '(') return kLParen;
    if (ch == ')') return kRParen;
    return kSpace;
}

static inline void osdPutPx(uint8_t *buf, int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (x < 0 || x >= PP_OSD_W_PX || y < 0 || y >= PP_OSD_H_PX) return;
    if (s_mdec.fsWide16) {
        uint16_t *p16 = (uint16_t *) buf;
        p16[y * PP_OSD_W_PX + x] = (uint16_t) (((r >> 3) & 0x1Fu)
                                             | (((g >> 3) & 0x1Fu) << 5)
                                             | (((b >> 3) & 0x1Fu) << 10)
                                             | 0x8000u);
    } else {
        int idx = (y * PP_OSD_W_PX + x) * 3;
        buf[idx + 0] = r;
        buf[idx + 1] = g;
        buf[idx + 2] = b;
    }
}

static void osdDrawString(uint8_t *buf, int x, int y, const char *s,
                          uint8_t r, uint8_t g, uint8_t b) {
    for (; *s && x + 5 < PP_OSD_W_PX - 4; s++, x += 6) {
        const uint8_t *g5 = osdGlyph5x7(*s);
        for (int col = 0; col < 5; col++) {
            uint8_t bits = g5[col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1u << row)) {
                    osdPutPx(buf, x + col + 1, y + row + 1, 0, 0, 0);
                    osdPutPx(buf, x + col,     y + row,     r, g, b);
                }
            }
        }
    }
}

static void mdecUploadFsOsd(int baseY, bool pausedStyle, const char *text) {
    if (!s_mdec.sliceBuf) return;
    uint8_t *buf = (uint8_t *) s_mdec.sliceBuf;

    /* Fill dark indigo background + consistent 1px PU-20 border */
    uint8_t br =  96u;
    uint8_t bg = 112u;
    uint8_t bb = 224u;

    for (int y = 0; y < PP_OSD_H_PX; y++) {
        bool edgeY = (y == 0 || y == PP_OSD_H_PX - 1);
        for (int x = 0; x < PP_OSD_W_PX; x++) {
            bool edge = edgeY || (x == 0 || x == PP_OSD_W_PX - 1);
            osdPutPx(buf, x, y,
                     edge ? br : 12u,
                     edge ? bg : 16u,
                     edge ? bb : 44u);
        }
    }

    if (pausedStyle) {
        /* Crisp 2-bar Pause icon (||) in bright gold */
        for (int row = 0; row < 7; row++) {
            osdPutPx(buf, 6,  4 + row, 255, 220, 80);
            osdPutPx(buf, 7,  4 + row, 255, 220, 80);
            osdPutPx(buf, 10, 4 + row, 255, 220, 80);
            osdPutPx(buf, 11, 4 + row, 255, 220, 80);
        }
        osdDrawString(buf, 17, 4, pmLangCurrent() == PM_LANG_NL ? "PAUZE" :
                      pmLangCurrent() == 0 ? "PAUSED" : "PAUSADO", 255, 228, 96);
#if PP_MDEC_DEBUG_OSD
        if (s_mdec.dbgValid) {
            /* Test-build instrumentation (peak values since play started):
             * U = underruns, X = lost sectors, D = ring drops, C = chunk aborts,
             * P = AKAO pairs, S = staging ready at underrun. */
            char dbg[40];
            if (ppMdecDbgStats(dbg, sizeof(dbg))) {
                osdDrawString(buf, 65, 4, dbg, 210, 220, 255);
            }
        } else if (text && text[0]) {
            osdDrawString(buf, 65, 4, text, 210, 220, 255);
        }
#else
        if (text && text[0]) {
            osdDrawString(buf, 65, 4, text, 210, 220, 255);
        }
#endif
    } else {
        /* Crisp Play triangle icon (>) in bright cyan */
        for (int row = 0; row < 7; row++) {
            int span = (row <= 3) ? (row + 1) : (7 - row);
            for (int dx = 0; dx < span; dx++) {
                osdPutPx(buf, 6 + dx, 4 + row, 96, 236, 255);
            }
        }
        if (text && text[0]) {
            osdDrawString(buf, 15, 4, text, 255, 255, 255);
        }
    }

    if (s_mdec.fsWide16) {
        mdecDmaUploadVram(buf, PP_OSD_X_PX, baseY + PP_OSD_Y_PX, PP_OSD_W_PX, PP_OSD_H_PX);
    } else {
        mdecDmaUploadVram(buf, PP_OSD_X_HW, baseY + PP_OSD_Y_PX, PP_OSD_W_HW, PP_OSD_H_PX);
    }
}

static void mdecClearFsOsdArea(int baseY) {
    if (!s_mdec.sliceBuf) return;
    if (s_mdec.fsWide16) {
        memset(s_mdec.sliceBuf, 0, PP_OSD_W_PX * PP_OSD_H_PX * 2u);
        mdecDmaUploadVram(s_mdec.sliceBuf, PP_OSD_X_PX, baseY + PP_OSD_Y_PX, PP_OSD_W_PX, PP_OSD_H_PX);
    } else {
        memset(s_mdec.sliceBuf, 0, PP_OSD_W_PX * PP_OSD_H_PX * 3u);
        mdecDmaUploadVram(s_mdec.sliceBuf, PP_OSD_X_HW, baseY + PP_OSD_Y_PX, PP_OSD_W_HW, PP_OSD_H_PX);
    }
}

static void mdecRestore640iVideoMode(void) {
    bool isPal = (GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL;

    GPU_GP1 = gp1_dispBlank(true);
    waitForDMADone();
    waitForGP0Ready();

    /* Still in 240p non-interlaced here: clear full 640x480 VRAM cleanly */
    GPU_GP0 = gp0_texpage(0, false, true);
    GPU_GP0 = gp0_vramFill() | gp0_rgb(0, 0, 32);
    GPU_GP0 = gp0_xy(0, 0);
    GPU_GP0 = gp0_xy(640, 240);
    waitForGP0Ready();

    GPU_GP0 = gp0_vramFill() | gp0_rgb(0, 0, 32);
    GPU_GP0 = gp0_xy(0, 240);
    GPU_GP0 = gp0_xy(640, 240);
    waitForGP0Ready();

    int offX = (640 * (int) gp1_clockMultiplierH(GP1_HRES_640)) / 2;
    int offY = (480 / (int) gp1_clockDividerV(GP1_VRES_512)) / 2;

    GPU_GP1 = gp1_fbRangeH(0x760 - offX, 0x760 + offX);
    GPU_GP1 = gp1_fbRangeV((isPal ? 0xA3 : 0x88) - offY,
                           (isPal ? 0xA3 : 0x88) + offY);
    GPU_GP1 = gp1_fbMode(GP1_HRES_640, GP1_VRES_512,
                         isPal ? GP1_MODE_PAL : GP1_MODE_NTSC,
                         true, GP1_COLOR_16BPP);
    GPU_GP1 = gp1_fbOffset(0, 0);
    GPU_GP0 = gp0_texpage(0, false, true);
    GPU_GP0 = gp0_fbOffset1(0, 0);
    GPU_GP0 = gp0_fbOffset2(639, 479);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    waitForGP0Ready();
    GPU_GP1 = gp1_dispBlank(false);
}

/* ========================================================================= */
/* 4. CD-ROM INT1 Streaming ISR                                              */
/* ========================================================================= */

static void ppMdecDiscardSector(void) {
    CDROM_ADDRESS = 0;
    CDROM_HCHPCTL = 0;
}

/* Shared ISR helper: DMA3 2016 remaining bytes of an AKAO audio sector and
 * stage the stereo Left/Right pair into s_akao.ramSlots.
 *   Chrono Cross (0x0160/0x0x00..01): hdrOff=0x60, dataOff=0xB0
 *   FF8 / FF9   (SMN\x01 / SMR\x01):  hdrOff=0xE0, dataOff=0x150 */
static void ppAkaoStageFromCdDma(uint16_t acidx, uint32_t afnum,
                                 uint32_t hdrOff, uint32_t dataOff) {
    DMA_MADR(DMA_CDROM) = (uint32_t) s_akao.secBuf;
    DMA_BCR(DMA_CDROM)  = 504u; /* 2016 bytes */
    DMA_CHCR(DMA_CDROM) = DMA_CHCR_ENABLE | DMA_CHCR_TRIGGER;
    {
        int t = 0;
        while ((DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) && t < 200000) {
            __asm__ volatile("");
            t++;
        }
        if (DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) {
            /* DMA3 never finished: abort this audio sector instead of
             * hanging the INT1 path (and every other interrupt) forever. */
            DMA_CHCR(DMA_CDROM) = 0;
            s_mdec.dbgDma3Timeouts++;
            s_akao.asmHasLeft = false;
            return;
        }
    }

    if (akaoRd32(s_akao.secBuf + hdrOff) != 0x4F414B41u) { s_mdec.dbgLostSectors++; return; }

    uint32_t pitch = akaoRd32(s_akao.secBuf + hdrOff + 0x1Cu);
    uint32_t sz    = akaoRd32(s_akao.secBuf + hdrOff + 0x20u);
    if (sz < 16u || sz > PP_AKAO_HALF_STRIDE || (sz & 15u) != 0u ||
        (dataOff + sz) > PP_AKAO_SEC_PAYLOAD) {
        s_mdec.dbgLostSectors++;
        return;
    }
    if (pitch < 0x0200u || pitch > 0x3FFFu) pitch = 0x1000u;

    AkaoRamSlot *aslot = &s_akao.ramSlots[s_akao.ramWrite];
    if (acidx == 0u) {
        if (!aslot->ready) {
            memcpy(aslot->left, s_akao.secBuf + dataOff, sz);
            s_akao.asmFrameNum = afnum;
            s_akao.asmSize     = (uint16_t) sz;
            s_akao.asmPitch    = (uint16_t) pitch;
            s_akao.asmHasLeft  = true;
        } else {
            s_akao.asmHasLeft  = false;
            s_mdec.dbgLostSectors++;
        }
    } else if (s_akao.asmHasLeft && afnum == s_akao.asmFrameNum &&
               sz == s_akao.asmSize && !aslot->ready) {
        memcpy(aslot->right, s_akao.secBuf + dataOff, sz);
        aslot->size  = s_akao.asmSize;
        aslot->pitch = s_akao.asmPitch;
        atomic_signal_fence(memory_order_release);
        aslot->ready = true;
        s_mdec.dbgAkaoPairs++;
        s_akao.ramWrite   = (s_akao.ramWrite + 1) % PP_AKAO_RAM_SLOTS;
        s_akao.asmHasLeft = false;
    } else {
        s_akao.asmHasLeft = false;
        s_mdec.dbgLostSectors++;
    }
}

static void ppMdecDrainCdSector(void) {
    if (!s_mdec.playing || s_mdec.paused || s_mdec.eof) {
        ppMdecDiscardSector();
        return;
    }

    /* Wait briefly for CD-ROM data request ready (DRQSTS, bit 6) */
    for (int w = 0; w < 1000 && !(CDROM_HSTS & CDROM_HSTS_DRQSTS); w++) {
        __asm__ volatile("");
    }
    if (!(CDROM_HSTS & CDROM_HSTS_DRQSTS)) {
        s_mdec.dbgLostSectors++;
        ppMdecDiscardSector();
        return;
    }

    /* Step 1: DMA3 the first 32 bytes (8 words) */
    DMA_MADR(DMA_CDROM) = (uint32_t) s_mdec.hdrBuf;
    DMA_BCR(DMA_CDROM)  = 8u;
    DMA_CHCR(DMA_CDROM) = DMA_CHCR_ENABLE | DMA_CHCR_TRIGGER;
    {
        int t = 0;
        while ((DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) && t < 200000) {
            __asm__ volatile("");
            t++;
        }
        if (DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) {
            DMA_CHCR(DMA_CDROM) = 0;
            s_mdec.dbgDma3Timeouts++;
            s_mdec.asmActive = false;
            ppMdecDiscardSector();
            return;
        }
    }

    s_mdec.sectorsSeen++;
    if (s_mdec.curLba < s_mdec.endLba) {
        s_mdec.curLba++;
    }

    uint32_t magicType = s_mdec.hdrBuf[0];
    uint16_t magic16   = (uint16_t) (magicType & 0xFFFFu);
    uint16_t type16    = (uint16_t) (magicType >> 16);

    /* Square FF8 / FF9 SMN\x01 (Left) & SMR\x01 (Right) AKAO SPU-ADPCM audio sectors */
    if (magicType == 0x014E4D53u || magicType == 0x01524D53u) {
        s_mdec.nonStrCount = 0;
        if (s_akao.secBuf && s_akao.ramRaw) {
            uint16_t acidx = (magicType == 0x01524D53u) ? 1u : 0u;
            uint32_t afnum = ((s_mdec.hdrBuf[1] >> 16) & 0xFFFFu) + 1u;
            ppAkaoStageFromCdDma(acidx, afnum, 0xE0u, 0x150u);
        } else {
            ppMdecDiscardSector();
        }
        return;
    }

    /* Square Chrono Cross AKAO SPU-ADPCM audio sectors (0x0160/0x0x00..01)
     * plus auxiliary meta/subtitle sectors (CC Disc 2 0x0103, MGS 0x0001).
     * IMPORTANT: exclude 0x5349 ("IS"), which is Polyphony IKI video (GT1/GT2)! */
    if (magic16 == 0x0160u && (type16 & 0x8000u) == 0u && type16 != 0x5349u) {
        s_mdec.nonStrCount = 0;
        uint16_t acidx = (uint16_t) (s_mdec.hdrBuf[1] & 0xFFFFu);
        uint16_t accnt = (uint16_t) (s_mdec.hdrBuf[1] >> 16);
        uint32_t afnum = s_mdec.hdrBuf[2];

        if (accnt == 2u && acidx <= 1u && s_akao.secBuf && s_akao.ramRaw) {
            ppAkaoStageFromCdDma(acidx, afnum, PP_AKAO_HDR_OFF, PP_AKAO_DATA_OFF);
            return;
        }

        ppMdecDiscardSector();
        return;
    }

    bool     isSmj = (magicType == 0x014A4D53u); /* "SMJ\x01" (FF8 / FF9) */
    bool     isIki = (magic16 == 0x0160u && type16 == 0x5349u); /* "IS" (GT1/GT2 IKI) */
    uint16_t cidx  = 0u;
    uint16_t ccnt  = 0u;
    uint32_t fnum  = 0u;
    uint16_t w     = 0u;
    uint16_t h     = 0u;

    if (isSmj) {
        uint8_t rawCi  = (uint8_t) (s_mdec.hdrBuf[1] & 0xFFu);
        uint8_t rawMax = (uint8_t) ((s_mdec.hdrBuf[1] >> 8) & 0xFFu);
        if (rawMax < 3u || rawMax > 25u || rawCi < 2u || rawCi > rawMax) {
            ppMdecDiscardSector();
            return;
        }
        cidx = (uint16_t) (rawCi - 2u);
        ccnt = (uint16_t) (rawMax - 1u);
        fnum = ((s_mdec.hdrBuf[1] >> 16) & 0xFFFFu) + 1u;
        w    = 320u;
        h    = 224u;
    } else if (isIki) {
        cidx = (uint16_t) (s_mdec.hdrBuf[1] & 0xFFFFu);
        ccnt = (uint16_t) (s_mdec.hdrBuf[1] >> 16);
        fnum = s_mdec.hdrBuf[2];
        /* IKI width/height live inside chunk 0 payload (+4/+6); filled on completion */
    } else if (magic16 == 0x0160u && (type16 & 0xF0FFu) == 0x8001u) {
        cidx = (uint16_t) (s_mdec.hdrBuf[1] & 0xFFFFu);
        ccnt = (uint16_t) (s_mdec.hdrBuf[1] >> 16);
        fnum = s_mdec.hdrBuf[2];
        w    = (uint16_t) (s_mdec.hdrBuf[4] & 0xFFFFu);
        h    = (uint16_t) (s_mdec.hdrBuf[4] >> 16);
    } else {
        ppMdecDiscardSector();
        s_mdec.nonStrCount++;
        if (s_mdec.nonStrCount >= 24u || s_mdec.curLba >= s_mdec.endLba) {
            /* Signal EOF only — HC05 PAUSE is issued cleanly from main loop! */
            s_mdec.eof = true;
        }
        return;
    }

    s_mdec.nonStrCount = 0;

    /* Guard against back-to-back STR/SMJ/IKI files on disc (frame number resets to 1).
     * Uses ISR-owned asmLastFrameNum so render lag never causes false rollover! */
    if (s_mdec.sectorsSeen > 32u && fnum <= 2u && s_mdec.asmLastFrameNum > 10u) {
        ppMdecDiscardSector();
        s_mdec.eof = true;
        return;
    }

    if (ccnt == 0u || ccnt > PP_MDEC_MAX_CHUNKS || cidx >= ccnt) {
        ppMdecDiscardSector();
        return;
    }

    /* Start assembling a new frame on chunk 0 */
    if (cidx == 0u) {
        MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringWrite];
        if (!slot->ready) {
            s_mdec.asmActive      = true;
            s_mdec.asmFrameNum    = fnum;
            s_mdec.asmExpectChunk = 0u;
            s_mdec.asmTotalChunks = ccnt;
            s_mdec.asmWidth       = w;
            s_mdec.asmHeight      = h;
            s_mdec.asmChunkStride = isSmj ? 2040u : 2016u;
            s_mdec.asmIkiBytes    = isIki ? s_mdec.hdrBuf[3] : 0u;
        } else {
            /* Ring full: drop this frame cleanly so audio stays in sync */
            s_mdec.asmActive = false;
            s_mdec.dbgRingDrops++;
        }
    }

    if (!s_mdec.asmActive || fnum != s_mdec.asmFrameNum || cidx != s_mdec.asmExpectChunk) {
        s_mdec.asmActive = false;
        s_mdec.dbgChunkAborts++;
        ppMdecDiscardSector();
        return;
    }

    /* Step 2: Copy payload into ring slot:
     *   - STR/IKI: DMA3 2016 bytes directly at cidx * 2016
     *   - SMJ: 24 bytes already sit in hdrBuf[2..7], followed by DMA3 2016 bytes
     *          at cidx * 2040 + 24 (exact 2040-byte payload, 4-byte aligned!) */
    MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringWrite];
    uint8_t *dst = slot->data + ((uint32_t) cidx * (uint32_t) s_mdec.asmChunkStride);
    uint8_t *dmaDst = dst;
    if (isSmj) {
        memcpy(dst, &s_mdec.hdrBuf[2], 24u);
        dmaDst = dst + 24u;
    }

    DMA_MADR(DMA_CDROM) = (uint32_t) dmaDst;
    DMA_BCR(DMA_CDROM)  = 504u;
    DMA_CHCR(DMA_CDROM) = DMA_CHCR_ENABLE | DMA_CHCR_TRIGGER;
    {
        int t = 0;
        while ((DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) && t < 200000) {
            __asm__ volatile("");
            t++;
        }
        if (DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) {
            DMA_CHCR(DMA_CDROM) = 0;
            s_mdec.dbgDma3Timeouts++;
            s_mdec.asmActive = false;
            ppMdecDiscardSector();
            return;
        }
    }

    s_mdec.asmExpectChunk++;
    if (s_mdec.asmExpectChunk >= s_mdec.asmTotalChunks) {
        uint32_t totalBytes = (uint32_t) s_mdec.asmTotalChunks * (uint32_t) s_mdec.asmChunkStride;
        uint16_t fw = s_mdec.asmWidth;
        uint16_t fh = s_mdec.asmHeight;
        if (s_mdec.asmIkiBytes > 0u) {
            if (s_mdec.asmIkiBytes <= totalBytes) totalBytes = s_mdec.asmIkiBytes;
            fw = (uint16_t) slot->data[4] | ((uint16_t) slot->data[5] << 8);
            fh = (uint16_t) slot->data[6] | ((uint16_t) slot->data[7] << 8);
        }
        s_mdec.asmLastFrameNum = s_mdec.asmFrameNum;
        slot->frameNum  = s_mdec.asmFrameNum;
        slot->dataBytes = totalBytes;
        slot->width     = fw;
        slot->height    = fh;
        atomic_signal_fence(memory_order_release);
        slot->ready     = true;
        s_mdec.ringWrite = (s_mdec.ringWrite + 1) % PP_MDEC_RING_SLOTS;
        s_mdec.asmActive = false;

        /* NEVER cut a video short using an estimated totalFrames!
         * End-of-file is detected strictly by:
         *   1. nonStrCount >= 24 (left the STR file into non-STR data/zeros),
         *   2. frame rollover (fnum <= 2 after asmLastFrameNum > 10), or
         *   3. curLba >= endLba (Form-1 sector count reached total file sectors). */
        if (s_mdec.curLba >= s_mdec.endLba) {
            s_mdec.eof = true;
        }
    }
}

static void ppMdecOnInt1(void) {
    if (!s_mdec.playing || s_mdec.paused || s_mdec.eof) {
        s_mdec.cdSectorPending = false;
        ppMdecDiscardSector();
        return;
    }
    s_mdec.lastInt1Vb = g_vblankCounter;
    /* PS1 hardware errata (PSn00bSDK): never run DMA3 (CD-ROM) while
     * DMA1 (MDEC-out) is active — defer sector drain to slice boundary
     * (~0.9 ms max vs 6.67 ms @2x sector period). */
    if (DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE) {
        s_mdec.cdSectorPending = true;
        return;
    }
    s_mdec.cdSectorPending = false;
    ppMdecDrainCdSector();
}

static inline void ppMdecPumpPendingCd(void) {
    if (s_mdec.cdSectorPending && !(DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE)) {
        bool irqWas = disableInterrupts();
        if (s_mdec.cdSectorPending) {
            s_mdec.cdSectorPending = false;
            ppMdecDrainCdSector();
        }
        if (irqWas) enableInterrupts();
    }
}

/* Probe the first 20 sectors of a STR movie in a single contiguous 2340-byte
 * read (~0.13 s, reuses ringRaw with zero extra RAM) to auto-detect:
 *   1. CD-ROM speed: 1x (75 sectors/s, e.g. 007 TWINE MBRIEFxx.STR) vs 2x (150/s)
 *   2. Exact sectorsPerFrame (including XA audio) for frame-exact Pause/Resume! */
static bool mdecDetectDoubleSpeed(uint32_t startLba, uint32_t sectors) {
    s_mdec.sectorsPerFrame = 10u;
    if (!s_mdec.ringRaw || sectors < 4u) return true;
    size_t count = (sectors < 20u) ? (size_t) sectors : 20u;
    startCDROMRead(startLba, s_mdec.ringRaw, count, 2340, true, true);
    if (!waitingForInt5) return true;

    int      firstXa = -1;
    int      secondXa = -1;
    uint8_t  xaFile = 0, xaChan = 0, xaCod = 0;
    uint16_t chunksPerFrame = 0;
    int      firstF0 = -1;
    int      secondF0 = -1;
    uint32_t firstFnum = 0;
    bool     hasAkao = false;

    for (size_t i = 0; i < count; i++) {
        const uint8_t *raw = s_mdec.ringRaw + (i * 2340u);
        if (raw[3] != 2u) continue;
        uint8_t sub = raw[6];
        if ((sub & 0x24u) == 0x24u) {
            /* Mode 2 Form 2 XA-ADPCM audio sector */
            if (firstXa < 0) {
                firstXa = (int) i;
                xaFile  = raw[4];
                xaChan  = raw[5];
                xaCod   = raw[7];
            } else if (secondXa < 0 && raw[4] == xaFile && raw[5] == xaChan) {
                secondXa = (int) i;
            }
        } else if ((sub & 0x20u) == 0u) {
            const uint8_t *pay = raw + 12;
            uint16_t m = (uint16_t) pay[0] | ((uint16_t) pay[1] << 8);
            uint16_t t = (uint16_t) pay[2] | ((uint16_t) pay[3] << 8);
            if (pay[0] == 'S' && pay[1] == 'M' && pay[3] == 0x01u &&
                (pay[2] == 'N' || pay[2] == 'R' || pay[2] == 'J')) {
                hasAkao = true;
                if (pay[5] >= 3u && pay[5] <= 25u) {
                    s_mdec.sectorsPerFrame = (uint32_t) pay[5] + 1u;
                }
            } else if (m == 0x0160u && (t & 0x8000u) == 0u &&
                akaoRd32(pay + 0x80u) == 0x4F414B41u) {
                hasAkao = true;
            } else if (m == 0x0160u && ((t & 0xF0FFu) == 0x8001u || t == 0x5349u)) {
                if (t == 0x5349u) hasAkao = true; /* All Polyphony IKI streams run at 2x */
                uint16_t ci = (uint16_t) pay[4] | ((uint16_t) pay[5] << 8);
                uint16_t cc = (uint16_t) pay[6] | ((uint16_t) pay[7] << 8);
                uint32_t fn = (uint32_t) pay[8] | ((uint32_t) pay[9] << 8)
                            | ((uint32_t) pay[10] << 16) | ((uint32_t) pay[11] << 24);
                if (chunksPerFrame == 0u) chunksPerFrame = cc;
                if (ci == 0u) {
                    if (firstF0 < 0) {
                        firstF0   = (int) i;
                        firstFnum = fn;
                    } else if (secondF0 < 0 && fn > firstFnum) {
                        secondF0 = (int) i;
                    }
                }
            }
        }
    }

    if (firstF0 >= 0 && secondF0 > firstF0) {
        s_mdec.sectorsPerFrame = (uint32_t) (secondF0 - firstF0);
    } else if (chunksPerFrame > 0u) {
        s_mdec.sectorsPerFrame = (uint32_t) chunksPerFrame + (hasAkao ? 2u : 1u);
    }

    /* Square AKAO movies (Chrono Cross Disc 1 & 2, incl. 160x112 3-chunk FMVs)
     * always stream at 2x (150 sec/s -> 15 fps -> 2940 samples @ 44.1 kHz). */
    if (hasAkao) {
        return true;
    }

    if (firstXa >= 0 && secondXa > firstXa) {
        uint32_t stride = (uint32_t) (secondXa - firstXa);
        /* Expected 2x (150 sec/s) sector interval for this XA-ADPCM coding:
         *   37.8 kHz Stereo 4-bit = 8, 37.8 Mono / 18.9 Stereo 4-bit = 16,
         *   18.9 kHz Mono 4-bit = 32; 8-bit halves the interval. */
        uint32_t std2x = 8u;
        if ((xaCod & 0x01u) == 0u) std2x <<= 1; /* Mono */
        if ((xaCod & 0x04u) != 0u) std2x <<= 1; /* 18.9 kHz */
        if ((xaCod & 0x10u) != 0u) std2x >>= 1; /* 8-bit ADPCM */
        if (std2x == 0u) std2x = 4u;

        uint32_t impliedRate = (150u * stride) / std2x;
        return (impliedRate >= 112u);
    }

    /* No XA audio pair in the first 18 sectors (silent or custom audio):
     * streams with <= 4 video chunks/frame (e.g. 320x128 briefings) run at 1x
     * (~15-18 fps at 75 sec/s instead of 30-37 fps at 2x!). */
    if (chunksPerFrame > 0u && chunksPerFrame <= 4u) {
        return false;
    }
    return true;
}

static bool mdecStartCdStream(uint32_t lba) {
    /* 0xC0 = 2x + XA-ADPCM, 0x40 = 1x + XA-ADPCM (auto-detected per STR!) */
    uint8_t mode = (s_mdec.doubleSpeed ? CDROM_MODE_SPEED_2X : 0u) | CDROM_MODE_XA_ADPCM;
    CDROMMSF msf;
    cdrom_convertLBAToMSF(&msf, lba);

    issueCDROMCommand(CDROM_CMD_SETMODE, &mode, sizeof(mode));
    waitForINT3();
    if (!waitingForInt5) return false;

    issueCDROMCommand(CDROM_CMD_SETLOC, (const uint8_t *) &msf, sizeof(msf));
    waitForINT3();
    if (!waitingForInt5) return false;

    /* Hook INT1 right before issuing READ_S */
    g_cdromInt1Hook = ppMdecOnInt1;
    issueCDROMCommand(CDROM_CMD_READ_S, NULL, 0);
    waitForINT3();
    if (!waitingForInt5) {
        g_cdromInt1Hook = NULL;
        return false;
    }
    return true;
}

static void ppMdecDiscardInt1(void) {
    CDROM_ADDRESS = 0;
    CDROM_HCHPCTL = 0;
}

static void mdecPauseCdStream(void) {
    bool irqWasEnabled = disableInterrupts();
    s_mdec.cdSectorPending = false;
    g_cdromInt1Hook = ppMdecDiscardInt1;
    CDROM_ADDRESS = 0;
    CDROM_HCHPCTL = 0;
    if (irqWasEnabled) enableInterrupts();

    issueCDROMCommand(CDROM_CMD_PAUSE, NULL, 0);
    waitForINT3();
    waitForINT2();

    irqWasEnabled = disableInterrupts();
    g_cdromInt1Hook = NULL;
    if (irqWasEnabled) enableInterrupts();

    /* Restore normal 2x data mode (XA off) for ISO scanning / PicoMenu */
    uint8_t mode = CDROM_MODE_SPEED_2X;
    issueCDROMCommand(CDROM_CMD_SETMODE, &mode, sizeof(mode));
    waitForINT3();
}

/* ========================================================================= */
/* 5. Frame Decode + Render (PiP 16bpp & Fullscreen 24bpp)                   */
/* ========================================================================= */

static void ppMdecDecodePipToScratch(void);

static bool mdecRenderFrame(const MdecFrameSlot *slot) {
    uint16_t w = slot->width;
    uint16_t rawH = slot->height;
    if (w < 16u || w > 640u || (w & 15u) != 0u) return false;
    if (rawH < 16u || rawH > 256u) return false;
    /* Round height up to 16px macroblock boundary (e.g. GT2 640x216 -> 640x224) */
    uint16_t h = (uint16_t) ((rawH + 15u) & ~15u);
    if (h > 256u) h = 256u;

    s_mdec.width  = w;
    s_mdec.height = h;
    s_mdec.curFrame = slot->frameNum;

    /* 1. VLC decode BS frame -> 16-bit MDEC RLE words */
    uint32_t vlcT0 = ppNowTicks();
    uint32_t rleWords = ppVlcDecodeFrame(slot->data, slot->dataBytes,
                                         w, h, s_mdec.rleBuf, PP_MDEC_RLE_HALFWORDS);
    s_mdec.dbgVlcUs = ppTicksToUs(ppNowTicks() - vlcT0);
    if (s_mdec.dbgVlcUs > s_mdec.dbgVlcMaxUs) s_mdec.dbgVlcMaxUs = s_mdec.dbgVlcUs;
    if (rleWords == 0u || rleWords > 0xFFFFu) return false;

    bool fs = s_mdec.fullscreen;
    if (!fs) {
        /* PiP mode: defer MDEC DMA0/DMA1 + GPU upload to ppMdecPresentPip()
         * immediately AFTER the UI DMA chain finishes inside VBlank! */
        s_mdec.pendingPipW        = w;
        s_mdec.pendingPipH        = h;
        s_mdec.pendingPipRawH     = rawH;
        s_mdec.pendingPipRleWords = rleWords;
        s_mdec.pendingPipRender   = true;
        /* Decodifica ja p/ o scratch (fora do VBlank); a apresentacao em
         * quad unico fica p/ ppMdecPresentPip no proximo VBlank. */
        ppMdecDecodePipToScratch();
        return true;
    }

    if (mdecTargetFsW(w) != s_mdec.fsMaxW) {
        mdecSetFullscreenVideoMode();
    }
    bool decode24 = !s_mdec.fsWide16;

    /* 2. Reset MDEC DMA state and start DMA0 (RAM -> MDEC) */
    MDEC1 = MDEC_CTRL_RESET;
    mdecWaitIdle();
    MDEC1 = MDEC_CTRL_DMA_IN | MDEC_CTRL_DMA_OUT;

    uint32_t mdecCmd = MDEC_CMD_OP_DECODE | (rleWords & 0xFFFFu);
    if (decode24) {
        mdecCmd |= MDEC_CMD_FORMAT_24BPP;
    } else {
        mdecCmd |= MDEC_CMD_FORMAT_16BPP | MDEC_CMD_16BPP_MASK;
    }
    MDEC0 = mdecCmd;

    /* DMA0 in 32-word blocks */
    uint32_t inBlocks = (rleWords + 31u) >> 5;
    DMA_MADR(DMA_MDEC_IN) = (uint32_t) s_mdec.rleBuf;
    DMA_BCR(DMA_MDEC_IN)  = 32u | (inBlocks << 16);
    DMA_CHCR(DMA_MDEC_IN) = DMA_CHCR_WRITE | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;

    /* 3. Pull decoded vertical 16xH slices via DMA1 and display */
    int numCols = (int) (w >> 4);

    /* --- Fullscreen: 320x240p 24bpp (w<=320) or 512x240p 16bpp (w>320) --- */
    {
        bool isPal = (GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL;
        int  fbH   = isPal ? 256 : 240;
        /* ALWAYS draw strictly into the hidden vertical backbuffer opposite
         * curDispBaseY so we can never race with active TV scanout! */
        int  baseY = (s_mdec.curDispBaseY == 0) ? fbH : 0;

        waitForDMADone();
        waitForGP0Ready();

        int maxVisW  = (int) (s_mdec.fsMaxW ? s_mdec.fsMaxW : 320u);
        int visW     = ((int) w > maxVisW) ? maxVisW : (int) w;
        int visCols  = visW >> 4;
        int firstCol = (numCols - visCols) / 2;
        int offXpx   = (maxVisW - visW) / 2;
        int offXhw   = s_mdec.fsWide16 ? offXpx : ((offXpx * 3) / 2);
        int colHw    = s_mdec.fsWide16 ? 16 : 24;
        int offY     = (fbH - (int) rawH) / 2;
        if (offY < 0) offY = 0;

        /* If OSD recently expired or resumed, clear the OSD strip BEFORE
         * uploading movie columns so letterbox bars return to pure black while
         * any movie region under the OSD is immediately overwritten cleanly! */
        if (s_mdec.osdClearFrames > 0u) {
            mdecClearFsOsdArea(baseY);
            s_mdec.osdClearFrames--;
        }

        uint32_t sliceWords  = (s_mdec.fsWide16 ? 8u : 12u) * (uint32_t) h;
        uint32_t outBlocks   = sliceWords >> 5;    /* always exact (h % 16 == 0) */

        if (s_mdec.fsWide16 && (int) w > maxVisW) {
            /* Downscale w > 512 (e.g. FF7 640x192, GT2 640x216/224) smoothly into
             * 512x240p 16bpp using 4-column (64px) GPU scratch batches so ZERO
             * horizontal pixels are cropped and PU-8 HDMI stays rock-solid!
             * Upload/draw only `rawH` lines so MDEC 16px bottom padding (e.g.
             * the 8 gray lines at y=216..223 in GT2 credits) is cleanly cropped! */
            for (int col0 = 0; col0 < numCols; col0 += 4) {
                int batch = numCols - col0;
                if (batch > 4) batch = 4;
                for (int k = 0; k < batch; k++) {
                    DMA_MADR(DMA_MDEC_OUT) = (uint32_t) s_mdec.sliceBuf;
                    DMA_BCR(DMA_MDEC_OUT)  = 32u | (outBlocks << 16);
                    DMA_CHCR(DMA_MDEC_OUT) = DMA_CHCR_READ | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
                    for (int t = 0; t < 200000 && (DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE); t++) {
                        __asm__ volatile("");
                    }
                    mdecDmaUploadVram(s_mdec.sliceBuf,
                                      PP_MDEC_PIP_VRAM_X + k * 16, PP_MDEC_PIP_VRAM_Y,
                                      16, (int) rawH);
                }
                int x0 = (col0 * maxVisW) / numCols;
                int x1 = ((col0 + batch) * maxVisW) / numCols;
                if (x1 <= x0) x1 = x0 + 1;
                mdecDrawScratchQuad(x0, x1, baseY + offY, baseY + offY + (int) rawH,
                                    batch * 16, (int) rawH,
                                    0, baseY, maxVisW - 1, baseY + fbH - 1,
                                    maxVisW, fbH * 2);
            }
        } else {
            for (int col = 0; col < numCols; col++) {
                DMA_MADR(DMA_MDEC_OUT) = (uint32_t) s_mdec.sliceBuf;
                DMA_BCR(DMA_MDEC_OUT)  = 32u | (outBlocks << 16);
                DMA_CHCR(DMA_MDEC_OUT) = DMA_CHCR_READ | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
                for (int t = 0; t < 200000 && (DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE); t++) {
                    __asm__ volatile("");
                }

                if (col >= firstCol && col < firstCol + visCols) {
                    mdecDmaUploadVram(s_mdec.sliceBuf,
                                      offXhw + (col - firstCol) * colHw,
                                      baseY + offY,
                                      colHw, (int) rawH);
                }
            }
        }

        /* Draw active 24-bit/16-bit top-left OSD on top of the hidden backbuffer */
        if (s_mdec.osdActive) {
            mdecUploadFsOsd(baseY, false, s_mdec.osdText);
        }

        /* Schedule tear-free page flip for the upcoming VBlank */
        s_mdec.pendingFsBaseY = baseY;
        s_mdec.pendingFsFlip  = true;
        s_mdec.fsFlipVb = g_vblankCounter;
        s_mdec.fsBuf ^= 1u;
    }

    /* Wait for DMA0 to finish (or cancel cleanly if extra padding remained) */
    for (int t = 0; t < 50000 && (DMA_CHCR(DMA_MDEC_IN) & DMA_CHCR_ENABLE); t++) {
        __asm__ volatile("");
    }
    DMA_CHCR(DMA_MDEC_IN)  = 0;
    DMA_CHCR(DMA_MDEC_OUT) = 0;
    return true;
}

/* ========================================================================= */
/* 5b. FS overlap pipeline (<=320px 24bpp only)                              */
/*                                                                           */
/* The VLC of the next frame runs on the CPU (in 48-block steps) while the */
/* MDEC uploads the current frame slice by slice. Two RLE buffers          */
/* ping-pong: mdecBuf feeds DMA0, the other receives the next VLC. PiP     */
/* and the >320 wide16 path keep the legacy blocking render untouched.     */
/* ========================================================================= */

static void fsReleaseSlot(void) {
    int idx = s_mdec.ringRead;
    s_mdec.ringRead = (idx + 1) % PP_MDEC_RING_SLOTS;
    atomic_signal_fence(memory_order_release);
    s_mdec.slots[idx].ready = false;
}

/* DMA1 slice completion: plain enable-bit poll, the semantics the legacy
 * blocking path always used. (A beta17 experiment requiring the busy bit
 * to be observed first could deadlock when a slice finished entirely
 * between two polls — reverted; the register read-after-write on this
 * uncached IO space returns the armed value, as the legacy spins proved.) */
static bool sliceDonePoll(void) {
    return (DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE) == 0;
}

static void fsArmSlice(void) {
    s_mdec.sliceSawBusy = false;
    DMA_MADR(DMA_MDEC_OUT) = (uint32_t) s_mdec.sliceBuf;
    DMA_BCR(DMA_MDEC_OUT)  = 32u | (s_mdec.fsOutBlocks << 16);
    DMA_CHCR(DMA_MDEC_OUT) = DMA_CHCR_READ | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
}

static void fsStartMdec(void) {
    uint16_t w = s_mdec.pendW;
    uint16_t rawH = s_mdec.pendRawH;
    uint16_t h = (uint16_t) ((rawH + 15u) & ~15u);
    if (h > 256u) h = 256u;

    if (mdecTargetFsW(w) != s_mdec.fsMaxW) {
        mdecSetFullscreenVideoMode();
    }
    bool decode24 = !s_mdec.fsWide16;
    MDEC1 = MDEC_CTRL_RESET;
    mdecWaitIdle();
    MDEC1 = MDEC_CTRL_DMA_IN | MDEC_CTRL_DMA_OUT;
    {
        uint32_t mdecCmd = MDEC_CMD_OP_DECODE | (s_mdec.pendRleWords & 0xFFFFu);
        if (decode24) {
            mdecCmd |= MDEC_CMD_FORMAT_24BPP;
        } else {
            mdecCmd |= MDEC_CMD_FORMAT_16BPP | MDEC_CMD_16BPP_MASK;
        }
        MDEC0 = mdecCmd;
    }

    uint32_t inBlocks = (s_mdec.pendRleWords + 31u) >> 5;
    s_mdec.mdecBuf = s_mdec.pendBuf;
    DMA_MADR(DMA_MDEC_IN) = (uint32_t) s_mdec.mdecBuf;
    DMA_BCR(DMA_MDEC_IN)  = 32u | (inBlocks << 16);
    DMA_CHCR(DMA_MDEC_IN) = DMA_CHCR_WRITE | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;

    bool isPal = (GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL;
    int fbH = isPal ? 256 : 240;
    s_mdec.fsBaseY = (s_mdec.curDispBaseY == 0) ? fbH : 0;
    waitForDMADone();
    waitForGP0Ready();

    int maxVisW = (int) (s_mdec.fsMaxW ? s_mdec.fsMaxW : 320u);
    int visW = ((int) w > maxVisW) ? maxVisW : (int) w;
    s_mdec.fsMaxVisW = maxVisW;
    s_mdec.fsFbH = fbH;
    s_mdec.fsNumCols = (int) (w >> 4);
    s_mdec.fsVisCols = visW >> 4;
    s_mdec.fsFirstCol = (s_mdec.fsNumCols - s_mdec.fsVisCols) / 2;
    int offXpx = (maxVisW - visW) / 2;
    s_mdec.fsOffXhw = s_mdec.fsWide16 ? offXpx : ((offXpx * 3) / 2);
    s_mdec.fsColHw = s_mdec.fsWide16 ? 16 : 24;
    s_mdec.fsOffY = (fbH - (int) rawH) / 2;
    if (s_mdec.fsOffY < 0) s_mdec.fsOffY = 0;
    s_mdec.fsRawH = (int) rawH;
    if (s_mdec.osdClearFrames > 0u) {
        mdecClearFsOsdArea(s_mdec.fsBaseY);
        s_mdec.osdClearFrames--;
    }
    s_mdec.fsOutBlocks = ((s_mdec.fsWide16 ? 8u : 12u) * (uint32_t) h) >> 5;
    s_mdec.fsOverlapWideScale = (s_mdec.fsWide16 && (int) w > maxVisW);
    s_mdec.mdecT0 = s_mdec.frameT0;
    s_mdec.mdecVb0 = s_mdec.frameVb0;
    s_mdec.pendRleWords = 0;
    s_mdec.fsCol = 0;
    s_mdec.mdecBusy = true;
    fsArmSlice();
}

/* One DMA1 slice finished: upload it to VRAM, arm the next slice, or arm
 * the page flip when the last slice landed. Returns true on frame finish. */
static bool fsUploadSliceDone(void) {
    ppMdecPumpPendingCd();
    if (s_akao.spuPlaying && s_akao.spuBuffered <= 2 && s_akao.ramSlots[s_akao.ramRead].ready) {
        ppAkaoPump();
    }
    int col = s_mdec.fsCol;
    if (s_mdec.fsOverlapWideScale) {
        int k = col & 3;
        mdecDmaUploadVram(s_mdec.sliceBuf,
                          PP_MDEC_PIP_VRAM_X + k * 16, PP_MDEC_PIP_VRAM_Y,
                          16, s_mdec.fsRawH);
        if (k == 3 || col + 1 == s_mdec.fsNumCols) {
            int col0  = col & ~3;
            int batch = (col - col0) + 1;
            int x0    = (col0 * s_mdec.fsMaxVisW) / s_mdec.fsNumCols;
            int x1    = ((col0 + batch) * s_mdec.fsMaxVisW) / s_mdec.fsNumCols;
            if (x1 <= x0) x1 = x0 + 1;
            mdecDrawScratchQuad(x0, x1,
                                s_mdec.fsBaseY + s_mdec.fsOffY,
                                s_mdec.fsBaseY + s_mdec.fsOffY + s_mdec.fsRawH,
                                batch * 16, s_mdec.fsRawH,
                                0, s_mdec.fsBaseY,
                                s_mdec.fsMaxVisW - 1, s_mdec.fsBaseY + s_mdec.fsFbH - 1,
                                s_mdec.fsMaxVisW, s_mdec.fsFbH * 2);
        }
    } else if (col >= s_mdec.fsFirstCol && col < s_mdec.fsFirstCol + s_mdec.fsVisCols) {
        mdecDmaUploadVram(s_mdec.sliceBuf,
                          s_mdec.fsOffXhw + (col - s_mdec.fsFirstCol) * s_mdec.fsColHw,
                          s_mdec.fsBaseY + s_mdec.fsOffY,
                          s_mdec.fsColHw, s_mdec.fsRawH);
    }
    if (col + 1 < s_mdec.fsNumCols) {
        s_mdec.fsCol++;
        fsArmSlice();
        return false;
    }
    for (int t = 0; t < 50000 && (DMA_CHCR(DMA_MDEC_IN) & DMA_CHCR_ENABLE); t++) {
        __asm__ volatile("");
    }
    DMA_CHCR(DMA_MDEC_IN)  = 0;
    DMA_CHCR(DMA_MDEC_OUT) = 0;
    if (s_mdec.osdActive) {
        mdecUploadFsOsd(s_mdec.fsBaseY, false, s_mdec.osdText);
    }
    s_mdec.pendingFsBaseY = s_mdec.fsBaseY;
    s_mdec.pendingFsFlip  = true;
    s_mdec.fsFlipVb = g_vblankCounter;
    s_mdec.fsBuf ^= 1u;
    s_mdec.mdecBusy = false;
    return true;
}

static bool ppMdecTickFsOverlap(void) {
    bool anyProgress = false;
    bool frameDone = false;
    for (;;) {
        ppMdecPumpPendingCd();
        bool progress = false;

        /* Start VLC of the next ready slot into the buffer not feeding DMA0. */
        if (!s_mdec.vlcActive && s_mdec.pendRleWords == 0u) {
            MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringRead];
            if (slot->ready && slot->width <= 640u) {
                atomic_signal_fence(memory_order_acquire);
                uint16_t w = slot->width;
                uint16_t rawH = slot->height;
                uint16_t h = (uint16_t) ((rawH + 15u) & ~15u);
                if (h > 256u) h = 256u;
                uint16_t *target = (s_mdec.mdecBusy && s_mdec.mdecBuf == s_mdec.rleBufAlt)
                                       ? s_mdec.rleBuf : s_mdec.rleBufAlt;
                if (w < 16u || w > 640u || rawH < 16u || rawH > 256u ||
                    !vlcDecInit(&s_mdec.vlc, slot->data, slot->dataBytes, w, h,
                               target, PP_MDEC_RLE_HALFWORDS)) {
                    fsReleaseSlot();
                    s_mdec.dbgVlcRejects++;
                } else {
                    s_mdec.vlcActive = true;
                    s_mdec.pendBuf = target;
                    s_mdec.pendW = w;
                    s_mdec.pendRawH = rawH;
                    s_mdec.width = w;
                    s_mdec.height = h;
                    s_mdec.curFrame = slot->frameNum;
                    s_mdec.frameT0 = ppNowTicks();
                    s_mdec.frameVb0 = g_vblankCounter;
                    s_mdec.vlcAccUs = 0;
                }
                progress = true;
            }
        }

        if (s_mdec.vlcActive) {
            uint32_t s0 = ppNowTicks();
            bool done = vlcDecStep(&s_mdec.vlc, 48);
            s_mdec.vlcAccUs += ppTicksToUs(ppNowTicks() - s0);
            progress = true;
            if (done) {
                uint32_t words = vlcDecFinish(&s_mdec.vlc);
                s_mdec.vlcActive = false;
                s_mdec.dbgVlcUs = s_mdec.vlcAccUs;
                if (s_mdec.dbgVlcUs > s_mdec.dbgVlcMaxUs) s_mdec.dbgVlcMaxUs = s_mdec.dbgVlcUs;
                fsReleaseSlot();
                if (words == 0u || words > 0xFFFFu) {
                    s_mdec.dbgVlcRejects++;
                } else {
                    s_mdec.pendRleWords = words;
                }
            }
        }

        /* Never start the next upload while a flip is still pending: the
         * hidden-buffer choice (baseY) is only correct after the present
         * consumed the previous flip and updated curDispBaseY. */
        if (!s_mdec.mdecBusy && s_mdec.pendRleWords != 0u && !s_mdec.pendingFsFlip) {
            fsStartMdec();
            progress = true;
        }

        if (s_mdec.mdecBusy && sliceDonePoll()) {
            if (fsUploadSliceDone()) frameDone = true;
            progress = true;
        }

        if (progress) {
            anyProgress = true;
            if (!s_mdec.mdecBusy) ppAkaoPump();
        }

        if (frameDone) {
            ppAkaoPump();
            s_mdec.dbgTickUs = ppTicksToUs(ppNowTicks() - s_mdec.mdecT0);
            s_mdec.dbgVbDelta = g_vblankCounter - s_mdec.mdecVb0;
            if (s_mdec.dbgTickUs > s_mdec.dbgTickMaxUs) {
                s_mdec.dbgTickMaxUs = s_mdec.dbgTickUs;
                s_mdec.dbgTickMaxVb = s_mdec.dbgVbDelta;
            }
            s_mdec.dbgValid = true;
            break;
        }

        /* Only a flip-gated start remains: return so the present can run. */
        if (!s_mdec.vlcActive && !s_mdec.mdecBusy &&
            s_mdec.pendRleWords != 0u && s_mdec.pendingFsFlip) {
            break;
        }

        if (!s_mdec.vlcActive && s_mdec.pendRleWords == 0u && !s_mdec.mdecBusy) {
            MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringRead];
            if (!slot->ready) {
                if (s_mdec.eof) {
                    ppMdecStop();
                    s_mdec.eof = true;
                }
                break;
            }
            if (slot->width > 640u) break; /* legacy path handles out-of-range widths */
        }

        if (!progress) {
            __asm__ volatile(""); /* slice DMA in flight: poll next iteration */
        }
    }
    return anyProgress;
}

/* PiP decode-to-scratch, slice-stepped: DMA1 writes each 16px slice
 * straight into its pipFrameBuf slot while the CPU steps the next VLC. */
static void pipArmSlice(void) {
    s_mdec.sliceSawBusy = false;
    /* Skipped columns are drained into sliceBuf (see legacy path): without
     * the drain every stored slice shifts by one column. */
    bool stored = (s_mdec.pipSrcCol % s_mdec.pipColStep) == 0;
    int dstCol = s_mdec.pipSrcCol / s_mdec.pipColStep;
    DMA_MADR(DMA_MDEC_OUT) = stored
        ? (uint32_t) (s_mdec.pipFrameBuf + dstCol * 16 * 256)
        : (uint32_t) s_mdec.sliceBuf;
    DMA_BCR(DMA_MDEC_OUT)  = 32u | (s_mdec.pipOutBlocks << 16);
    DMA_CHCR(DMA_MDEC_OUT) = DMA_CHCR_READ | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
}

static void pipStartDecode(void) {
    s_mdec.pipNumCols = (int) (s_mdec.pendW >> 4);
    s_mdec.pipColStep = (s_mdec.pipNumCols > (int) s_mdec.pipColsCap) ? 2 : 1;
    s_mdec.pipStoredCols = (uint16_t) ((s_mdec.pipNumCols + s_mdec.pipColStep - 1) / s_mdec.pipColStep);
    uint16_t h = (uint16_t) ((s_mdec.pendRawH + 15u) & ~15u);
    if (h > 256u) h = 256u;
    s_mdec.pendingPipW    = s_mdec.pendW;
    s_mdec.pendingPipH    = h;
    s_mdec.pendingPipRawH = s_mdec.pendRawH;
    s_mdec.pipOutBlocks = (8u * (uint32_t) h) >> 5;

    MDEC1 = MDEC_CTRL_RESET;
    mdecWaitIdle();
    MDEC1 = MDEC_CTRL_DMA_IN | MDEC_CTRL_DMA_OUT;
    MDEC0 = MDEC_CMD_OP_DECODE | MDEC_CMD_FORMAT_16BPP | MDEC_CMD_16BPP_MASK
          | (s_mdec.pendRleWords & 0xFFFFu);
    uint32_t inBlocks = (s_mdec.pendRleWords + 31u) >> 5;
    s_mdec.mdecBuf = s_mdec.pendBuf;
    DMA_MADR(DMA_MDEC_IN) = (uint32_t) s_mdec.mdecBuf;
    DMA_BCR(DMA_MDEC_IN)  = 32u | (inBlocks << 16);
    DMA_CHCR(DMA_MDEC_IN) = DMA_CHCR_WRITE | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;

    s_mdec.mdecT0 = s_mdec.frameT0;
    s_mdec.mdecVb0 = s_mdec.frameVb0;
    s_mdec.dbgPipPhaseUs = ppTicksToUs(ppNowTicks() - s_mdec.frameT0);
    if (s_mdec.dbgPipPhaseUs > s_mdec.dbgPipPhaseMaxUs) s_mdec.dbgPipPhaseMaxUs = s_mdec.dbgPipPhaseUs;
    s_mdec.pendRleWords = 0;
    s_mdec.pipSrcCol = 0;
    s_mdec.pipBusy = true;
    s_mdec.pipT0 = ppNowTicks();
    s_mdec.pipVlcDuringUs = 0;
    pipArmSlice();
}

/* One PiP slice landed: arm the next or finish the decode-to-scratch. */
static bool pipSliceDone(void) {
    ppMdecPumpPendingCd();
    if (s_akao.spuPlaying && s_akao.spuBuffered <= 2 && s_akao.ramSlots[s_akao.ramRead].ready) {
        ppAkaoPump();
    }
    s_mdec.pipSrcCol += 1;
    if (s_mdec.pipSrcCol < s_mdec.pipNumCols) {
        pipArmSlice();
        return false;
    }
    for (int t = 0; t < 50000 && (DMA_CHCR(DMA_MDEC_IN) & DMA_CHCR_ENABLE); t++) {
        __asm__ volatile("");
    }
    DMA_CHCR(DMA_MDEC_IN)  = 0;
    DMA_CHCR(DMA_MDEC_OUT) = 0;
    s_mdec.pendingPipRender = false;
    s_mdec.pipFrameReady    = true;
    s_mdec.pipBusy = false;
    {
        s_mdec.dbgPipMdecUs = ppTicksToUs(ppNowTicks() - s_mdec.pipT0);
        if (s_mdec.dbgPipMdecUs > s_mdec.dbgPipMdecMaxUs) s_mdec.dbgPipMdecMaxUs = s_mdec.dbgPipMdecUs;
    }
    return true;
}

static bool ppMdecTickPipOverlap(void) {
    bool anyProgress = false;
    bool frameDone = false;
    for (;;) {
        ppMdecPumpPendingCd();
        bool progress = false;

        if (!s_mdec.vlcActive && s_mdec.pendRleWords == 0u) {
            MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringRead];
            if (slot->ready) {
                atomic_signal_fence(memory_order_acquire);
                uint16_t w = slot->width;
                uint16_t rawH = slot->height;
                uint16_t h = (uint16_t) ((rawH + 15u) & ~15u);
                if (h > 256u) h = 256u;
                uint16_t *target = (s_mdec.pipBusy && s_mdec.mdecBuf == s_mdec.rleBufAlt)
                                       ? s_mdec.rleBuf : s_mdec.rleBufAlt;
                if (w < 16u || w > 640u || rawH < 16u || rawH > 256u ||
                    !vlcDecInit(&s_mdec.vlc, slot->data, slot->dataBytes, w, h,
                               target, PP_MDEC_RLE_HALFWORDS)) {
                    fsReleaseSlot();
                    s_mdec.dbgVlcRejects++;
                } else {
                    s_mdec.vlcActive = true;
                    s_mdec.pendBuf = target;
                    s_mdec.pendW = w;
                    s_mdec.pendRawH = rawH;
                    s_mdec.width = w;
                    s_mdec.height = h;
                    s_mdec.curFrame = slot->frameNum;
                    s_mdec.frameT0 = ppNowTicks();
                    s_mdec.frameVb0 = g_vblankCounter;
                    s_mdec.vlcAccUs = 0;
                }
                progress = true;
            }
        }

        if (s_mdec.vlcActive) {
            uint32_t s0 = ppNowTicks();
            bool done = vlcDecStep(&s_mdec.vlc, 48);
            {
                uint32_t stepUs = ppTicksToUs(ppNowTicks() - s0);
                s_mdec.vlcAccUs += stepUs;
                if (s_mdec.pipBusy) s_mdec.pipVlcDuringUs += stepUs;
            }
            progress = true;
            if (done) {
                uint32_t words = vlcDecFinish(&s_mdec.vlc);
                s_mdec.vlcActive = false;
                s_mdec.dbgVlcUs = s_mdec.vlcAccUs;
                if (s_mdec.dbgVlcUs > s_mdec.dbgVlcMaxUs) s_mdec.dbgVlcMaxUs = s_mdec.dbgVlcUs;
                fsReleaseSlot();
                if (words == 0u || words > 0xFFFFu) {
                    s_mdec.dbgVlcRejects++;
                } else {
                    s_mdec.pendRleWords = words;
                    s_mdec.pendingPipRender = true;
                }
            }
        }

        /* Never overwrite pipFrameBuf while a decoded frame awaits present. */
        if (!s_mdec.pipBusy && s_mdec.pendRleWords != 0u && !s_mdec.pipFrameReady) {
            pipStartDecode();
            progress = true;
        }

        if (s_mdec.pipBusy && sliceDonePoll()) {
            if (pipSliceDone()) frameDone = true;
            progress = true;
        }

        if (progress) {
            anyProgress = true;
            if (!s_mdec.pipBusy) ppAkaoPump();
        }

        if (frameDone) {
            ppAkaoPump();
            s_mdec.dbgTickUs = ppTicksToUs(ppNowTicks() - s_mdec.mdecT0);
            s_mdec.dbgVbDelta = g_vblankCounter - s_mdec.mdecVb0;
            if (s_mdec.dbgTickUs > s_mdec.dbgTickMaxUs) {
                s_mdec.dbgTickMaxUs = s_mdec.dbgTickUs;
                s_mdec.dbgTickMaxVb = s_mdec.dbgVbDelta;
            }
            s_mdec.dbgValid = true;
            break;
        }

        if (!s_mdec.vlcActive && !s_mdec.pipBusy &&
            s_mdec.pendRleWords != 0u && s_mdec.pipFrameReady) {
            break; /* gated on present; return so it can run */
        }

        if (!s_mdec.vlcActive && s_mdec.pendRleWords == 0u && !s_mdec.pipBusy) {
            MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringRead];
            if (!slot->ready) {
                if (s_mdec.eof) {
                    ppMdecStop();
                    s_mdec.eof = true;
                }
                break;
            }
        }

        if (!progress) {
            __asm__ volatile("");
        }
    }
    return anyProgress;
}

static void fsOverlapReset(void) {
    s_mdec.vlcActive = false;
    s_mdec.mdecBusy = false;
    s_mdec.pipBusy = false;
    s_mdec.pendRleWords = 0;
    s_mdec.pipFrameReady = false;
    DMA_CHCR(DMA_MDEC_OUT) = 0;
    DMA_CHCR(DMA_MDEC_IN)  = 0;
}

bool ppMdecHasPendingPip(void) {
    return s_mdec.inited && s_mdec.playing && !s_mdec.fullscreen &&
           (s_mdec.pendingPipRender || s_mdec.pipFrameReady);
}

/* PiP frame buffer (20 cols = 320px, 640-wide subsampled x2): allocated
 * at ppMdecInit (early, before heap fragmentation) and retried lazily.
 * A static BSS150 KiB fallback was tried in beta18 and broke ppMdecInit
 * heap fitting on hardware — do not reintroduce it. pipKind: 2=malloc20. */
static bool ppMdecEnsurePipBuf(void) {
    if (s_mdec.pipFrameBuf) return true;
    s_mdec.pipColsCap = 40;
    s_mdec.pipFrameBuf = (uint16_t *) malloc(40u * 16u * 256u * 2u);
    if (s_mdec.pipFrameBuf) { s_mdec.pipKind = 1; return true; }
    s_mdec.pipColsCap = 20;
    s_mdec.pipFrameBuf = (uint16_t *) malloc(20u * 16u * 256u * 2u);
    if (s_mdec.pipFrameBuf) { s_mdec.pipKind = 2; return true; }
    return false;
}

/* Fase 1 do PiP (fora do VBlank): decodifica o frame inteiro p/ o buffer
 * PSRAM em fatias, sem tocar na VRAM. O rasgo horizontal vinha de
 * decodificar-e-desenhar por lotes durante a varredura (o feixe alcancava
 * a janela no meio do processo); scratch largo em (640,0) nao serve: la
 * mora o atlas da fonte do PicoMenu (corrompia os icones dos botoes). */
static void ppMdecDecodePipToScratch(void) {
    uint16_t w        = s_mdec.pendingPipW;
    uint16_t h        = s_mdec.pendingPipH;
    uint32_t rleWords = s_mdec.pendingPipRleWords;
    int numCols;
    uint32_t sliceWords, outBlocks;

    if (!s_mdec.pendingPipRender) return;
    if (w < 16u || w > 640u || h < 16u || h > 256u || rleWords == 0u)
    {
        s_mdec.pendingPipRender = false;
        s_mdec.pipFrameReady = false;
        return;
    }
    if (!ppMdecEnsurePipBuf()) return; /* sem PSRAM: fica p/ o present legado */

    MDEC1 = MDEC_CTRL_RESET;
    mdecWaitIdle();
    MDEC1 = MDEC_CTRL_DMA_IN | MDEC_CTRL_DMA_OUT;
    MDEC0 = MDEC_CMD_OP_DECODE | MDEC_CMD_FORMAT_16BPP | MDEC_CMD_16BPP_MASK
          | (rleWords & 0xFFFFu);

    uint32_t inBlocks = (rleWords + 31u) >> 5;
    DMA_MADR(DMA_MDEC_IN) = (uint32_t) s_mdec.rleBuf;
    DMA_BCR(DMA_MDEC_IN)  = 32u | (inBlocks << 16);
    DMA_CHCR(DMA_MDEC_IN) = DMA_CHCR_WRITE | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;

    numCols    = (int) (w >> 4);
    // Fallback when the 40-col buffer could not be allocated: store every
    // other column (640 -> 320 subsampled) instead of dropping the frame.
    const int colStep = (numCols > (int) s_mdec.pipColsCap) ? 2 : 1;
    s_mdec.pipStoredCols = (uint16_t) ((numCols + colStep - 1) / colStep);
    sliceWords = 8u * (uint32_t) h; /* 16 * h * 2 / 4 */
    outBlocks  = sliceWords >> 5;
    for (int srcCol = 0, dstCol = 0; srcCol < numCols; srcCol++) {
        /* Skipped columns must still be drained out of the MDEC FIFO or
         * every stored slice shifts by one column (the 640-wide PiP showed
         * the left half stretched 2x). Drain them into sliceBuf as sink. */
        bool stored = (srcCol % colStep) == 0;
        DMA_MADR(DMA_MDEC_OUT) = stored
            ? (uint32_t) (s_mdec.pipFrameBuf + (dstCol * 16 * 256))
            : (uint32_t) s_mdec.sliceBuf;
        if (stored) dstCol++;
        DMA_BCR(DMA_MDEC_OUT)  = 32u | (outBlocks << 16);
        DMA_CHCR(DMA_MDEC_OUT) = DMA_CHCR_READ | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
        for (int t = 0; t < 200000 && (DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE); t++) {
            __asm__ volatile("");
        }
    }
    for (int t = 0; t < 50000 && (DMA_CHCR(DMA_MDEC_IN) & DMA_CHCR_ENABLE); t++) {
        __asm__ volatile("");
    }
    DMA_CHCR(DMA_MDEC_IN)  = 0;
    DMA_CHCR(DMA_MDEC_OUT) = 0;
    s_mdec.pendingPipRender = false;
    s_mdec.pipFrameReady    = true;
}

void ppMdecPresentPip(void) {
    if (!s_mdec.inited || !s_mdec.playing || s_mdec.fullscreen) {
        return;
    }

    if (s_mdec.pipFrameReady) {
        uint32_t presT0 = ppNowTicks();
        /* Fase 2 (VBlank): upload por lote do frame PSRAM p/ o scratch
         * provado (896,0) + quad do lote — sem decode aqui (feito no tick),
         * termina antes do feixe chegar em y161 (sem rasgo horizontal). */
        uint16_t w    = s_mdec.pendingPipW;
        uint16_t h    = s_mdec.pendingPipH;
        uint16_t rawH = s_mdec.pendingPipRawH ? s_mdec.pendingPipRawH : h;
        if (!s_mdec.pipFrameBuf || w < 16u || w > 640u || h < 16u || h > 256u || rawH < 16u || rawH > 256u || s_mdec.pipStoredCols == 0 || s_mdec.pipStoredCols > s_mdec.pipColsCap)
        {
            s_mdec.pipFrameReady = false;
            return;
        }
        /* 640/512-wide sources are anamorphic: their pixels are half-width
         * on a 4:3 display, so physical width in 320-mode units caps at 320.
         * Using the raw 640 here stretched GT2 PiP ~2x horizontally. */
        int aspectW = (w > 320u) ? 320 : (int) w;
        int dstW = (aspectW * PP_MDEC_PIP_H) / (int) rawH;
        int dstH = PP_MDEC_PIP_H;
        int numCols = (int) s_mdec.pipStoredCols;
        int dstXBase, dstY0, dstY1, col0;
        uint8_t vMax;

        if (dstW > PP_MDEC_PIP_W) {
            dstW = PP_MDEC_PIP_W;
            dstH = ((int) rawH * PP_MDEC_PIP_W) / aspectW;
        }
        s_mdec.dbgPipDstW = (uint16_t) dstW;
        s_mdec.dbgPipDstH = (uint16_t) dstH;
        dstXBase = PP_MDEC_PIP_X + (PP_MDEC_PIP_W - dstW) / 2;
        dstY0    = PP_MDEC_PIP_Y + (PP_MDEC_PIP_H - dstH) / 2;
        dstY1    = dstY0 + dstH;
        vMax     = (rawH > 255u) ? 255u
                                 : (uint8_t) ((dstH < (int) rawH) ? rawH : (rawH - 1u));

        waitForDMADone();
        waitForGP0Ready();
        GPU_GP0 = gp0_texpage(PP_MDEC_PIP_TPAGE, false, true);
        GPU_GP0 = gp0_fbOffset1(PP_MDEC_PIP_X, PP_MDEC_PIP_Y);
        GPU_GP0 = gp0_fbOffset2(PP_MDEC_PIP_X + PP_MDEC_PIP_W - 1,
                                PP_MDEC_PIP_Y + PP_MDEC_PIP_H - 1);
        GPU_GP0 = gp0_fbOrigin(0, 0);
        waitForGP0Ready();

        for (col0 = 0; col0 < numCols; col0 += 4) {
            int batch = numCols - col0;
            int k, x0, x1, srcW;
            uint8_t uMax;
            if (batch > 4) batch = 4;
            for (k = 0; k < batch; k++) {
                mdecDmaUploadVram(s_mdec.pipFrameBuf + ((col0 + k) * 16 * 256),
                                  PP_MDEC_PIP_VRAM_X + k * 16, PP_MDEC_PIP_VRAM_Y,
                                  16, (int) rawH);
            }
            x0 = dstXBase + (col0 * dstW) / numCols;
            x1 = dstXBase + ((col0 + batch) * dstW) / numCols;
            if (x1 <= x0) x1 = x0 + 1;
            srcW = batch * 16;
            uMax = (uint8_t) (((x1 - x0) <= srcW) ? srcW : (srcW - 1));
            GPU_GP0 = gp0_flushCache();
            GPU_GP0 = gp0_quad(true, false) | gp0_rgb(0x80, 0x80, 0x80);
            GPU_GP0 = gp0_xy(x0, dstY0);
            GPU_GP0 = gp0_uv(0, 0, 0);
            GPU_GP0 = gp0_xy(x1, dstY0);
            GPU_GP0 = gp0_uv(uMax, 0, PP_MDEC_PIP_TPAGE);
            GPU_GP0 = gp0_xy(x0, dstY1);
            GPU_GP0 = gp0_uv(0, vMax, 0);
            GPU_GP0 = gp0_xy(x1, dstY1);
            GPU_GP0 = gp0_uv(uMax, vMax, 0);
            waitForGP0Ready();
        }

        GPU_GP0 = gp0_texpage(0, false, true);
        GPU_GP0 = gp0_fbOffset1(0, 0);
        GPU_GP0 = gp0_fbOffset2(639, 479);
        GPU_GP0 = gp0_fbOrigin(0, 0);
        waitForGP0Ready();
        s_mdec.dbgPresentUs = ppTicksToUs(ppNowTicks() - presT0);
        if (s_mdec.dbgPresentUs > s_mdec.dbgPresentMaxUs) s_mdec.dbgPresentMaxUs = s_mdec.dbgPresentUs;
        s_mdec.pipFrameReady = false;
        return;
    }

    if (!s_mdec.pendingPipRender) {
        return;
    }
    s_mdec.pendingPipRender = false;

    uint16_t w        = s_mdec.pendingPipW;
    uint16_t h        = s_mdec.pendingPipH;
    uint16_t rawH     = s_mdec.pendingPipRawH ? s_mdec.pendingPipRawH : h;
    uint32_t rleWords = s_mdec.pendingPipRleWords;
    if (w < 16u || w > 640u || h < 16u || h > 256u || rleWords == 0u) return;

    /* Start MDEC DMA0 (RAM -> MDEC, 16bpp) right after UI DMA chain finished
     * inside VBlank (~t = 0.3 ms -> finishes well before beam hits y=161!) */
    MDEC1 = MDEC_CTRL_RESET;
    mdecWaitIdle();
    MDEC1 = MDEC_CTRL_DMA_IN | MDEC_CTRL_DMA_OUT;
    MDEC0 = MDEC_CMD_OP_DECODE | MDEC_CMD_FORMAT_16BPP | MDEC_CMD_16BPP_MASK
          | (rleWords & 0xFFFFu);

    uint32_t inBlocks = (rleWords + 31u) >> 5;
    DMA_MADR(DMA_MDEC_IN) = (uint32_t) s_mdec.rleBuf;
    DMA_BCR(DMA_MDEC_IN)  = 32u | (inBlocks << 16);
    DMA_CHCR(DMA_MDEC_IN) = DMA_CHCR_WRITE | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;

    int numCols = (int) (w >> 4);
    /* PS1 w > 320 movies (512x160, 640x192, 640x224) are horizontally
     * anamorphic on a 4:3 TV (equivalent to 320px wide in square pixels). */
    int aspectW = (w > 320u) ? 320 : (int) w;
    int dstW = (aspectW * PP_MDEC_PIP_H) / (int) rawH;
    int dstH = PP_MDEC_PIP_H;
    if (dstW > PP_MDEC_PIP_W) {
        dstW = PP_MDEC_PIP_W;
        dstH = ((int) rawH * PP_MDEC_PIP_W) / aspectW;
    }
    int dstXBase = PP_MDEC_PIP_X + (PP_MDEC_PIP_W - dstW) / 2;
    int dstY0    = PP_MDEC_PIP_Y + (PP_MDEC_PIP_H - dstH) / 2;
    int dstY1    = dstY0 + dstH;

    uint32_t sliceWords = 8u * (uint32_t) h; /* 16 * h * 2 / 4 */
    uint32_t outBlocks  = sliceWords >> 5;   /* always exact (h % 16 == 0) */
    uint8_t  vMax       = (rawH > 255u) ? 255u
                                        : (uint8_t) ((dstH < (int) rawH) ? rawH : (rawH - 1u));

    /* Set PiP clip & texpage ONCE before the 5-batch loop (saves ~20 GP0 waits!) */
    waitForDMADone();
    waitForGP0Ready();
    GPU_GP0 = gp0_texpage(PP_MDEC_PIP_TPAGE, false, true);
    GPU_GP0 = gp0_fbOffset1(PP_MDEC_PIP_X, PP_MDEC_PIP_Y);
    GPU_GP0 = gp0_fbOffset2(PP_MDEC_PIP_X + PP_MDEC_PIP_W - 1,
                            PP_MDEC_PIP_Y + PP_MDEC_PIP_H - 1);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    waitForGP0Ready();

    for (int col0 = 0; col0 < numCols; col0 += 4) {
        int batch = numCols - col0;
        if (batch > 4) batch = 4;
        for (int k = 0; k < batch; k++) {
            DMA_MADR(DMA_MDEC_OUT) = (uint32_t) s_mdec.sliceBuf;
            DMA_BCR(DMA_MDEC_OUT)  = 32u | (outBlocks << 16);
            DMA_CHCR(DMA_MDEC_OUT) = DMA_CHCR_READ | DMA_CHCR_MODE_SLICE | DMA_CHCR_ENABLE;
            for (int t = 0; t < 200000 && (DMA_CHCR(DMA_MDEC_OUT) & DMA_CHCR_ENABLE); t++) {
                __asm__ volatile("");
            }

            mdecDmaUploadVram(s_mdec.sliceBuf,
                              PP_MDEC_PIP_VRAM_X + k * 16, PP_MDEC_PIP_VRAM_Y,
                              16, (int) rawH);
        }

        int x0 = dstXBase + (col0 * dstW) / numCols;
        int x1 = dstXBase + ((col0 + batch) * dstW) / numCols;
        if (x1 <= x0) x1 = x0 + 1;
        int srcW = batch * 16;
        uint8_t uMax = (uint8_t) (((x1 - x0) <= srcW) ? srcW : (srcW - 1));

        GPU_GP0 = gp0_flushCache();
        GPU_GP0 = gp0_quad(true, false) | gp0_rgb(0x80, 0x80, 0x80);
        GPU_GP0 = gp0_xy(x0, dstY0);
        GPU_GP0 = gp0_uv(0, 0, 0);
        GPU_GP0 = gp0_xy(x1, dstY0);
        GPU_GP0 = gp0_uv(uMax, 0, PP_MDEC_PIP_TPAGE);
        GPU_GP0 = gp0_xy(x0, dstY1);
        GPU_GP0 = gp0_uv(0, vMax, 0);
        GPU_GP0 = gp0_xy(x1, dstY1);
        GPU_GP0 = gp0_uv(uMax, vMax, 0);
        waitForGP0Ready();
    }

    /* Restore full 640x480i clip & texpage ONCE at the end */
    GPU_GP0 = gp0_texpage(0, false, true);
    GPU_GP0 = gp0_fbOffset1(0, 0);
    GPU_GP0 = gp0_fbOffset2(639, 479);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    waitForGP0Ready();

    for (int t = 0; t < 50000 && (DMA_CHCR(DMA_MDEC_IN) & DMA_CHCR_ENABLE); t++) {
        __asm__ volatile("");
    }
    DMA_CHCR(DMA_MDEC_IN)  = 0;
    DMA_CHCR(DMA_MDEC_OUT) = 0;
}

/* ========================================================================= */
/* 6. Public Lifecycle & Playback API                                        */
/* ========================================================================= */

bool ppMdecInit(void) {
    if (s_mdec.inited) return true;
    memset(&s_mdec, 0, sizeof(s_mdec));
    buildVlcTables();

    s_mdec.ringRaw  = (uint8_t *)  malloc(PP_MDEC_RING_SLOTS * PP_MDEC_SLOT_BYTES);
    s_mdec.rleBuf   = (uint16_t *) malloc(PP_MDEC_RLE_HALFWORDS * sizeof(uint16_t));
    s_mdec.rleBufAlt = (uint16_t *) malloc(PP_MDEC_RLE_HALFWORDS * sizeof(uint16_t)); /* optional: NULL disables FS overlap */
    s_mdec.sliceBuf = (uint32_t *) malloc(PP_MDEC_SLICE_BYTES);
    /* PiP frame buffer now (early, unfragmented heap); failure only
     * disables decode-to-scratch, video still plays via legacy present. */
    s_mdec.pipColsCap = 40;
    s_mdec.pipFrameBuf = (uint16_t *) malloc(40u * 16u * 256u * 2u);
    if (s_mdec.pipFrameBuf) {
        s_mdec.pipKind = 1;
    } else {
        s_mdec.pipColsCap = 20;
        s_mdec.pipFrameBuf = (uint16_t *) malloc(20u * 16u * 256u * 2u);
        if (s_mdec.pipFrameBuf) s_mdec.pipKind = 2;
    }
    /* pipFrameBuf/pipColsCap/pipKind set by the early alloc above;
     * ppMdecEnsurePipBuf retries the malloc if it failed there. */

    if (!s_mdec.ringRaw || !s_mdec.rleBuf || !s_mdec.sliceBuf) {
        if (s_mdec.ringRaw)  { free(s_mdec.ringRaw);  s_mdec.ringRaw  = NULL; }
        if (s_mdec.rleBuf)   { free(s_mdec.rleBuf);   s_mdec.rleBuf   = NULL; }
        if (s_mdec.rleBufAlt) { free(s_mdec.rleBufAlt); s_mdec.rleBufAlt = NULL; }
        if (s_mdec.sliceBuf) { free(s_mdec.sliceBuf); s_mdec.sliceBuf = NULL; }
        if (s_mdec.pipFrameBuf) { free(s_mdec.pipFrameBuf); s_mdec.pipFrameBuf = NULL; } s_mdec.pipKind = 0;
        return false;
    }

    for (int i = 0; i < PP_MDEC_RING_SLOTS; i++) {
        s_mdec.slots[i].data  = s_mdec.ringRaw + ((uint32_t) i * PP_MDEC_SLOT_BYTES);
        s_mdec.slots[i].ready = false;
    }

    /* Optional Square AKAO SPU-ADPCM audio buffers (~23.5 KB); video still works if OOM */
    ppAkaoInit();

    mdecInitHardware();

    /* Arm Timer2 (sysclk/8, free-running) as the instrumentation clock without
     * firing IRQ_TIMER2 (preserves the Release 2.5 active IRQ set). */
    g_timer2Ext = 0;
    TIMER_VALUE(2) = 0;
    TIMER_CTRL(2) = TIMER_CTRL_PRESCALE;

    s_mdec.inited = true;
    return true;
}

void ppMdecShutdown(void) {
    if (!s_mdec.inited) return;
    ppMdecStop();
    ppAkaoShutdown();
    if (s_mdec.fullscreen) {
        s_mdec.fullscreen = false;
        mdecRestore640iVideoMode();
    }
    MDEC1 = MDEC_CTRL_RESET;
    /* Disarm the instrumentation timer: no IRQ_TIMER2 from now on. */
    IRQ_MASK &= ~(1 << IRQ_TIMER2);
    TIMER_CTRL(2) = 0;
    mdecMuteXaAudio();

    if (s_mdec.ringRaw)  { free(s_mdec.ringRaw);  s_mdec.ringRaw  = NULL; }
    if (s_mdec.rleBuf)   { free(s_mdec.rleBuf);   s_mdec.rleBuf   = NULL; }
    if (s_mdec.rleBufAlt) { free(s_mdec.rleBufAlt); s_mdec.rleBufAlt = NULL; }
    if (s_mdec.sliceBuf) { free(s_mdec.sliceBuf); s_mdec.sliceBuf = NULL; }
    if (s_mdec.pipFrameBuf) { free(s_mdec.pipFrameBuf); s_mdec.pipFrameBuf = NULL; } s_mdec.pipKind = 0;
    s_mdec.inited = false;
}

void ppMdecClearPipBackdrop(void) {
    /* Use GP0 solid rectangle (1px exact precision) instead of gp0_vramFill(),
     * which hardware-truncates X and W to 16-pixel boundaries! Keep unlockFB=true
     * so all 126 scanlines (even & odd fields in 480i) are cleared cleanly. */
    waitForDMADone();
    waitForGP0Ready();
    GPU_GP0 = gp0_texpage(0, false, true);
    GPU_GP0 = gp0_fbOffset1(0, 0);
    GPU_GP0 = gp0_fbOffset2(639, 479);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    GPU_GP0 = gp0_rectangle(false, false, false) | gp0_rgb(0, 0, 0);
    GPU_GP0 = gp0_xy(PP_MDEC_PIP_X, PP_MDEC_PIP_Y);
    GPU_GP0 = gp0_xy(PP_MDEC_PIP_W, PP_MDEC_PIP_H);
    waitForGP0Ready();
}

bool ppMdecPlay(uint32_t startLba, uint32_t sectors,
                uint16_t width, uint16_t height, uint16_t totalFrames) {
    if (!s_mdec.inited && !ppMdecInit()) {
        s_mdec.lastPlayError = 1;
        return false;
    }
    s_mdec.lastPlayError = 0;
    ppMdecStop();
    ppAkaoStop();
    s_mdec.pendingPipRender = false;
    s_mdec.pipFrameReady    = false;
    fsOverlapReset();

    for (int i = 0; i < PP_MDEC_RING_SLOTS; i++) {
        s_mdec.slots[i].ready = false;
    }
    s_mdec.ringWrite       = 0;
    s_mdec.ringRead        = 0;
    s_mdec.cdSectorPending = false;
    s_mdec.asmActive       = false;
    s_mdec.asmLastFrameNum = 0;
    s_mdec.nonStrCount     = 0;
    s_mdec.sectorsSeen     = 0;

    s_mdec.startLba    = startLba;
    s_mdec.endLba      = startLba + sectors;
    s_mdec.curLba      = startLba;
    s_mdec.curFrame    = 0;
    s_mdec.totalFrames = totalFrames;
    s_mdec.width       = width;
    s_mdec.height      = height;
    s_mdec.eof         = false;
    s_mdec.paused      = false;
    s_mdec.doubleSpeed = mdecDetectDoubleSpeed(startLba, sectors);
    s_mdec.playing     = true;
    s_mdec.lastInt1Vb  = g_vblankCounter;

    mdecInitHardware();
    mdecEnableXaAudio();

    if (!s_mdec.fullscreen) {
        ppMdecClearPipBackdrop();
    } else if (mdecTargetFsW(width) != s_mdec.fsMaxW) {
        mdecSetFullscreenVideoMode();
    } else {
        /* Clear both vertical buffers cleanly when switching movies in FS
         * so letterbox/pillarbox bars match the new movie's dimensions */
        bool isPal  = (GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL;
        int  fbH    = isPal ? 256 : 240;
        int  clearW = s_mdec.fsWide16 ? (int) s_mdec.fsMaxW : 480;
        waitForDMADone();
        waitForGP0Ready();
        GPU_GP0 = gp0_vramFill();
        GPU_GP0 = gp0_xy(0, 0);
        GPU_GP0 = gp0_xy(clearW, fbH);
        waitForGP0Ready();
        GPU_GP0 = gp0_vramFill();
        GPU_GP0 = gp0_xy(0, fbH);
        GPU_GP0 = gp0_xy(clearW, fbH);
        waitForGP0Ready();
    }

    if (!mdecStartCdStream(startLba)) {
        s_mdec.playing = false;
        s_mdec.lastPlayError = 2;
        return false;
    }
    return true;
}

void ppMdecStop(void) {
    if (!s_mdec.playing && !s_mdec.paused && g_cdromInt1Hook == NULL) return;
    s_mdec.playing          = false;
    s_mdec.paused           = false;
    s_mdec.eof              = false;
    s_mdec.pendingPipRender = false;
    mdecPauseCdStream();
    mdecMuteXaAudio();
    ppAkaoStop();
    for (int i = 0; i < PP_MDEC_RING_SLOTS; i++) {
        s_mdec.slots[i].ready = false;
    }
}

void ppMdecPause(void) {
    if (!s_mdec.playing || s_mdec.paused || s_mdec.eof) return;
    s_mdec.paused           = true;
    s_mdec.pendingPipRender = false;
    mdecPauseCdStream();
    mdecMuteXaAudio();
    ppAkaoStop();

    /* Query exact real CD-ROM head position via GETLOC_P and back up by any
     * frames still sitting unrendered in the ring buffer, so Resume continues
     * from the EXACT paused frame instead of jumping forward! */
    issueCDROMCommand(CDROM_CMD_GETLOC_P, NULL, 0);
    waitForINT3();
    if (waitingForInt5 && cdromRespLength >= 8) {
        int base = (cdromRespLength >= 9) ? 1 : 0;
        uint32_t absF = ((uint32_t) cdrom_decodeBCD(cdromResponse[base + 5]) * 60u +
                         (uint32_t) cdrom_decodeBCD(cdromResponse[base + 6])) * 75u +
                        (uint32_t) cdrom_decodeBCD(cdromResponse[base + 7]);
        uint32_t headLba = (absF > 150u) ? (absF - 150u) : 0u;
        if (headLba >= s_mdec.startLba && headLba < s_mdec.endLba) {
            uint32_t buffered = (s_mdec.asmLastFrameNum > s_mdec.curFrame)
                                    ? (s_mdec.asmLastFrameNum - s_mdec.curFrame) : 0u;
            if (buffered > 4u) buffered = 4u;
            uint32_t spf = s_mdec.sectorsPerFrame ? s_mdec.sectorsPerFrame : 10u;
            uint32_t back = (buffered + 1u) * spf;
            if (headLba > s_mdec.startLba + back) {
                s_mdec.curLba = headLba - back;
            } else {
                s_mdec.curLba = s_mdec.startLba;
            }
        }
    }

    if (s_mdec.fullscreen) {
        /* Draw "|| PAUSADO" immediately on the currently displayed frame */
        mdecUploadFsOsd(s_mdec.curDispBaseY, true, s_mdec.curLabel);
        s_mdec.osdClearFrames = 2u;
    }
}

void ppMdecResume(void) {
    if (!s_mdec.playing || !s_mdec.paused) return;
    for (int i = 0; i < PP_MDEC_RING_SLOTS; i++) {
        s_mdec.slots[i].ready = false;
    }
    s_mdec.ringWrite   = 0;
    s_mdec.ringRead    = 0;
    s_mdec.cdSectorPending = false;
    s_mdec.asmActive   = false;
    s_mdec.nonStrCount = 0;
    s_mdec.sectorsSeen = 0;
    s_mdec.eof         = false;
    s_mdec.paused      = false;
    s_mdec.lastInt1Vb  = g_vblankCounter;
    /* The ring was just reset: any in-flight overlap VLC/upload state is
     * stale (and its frame stamps would span the pause). Drop it. */
    fsOverlapReset();
    if (s_mdec.fullscreen) {
        s_mdec.osdClearFrames = 2u;
    }

    mdecEnableXaAudio();
    uint32_t resumeLba = (s_mdec.curLba >= s_mdec.startLba && s_mdec.curLba < s_mdec.endLba)
                             ? s_mdec.curLba : s_mdec.startLba;
    if (!mdecStartCdStream(resumeLba)) {
        s_mdec.playing = false;
    }
}

bool ppMdecSetFullscreen(bool fullscreen) {
    if (s_mdec.fullscreen == fullscreen) return false;
    s_mdec.fullscreen       = fullscreen;
    s_mdec.pendingPipRender = false;
    fsOverlapReset();

    if (fullscreen) {
        /* Entering fullscreen while already playing: keep OSD clean (hidden) */
        s_mdec.pendingFsFlip  = false;
        s_mdec.osdActive      = false;
        s_mdec.osdClearFrames = 0u;
        ppMdecClearPipBackdrop();
        mdecSetFullscreenVideoMode();
        if (s_mdec.paused) {
            mdecUploadFsOsd(s_mdec.curDispBaseY, true, s_mdec.curLabel);
            s_mdec.osdClearFrames = 2u;
        }
    } else {
        s_mdec.pendingFsFlip  = false;
        s_mdec.osdActive      = false;
        s_mdec.osdClearFrames = 0u;
        mdecRestore640iVideoMode();
    }
    return true;
}

void ppMdecSetCurrentLabel(const char *label) {
    if (!label) {
        s_mdec.curLabel[0] = '\0';
        return;
    }
    strncpy(s_mdec.curLabel, label, sizeof(s_mdec.curLabel) - 1u);
    s_mdec.curLabel[sizeof(s_mdec.curLabel) - 1u] = '\0';
}

void ppMdecShowFsOsd(const char *label, int durationFrames) {
    if (!s_mdec.fullscreen || !label || durationFrames <= 0) return;
    strncpy(s_mdec.osdText, label, sizeof(s_mdec.osdText) - 1u);
    s_mdec.osdText[sizeof(s_mdec.osdText) - 1u] = '\0';
    s_mdec.osdEndVb       = g_vblankCounter + (uint32_t) durationFrames;
    s_mdec.osdActive      = true;
    s_mdec.osdClearFrames = 0u;
}

void ppMdecPresentVblank(void) {
    if (s_mdec.fullscreen && s_mdec.pendingFsFlip) {
        /* Tear-free flip at a VBlank edge, counted explicitly: fsFlipVb was
         * captured when the hidden buffer finished rendering. The main loop
         * called waitForVblank() just before us, consuming the latest edge.
         * If that edge happened AFTER the render finished (counter advanced
         * past fsFlipVb), we are right at that edge's VBlank — flip now and
         * save a whole frame period vs the old unconditional second wait.
         * If no edge happened after the render (the consumed edge was stale,
         * from during the decode), wait for the next fresh edge as before. */
        waitForDMADone();
        waitForGP0Ready();
        if ((int32_t) (g_vblankCounter - s_mdec.fsFlipVb) <= 0) {
            vblank = false;
            while (!vblank) {
                __asm__ volatile("");
            }
            vblank = false;
        }
        GPU_GP1 = gp1_fbOffset(0, s_mdec.pendingFsBaseY);
        s_mdec.curDispBaseY  = s_mdec.pendingFsBaseY;
        s_mdec.pendingFsFlip = false;
    }
}

bool ppMdecTick(void) {
    if (!s_mdec.inited || !s_mdec.playing) return false;

    /* Expire temporary Fullscreen OSD strictly by real hardware VBlank clock
     * (g_vblankCounter) so 3 seconds is ALWAYS 3.0s regardless of decode FPS! */
    if (s_mdec.fullscreen && !s_mdec.paused && s_mdec.osdActive) {
        if ((int32_t) (g_vblankCounter - s_mdec.osdEndVb) >= 0) {
            s_mdec.osdActive      = false;
            s_mdec.osdClearFrames = 2u;
        }
    }

    if (s_mdec.paused) return false;

    ppMdecPumpPendingCd();

    /* Pump Square AKAO SPU-ADPCM audio on every 60 Hz tick (independent of
     * video frame cadence) so Chrono Cross Disc 1 & 2 stay 100% glitch-free! */
    ppAkaoPump();

    /* FS overlap pipeline (all widths <=640px): VLC of the next frame
     * interleaved with slice uploads of the current one. */
    if (s_mdec.fullscreen && s_mdec.rleBufAlt) {
        bool busy = s_mdec.vlcActive || s_mdec.mdecBusy || s_mdec.pendRleWords != 0u;
        MdecFrameSlot *head = &s_mdec.slots[s_mdec.ringRead];
        if (busy || !head->ready || head->width <= 640u) {
            return ppMdecTickFsOverlap();
        }
    }

    /* PiP overlap: same stepper interleaved with decode-to-scratch slices. */
    if (!s_mdec.fullscreen && s_mdec.rleBufAlt) {
        bool busy = s_mdec.vlcActive || s_mdec.pipBusy || s_mdec.pendRleWords != 0u;
        MdecFrameSlot *head = &s_mdec.slots[s_mdec.ringRead];
        if (busy || !head->ready || (head->width <= 640u && ppMdecEnsurePipBuf())) {
            return ppMdecTickPipOverlap();
        }
    }

    MdecFrameSlot *slot = &s_mdec.slots[s_mdec.ringRead];
    if (!slot->ready) {
        if (s_mdec.eof) {
            ppMdecStop();
            s_mdec.eof = true;
        }
        return false;
    }

    atomic_signal_fence(memory_order_acquire);
    {
        uint32_t tickT0 = ppNowTicks();
        uint32_t tickVb0 = g_vblankCounter;
        if (!mdecRenderFrame(slot)) {
            s_mdec.dbgVlcRejects++;
        }
        s_mdec.dbgTickUs = ppTicksToUs(ppNowTicks() - tickT0);
        s_mdec.dbgVbDelta = g_vblankCounter - tickVb0;
        if (s_mdec.dbgTickUs > s_mdec.dbgTickMaxUs) {
            s_mdec.dbgTickMaxUs = s_mdec.dbgTickUs;
            s_mdec.dbgTickMaxVb = s_mdec.dbgVbDelta;
        }
        s_mdec.dbgValid = true;
        /* A tick now spans up to ~4 VBlanks; pump AKAO again after the
         * render so SPU-ADPCM slots never starve between tick starts. */
        ppAkaoPump();
    }
    /* Advance consumer index BEFORE releasing slot so an INT1 cannot reuse
     * this slot while ringRead still points to it (eliminates SPSC race!) */
    s_mdec.ringRead = (s_mdec.ringRead + 1) % PP_MDEC_RING_SLOTS;
    atomic_signal_fence(memory_order_release);
    slot->ready = false;
    return true;
}

bool ppMdecDbgStats(char *out, size_t cap) {
    if (!out || cap < 8u || !s_mdec.dbgValid) return false;
    snprintf(out, cap, "U%u X%u D%u C%u P%u S%u",
             (unsigned) s_mdec.dbgAkaoUnderruns,
             (unsigned) (s_mdec.dbgLostSectors + s_mdec.dbgDma3Timeouts),
             (unsigned) s_mdec.dbgRingDrops,
             (unsigned) s_mdec.dbgChunkAborts,
             (unsigned) s_mdec.dbgAkaoPairs,
             (unsigned) s_mdec.dbgUnderrunStaging);
    return true;
}

bool ppMdecDbgStatsPip(char *out, size_t cap) {
    if (!out || cap < 8u || !s_mdec.dbgValid) return false;
    snprintf(out, cap, "U%u X%u D%u C%u P%u G%ux%u",
             (unsigned) s_mdec.dbgAkaoUnderruns,
             (unsigned) (s_mdec.dbgLostSectors + s_mdec.dbgDma3Timeouts),
             (unsigned) s_mdec.dbgRingDrops,
             (unsigned) s_mdec.dbgChunkAborts,
             (unsigned) s_mdec.dbgAkaoPairs,
             (unsigned) s_mdec.dbgPipDstW,
             (unsigned) s_mdec.dbgPipDstH);
    return true;
}

int      ppMdecLastError(void)    { return s_mdec.lastPlayError; }
bool     ppMdecIsPlaying(void)    { return s_mdec.playing; }
bool     ppMdecIsPaused(void)     { return s_mdec.paused; }
bool     ppMdecIsEof(void)        { return s_mdec.eof; }
bool     ppMdecIsFullscreen(void) { return s_mdec.fullscreen; }
bool     ppMdecIsStalled(void) {
    return s_mdec.playing && !s_mdec.paused && !s_mdec.eof &&
           (uint32_t) (g_vblankCounter - s_mdec.lastInt1Vb) >= 35u;
}
uint32_t ppMdecCurrentFrame(void) { return s_mdec.curFrame; }
uint32_t ppMdecTotalFrames(void)  { return s_mdec.totalFrames; }
uint16_t ppMdecWidth(void)        { return s_mdec.width; }
uint16_t ppMdecHeight(void)       { return s_mdec.height; }

#endif /* !PP_MDEC_HOST_TEST */
