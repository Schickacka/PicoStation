#include "pm_memcard_core.h"
#include <string.h>

uint8_t mc_frame_checksum(uint8_t msb, uint8_t lsb, const uint8_t *data, uint32_t len) {
    uint8_t c = (uint8_t)(msb ^ lsb);
    for (uint32_t i = 0; i < len; i++) c ^= data[i];
    return c;
}

uint32_t mc_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) { crc ^= data[i]; for (int k=0;k<8;k++) crc=(crc>>1)^(0xEDB88320u & (uint32_t)(-(int32_t)(crc&1u))); }
    return ~crc;
}

/* 16x16 4bpp Raspberry icon for OWMC / MemCard PRO (unique shared build:
 * PS1 menu + host tests). Palette index 0 is the transparent background. */
void mc_build_icon(uint8_t *clut_out, uint8_t *bitmap_out) {
    /* PS1 15-bit BGR555 (0BBBBBGGGGGRRRRR); index 0 transparent. */
    static const uint16_t clut[16] = {
        0x0000, /* 0 transparent */
        0x0C28, /* 1 dark maroon outline */
        0x1452, /* 2 deep red seams */
        0x18BC, /* 3 main red body */
        0x41FF, /* 4 pink highlight */
        0x1541, /* 5 dark green leaf outline */
        0x2264, /* 6 mid green leaf */
        0x374A, /* 7 bright green leaf */
        0x6B3F, /* 8 pale pink shine */
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
    };
    static const uint8_t pixels[16][16] = {
        {0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 5, 6, 5, 0, 0, 5, 6, 5, 0, 0, 0, 0},
        {0, 0, 0, 5, 6, 7, 6, 5, 5, 6, 7, 6, 5, 0, 0, 0},
        {0, 0, 0, 5, 6, 7, 7, 7, 7, 7, 7, 6, 5, 0, 0, 0},
        {0, 0, 0, 0, 5, 5, 7, 7, 7, 7, 5, 5, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 1, 3, 3, 3, 3, 1, 0, 0, 0, 0, 0},
        {0, 0, 0, 1, 1, 3, 8, 3, 4, 4, 3, 1, 1, 0, 0, 0},
        {0, 0, 1, 3, 8, 3, 3, 3, 3, 3, 3, 4, 3, 1, 0, 0},
        {0, 0, 1, 3, 3, 3, 2, 2, 3, 3, 3, 3, 3, 1, 0, 0},
        {0, 1, 3, 4, 3, 3, 2, 3, 3, 2, 3, 3, 4, 3, 1, 0},
        {0, 1, 3, 3, 3, 2, 2, 3, 3, 2, 2, 3, 3, 3, 1, 0},
        {0, 0, 1, 3, 3, 3, 2, 3, 3, 2, 3, 3, 3, 1, 0, 0},
        {0, 0, 1, 3, 3, 3, 2, 2, 3, 3, 3, 3, 3, 1, 0, 0},
        {0, 0, 0, 1, 3, 3, 2, 3, 3, 2, 3, 3, 1, 0, 0, 0},
        {0, 0, 0, 0, 1, 1, 3, 3, 3, 3, 1, 1, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0}
    };
    memcpy(clut_out, clut, sizeof(clut));
    memset(bitmap_out, 0, 128);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint8_t c = (uint8_t)(pixels[y][x] & 0x0Fu);
        uint8_t *px = bitmap_out + (y * 16 + x) / 2;
        if (x & 1) *px = (uint8_t)((*px & 0x0Fu) | (uint8_t)(c << 4));
        else       *px = (uint8_t)((*px & 0xF0u) | c);
    }
}

/* Full-width Shift-JIS title (2 bytes per glyph, PS1 native range
 * 0x8140..0x84BF), split into two BIOS lines because the PS1 BIOS breaks
 * lines only when strlen(title) >= 0x20 and shows 16 glyphs per line.
 * Accented Portuguese glyphs (c-cedilla, o-tilde) are not in the BIOS
 * 0x8140..0x84BF full-width range, so ASCII letters are used:
 *   line 1 (0x04..0x23, 16 glyphs = 32 bytes): "Configuracoes do"
 *          (13 letters + 1 full-width space 0x81 0x40 + "do")
 *   line 2 (0x24..0x3B, 12 glyphs = 24 bytes): " PicoStation" (the leading
 *          full-width space keeps a visible gap because the BIOS renders
 *          line 1 and line 2 consecutively on the same label row)
 * Total: 56 bytes, zero-padded to the 64-byte title field (0x04..0x43). */
static const uint8_t kSaveTitleSjis[] = {
    /* Line 1: C o n f i g u r a c o e s <full-width space> d o */
    0x82,0x62, 0x82,0x8F, 0x82,0x8E, 0x82,0x86, 0x82,0x89, 0x82,0x87, 0x82,0x95,
    0x82,0x92, 0x82,0x81, 0x82,0x83, 0x82,0x8F, 0x82,0x85, 0x82,0x93,
    0x81,0x40, 0x82,0x84, 0x82,0x8F,
    /* Line 2: <full-width space> P i c o S t a t i o n */
    0x81,0x40, 0x82,0x6F, 0x82,0x89, 0x82,0x83, 0x82,0x8F, 0x82,0x72, 0x82,0x94, 0x82,0x81,
    0x82,0x94, 0x82,0x89, 0x82,0x8F, 0x82,0x8E
};
_Static_assert(sizeof(kSaveTitleSjis) == 56u, "2-line full-width Shift-JIS title must be 56 bytes");

/* Builds frames 0..2 (384 bytes): SC header, Shift-JIS title (64 bytes,
 * zero-padded), icon CLUT+bitmap, config payload. Shared by SD card image
 * builder and PS1 slot-1 writer so the two paths cannot diverge. */
void mc_build_save_head(uint8_t *head /*384*/, const PicoCfgPayload *payload) {
    memset(head, 0, 3u * MC_FRAME_SIZE);
    head[0] = 'S'; head[1] = 'C'; head[2] = 0x11; head[3] = 0x01;
    memcpy(head + 0x04, kSaveTitleSjis, sizeof(kSaveTitleSjis));
    /* head + 0x04..0x43 is the 64-byte title field; rest remains zero. */
    mc_build_icon(head + 0x60, head + 0x80);
    memcpy(head + PICO_CFG_PAYLOAD_OFF, payload, sizeof(PicoCfgPayload));
}

void mc_build_save_block(uint8_t *s_save /*8192*/, const PicoCfgPayload *payload) {
    memset(s_save, 0xFF, MC_BLOCK_SIZE);
    mc_build_save_head(s_save, payload);
}

int mc_dir_find(const uint8_t *block0, const char *name) {
    size_t nl = strlen(name);
    for (int i = 0; i < (int)MC_MAX_BLOCKS; i++) {
        const uint8_t *e = block0 + 0x80u + (uint32_t)i * MC_FRAME_SIZE;
        if (e[0] == 0x51u && memcmp(e + 0x0Au, name, nl) == 0) return i;
    }
    return -1;
}
int mc_dir_free_slot(const uint8_t *block0) {
    for (int i = 0; i < (int)MC_MAX_BLOCKS; i++) { const uint8_t *e = block0 + 0x80u + (uint32_t)i * MC_FRAME_SIZE; if (e[0]==0xA0u||e[0]==0x00u) return i; }
    return -1;
}
int mc_dir_free_block(const uint8_t *block0) {
    bool used[MC_MAX_BLOCKS + 1] = {0}; used[0] = true;
    for (int i = 0; i < (int)MC_MAX_BLOCKS; i++) { const uint8_t *e = block0 + 0x80u + (uint32_t)i * MC_FRAME_SIZE;
        if (e[0]==0x51u||e[0]==0x52u||e[0]==0x53u||e[0]==0x54u) { uint16_t b=(uint16_t)(e[8]|((uint16_t)e[9]<<8)); if(b>=1&&b<=MC_MAX_BLOCKS) used[b]=true; else used[i+1]=true; } }
    for (int b = 1; b <= (int)MC_MAX_BLOCKS; b++) if (!used[b]) return b;
    return -1;
}

/* ---- full-card model (128 KB) ---- */
#define CARD_BLOCK(card,n) ((card) + (size_t)(n) * MC_BLOCK_SIZE)

bool mc_decode_payload(const uint8_t *raw128, PicoCfgPayload *out) {
    if (!raw128 || !out) return false;
    uint32_t magic = 0;
    memcpy(&magic, raw128, sizeof(uint32_t));
    if (magic != PICO_CFG_MAGIC) return false;

    /* Try v3 layout first (includes autostartIdx + ppSkin before crc32). */
    const size_t bodyV3 = sizeof(PicoCfgPayload) - sizeof(uint32_t);
    uint32_t crcV3 = 0;
    memcpy(&crcV3, raw128 + bodyV3, sizeof(uint32_t));
    if (mc_crc32(raw128, bodyV3) == crcV3) {
        memcpy(out, raw128, sizeof(PicoCfgPayload));
        return true;
    }

    /* Backward-compatible v2 layout (includes autostartIdx, no ppSkin). */
    const size_t bodyV2 = bodyV3 - 1u;
    uint32_t crcV2 = 0;
    memcpy(&crcV2, raw128 + bodyV2, sizeof(uint32_t));
    if (mc_crc32(raw128, bodyV2) == crcV2) {
        memset(out, 0, sizeof(PicoCfgPayload));
        memcpy(out, raw128, bodyV2);
        out->ppSkin = 0u;
        out->crc32 = crcV2;
        return true;
    }

    /* Backward-compatible v1 layout (pre-autostart/ppskin, 2 bytes shorter before crc32). */
    const size_t bodyV1 = bodyV3 - 2u;
    uint32_t crcV1 = 0;
    memcpy(&crcV1, raw128 + bodyV1, sizeof(uint32_t));
    if (mc_crc32(raw128, bodyV1) == crcV1) {
        memset(out, 0, sizeof(PicoCfgPayload));
        memcpy(out, raw128, bodyV1);
        out->autostartIdx = 0u;
        out->ppSkin = 0u;
        out->crc32 = crcV1;
        return true;
    }
    return false;
}

bool mc_card_read_save(uint8_t *card, PicoCfgPayload *out) {
    uint8_t *block0 = CARD_BLOCK(card, 0);
    if (block0[0] != 'M' || block0[1] != 'C') return false;
    int slot = mc_dir_find(block0, MC_SAVE_NAME);
    if (slot < 0) return false;
    const uint8_t *e = block0 + 0x80u + (uint32_t)slot * MC_FRAME_SIZE;
    uint16_t b = (uint16_t)(e[8] | ((uint16_t)e[9] << 8));
    if (b < 1 || b > MC_MAX_BLOCKS) b = (uint16_t)(slot + 1);
    const uint8_t *sblk = CARD_BLOCK(card, b);
    if (sblk[0] != 'S' || sblk[1] != 'C') return false;
    return mc_decode_payload(sblk + PICO_CFG_PAYLOAD_OFF, out);
}

bool mc_card_write_save(uint8_t *card, const PicoCfgPayload *payload) {
    uint8_t *block0 = CARD_BLOCK(card, 0);
    if (block0[0] != 'M' || block0[1] != 'C') return false;
    int slot; uint16_t target;
    int existing = mc_dir_find(block0, MC_SAVE_NAME);
    if (existing >= 0) {
        slot = existing;
        const uint8_t *e = block0 + 0x80u + (uint32_t)slot * MC_FRAME_SIZE;
        uint16_t b = (uint16_t)(e[8] | ((uint16_t)e[9] << 8));
        target = (b >= 1 && b <= MC_MAX_BLOCKS) ? b : (uint16_t)(slot + 1);
    } else {
        slot = mc_dir_free_slot(block0); int tb = mc_dir_free_block(block0);
        if (slot < 0 || tb < 0) return false;
        target = (uint16_t)tb;
    }
    /* write data block */
    mc_build_save_block(CARD_BLOCK(card, target), payload);
    /* update directory entry; preserve other entries */
    uint8_t *e = block0 + 0x80u + (uint32_t)slot * MC_FRAME_SIZE;
    memset(e, 0, MC_FRAME_SIZE);
    e[0] = 0x51u; e[0x04u] = (uint8_t)(MC_BLOCK_SIZE & 0xFFu); e[0x05u] = (uint8_t)((MC_BLOCK_SIZE >> 8) & 0xFFu);
    e[0x08u] = (uint8_t)(target & 0xFFu); e[0x09u] = (uint8_t)((target >> 8) & 0xFFu);
    memset(e + 0x0Au, 0, 20); memcpy(e + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME));
    /* XOR checksum on directory frame (127 bytes -> byte127) */
    { uint8_t c=0; for (int i=0;i<127;i++) c^=e[i]; e[127]=c; }
    return true;
}
