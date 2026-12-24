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
    for (int i = 0; i < (int)MC_MAX_BLOCKS; i++) {
        const uint8_t *e = block0 + 0x80u + (uint32_t)i * MC_FRAME_SIZE;
        uint8_t st = e[0];
        if (st == 0xA0u || st == 0xA1u || st == 0xA2u || st == 0xA3u || st == 0x00u) return i;
    }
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
    } else {
        slot = mc_dir_free_slot(block0);
        if (slot < 0) return false;
    }
    target = (uint16_t)(slot + 1);
    /* write data block */
    mc_build_save_block(CARD_BLOCK(card, target), payload);
    /* update directory entry; preserve other entries */
    uint8_t *e = block0 + 0x80u + (uint32_t)slot * MC_FRAME_SIZE;
    memset(e, 0, MC_FRAME_SIZE);
    e[0] = 0x51u; e[0x04u] = (uint8_t)(MC_BLOCK_SIZE & 0xFFu); e[0x05u] = (uint8_t)((MC_BLOCK_SIZE >> 8) & 0xFFu);
    e[0x08u] = 0xFFu; e[0x09u] = 0xFFu;
    memset(e + 0x0Au, 0, 20); memcpy(e + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME));
    /* XOR checksum on directory frame (127 bytes -> byte127) */
    { uint8_t c=0; for (int i=0;i<127;i++) c^=e[i]; e[127]=c; }
    return true;
}

/* ============================================================================
 * Memory Card Manager pure helpers (Shift-JIS, multi-block, copy/del/format)
 * ========================================================================== */

static uint16_t mc_rd16le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t mc_rd32le(const uint8_t *p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void mc_wr16le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void mc_wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static char mc_sjis_punct(uint8_t b2) {
    switch (b2) {
        case 0x41u: case 0x43u: return ',';
        case 0x42u: case 0x44u: return '.';
        case 0x46u: return ':';
        case 0x47u: return ';';
        case 0x48u: return '?';
        case 0x49u: return '!';
        case 0x65u: case 0x66u: case 0x8Cu: return '\'';
        case 0x67u: case 0x68u: case 0x8Du: return '"';
        case 0x69u: return '(';
        case 0x6Au: return ')';
        case 0x6Du: case 0x75u: case 0x77u: case 0x79u: return '[';
        case 0x6Eu: case 0x76u: case 0x78u: case 0x7Au: return ']';
        case 0x7Bu: return '+';
        case 0x5Bu: case 0x5Cu: case 0x5Du: case 0x7Cu: return '-';
        case 0x5Eu: return '/';
        case 0x60u: return '~';
        case 0x81u: return '=';
        case 0x90u: return '$';
        case 0x93u: return '%';
        case 0x94u: return '#';
        case 0x95u: return '&';
        case 0x96u: return '*';
        case 0x97u: return '@';
        default:    return '?';
    }
}

void mc_sjis_to_latin1(const uint8_t *sjis, size_t maxBytes, char *out, size_t outSize) {
    size_t i = 0;
    size_t o = 0;
    bool lastSpace = true;

    if (!out || outSize == 0) return;
    if (!sjis || maxBytes == 0) {
        out[0] = '\0';
        return;
    }

    while (i < maxBytes && o + 1 < outSize) {
        uint8_t b = sjis[i];
        char ch = '\0';

        if (b == 0x00u) break;

        if (b >= 0x20u && b <= 0x7Eu) {
            ch = (char)b;
            i += 1;
        } else if (b >= 0xA1u && b <= 0xDFu) {
            ch = '?';
            i += 1;
        } else if ((b >= 0x81u && b <= 0x9Fu) || (b >= 0xE0u && b <= 0xEFu)) {
            uint8_t b2 = (i + 1 < maxBytes) ? sjis[i + 1] : 0u;
            if (b2 == 0x00u) break;
            if (b == 0x81u && b2 == 0x40u) {
                ch = ' ';
            } else if (b == 0x82u && b2 >= 0x4Fu && b2 <= 0x58u) {
                ch = (char)('0' + (int)(b2 - 0x4Fu));
            } else if (b == 0x82u && b2 >= 0x60u && b2 <= 0x79u) {
                ch = (char)('A' + (int)(b2 - 0x60u));
            } else if (b == 0x82u && b2 >= 0x81u && b2 <= 0x9Au) {
                ch = (char)('a' + (int)(b2 - 0x81u));
            } else if (b == 0x81u && b2 >= 0x41u && b2 <= 0x97u) {
                ch = mc_sjis_punct(b2);
            } else {
                ch = '?';
            }
            i += 2;
        } else {
            ch = '?';
            i += 1;
        }

        if (ch == ' ') {
            if (lastSpace) continue;
            lastSpace = true;
        } else {
            lastSpace = false;
        }
        out[o++] = ch;
    }

    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
}

bool mc_dir_entry_xor_ok(const uint8_t *frame128) {
    if (!frame128) return false;
    uint8_t x = 0;
    for (int i = 0; i < 127; i++) x ^= frame128[i];
    return x == frame128[127];
}

void mc_dir_entry_sign(uint8_t *frame128) {
    if (!frame128) return;
    uint8_t x = 0;
    for (int i = 0; i < 127; i++) x ^= frame128[i];
    frame128[127] = x;
}

static void mc_copy_prodcode(char *dst, const uint8_t *src, size_t maxLen) {
    size_t n = 0;
    for (size_t i = 0; i < maxLen && src[i] != 0x00u; i++) {
        dst[n++] = (char)src[i];
    }
    while (n > 0 && dst[n - 1] == ' ') n--;
    dst[n] = '\0';
}

bool mc_parse_directory(const uint8_t dirFrames[16][128], McCardSummary *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!dirFrames || dirFrames[0][0] != 'M' || dirFrames[0][1] != 'C') {
        out->formatted = false;
        out->freeBlocks = 0;
        return false;
    }
    out->formatted = true;

    int usedBlocks = 0;
    for (int i = 0; i < 15; i++) {
        const uint8_t *e = dirFrames[i + 1];
        uint8_t st = e[0];
        if ((st == 0x51u || st == 0x52u || st == 0x53u) && mc_dir_entry_xor_ok(e)) {
            usedBlocks++;
        }
    }

    int saveCount = 0;
    for (int i = 0; i < 15 && saveCount < 15; i++) {
        const uint8_t *e = dirFrames[i + 1];
        if (e[0] != 0x51u || !mc_dir_entry_xor_ok(e)) continue;

        McSaveEntry *s = &out->saves[saveCount];
        memset(s, 0, sizeof(*s));
        s->firstBlock = (uint8_t)(i + 1);
        s->chain[0]   = (uint8_t)(i + 1);
        s->blockCount = 1;
        s->iconFrames = 1;
        s->valid      = true;
        mc_copy_prodcode(s->prodCode, e + 0x0Au, 20u);

        uint32_t fsize = mc_rd32le(e + 4);
        uint16_t next  = mc_rd16le(e + 8);
        bool visited[16] = {0};
        visited[i + 1] = true;

        if (fsize > (uint32_t)MC_BLOCK_SIZE && next < (uint16_t)MC_MAX_BLOCKS) {
            while (next < (uint16_t)MC_MAX_BLOCKS &&
                   s->blockCount < (uint8_t)MC_MAX_BLOCKS &&
                   !visited[next + 1]) {
                const uint8_t *ne = dirFrames[next + 1];
                if (!mc_dir_entry_xor_ok(ne) || (ne[0] != 0x52u && ne[0] != 0x53u)) {
                    break;
                }
                visited[next + 1] = true;
                s->chain[s->blockCount++] = (uint8_t)(next + 1);
                if (ne[0] == 0x53u) break;
                next = mc_rd16le(ne + 8);
            }
        }
        saveCount++;
    }

    out->saveCount  = saveCount;
    out->usedBlocks = usedBlocks;
    out->freeBlocks = (int)MC_MAX_BLOCKS - usedBlocks;
    if (out->freeBlocks < 0) out->freeBlocks = 0;
    return true;
}

void mc_parse_save_header(const uint8_t scFrame0[128], McSaveEntry *entry) {
    if (!entry) return;
    if (!scFrame0 || scFrame0[0] != 'S' || scFrame0[1] != 'C') {
        entry->iconFrames = 1;
        entry->title[0]   = '\0';
        return;
    }

    uint8_t flag = scFrame0[2];
    if (flag == 0x13u)      entry->iconFrames = 3;
    else if (flag == 0x12u) entry->iconFrames = 2;
    else                    entry->iconFrames = 1;

    mc_sjis_to_latin1(scFrame0 + 0x04, 64u, entry->title, sizeof(entry->title));
    if (entry->title[0] == '\0') {
        size_t n = 0;
        while (n + 1 < sizeof(entry->title) && entry->prodCode[n] != '\0') {
            entry->title[n] = entry->prodCode[n];
            n++;
        }
        entry->title[n] = '\0';
    }
}

int mc_find_free_blocks(const uint8_t dirFrames[16][128], int needed, uint8_t outBlocks[15]) {
    if (!dirFrames || needed < 1 || needed > (int)MC_MAX_BLOCKS) return 0;
    int count = 0;
    for (int i = 0; i < 15 && count < needed; i++) {
        const uint8_t *e = dirFrames[i + 1];
        uint8_t st = e[0];
        bool isUsed = ((st == 0x51u || st == 0x52u || st == 0x53u) && mc_dir_entry_xor_ok(e));
        if (!isUsed && ((st & 0xF0u) == 0xA0u || st == 0x00u || !mc_dir_entry_xor_ok(e))) {
            if (outBlocks) outBlocks[count] = (uint8_t)(i + 1);
            count++;
        }
    }
    return count;
}

bool mc_dir_has_prodcode(const uint8_t dirFrames[16][128], const char *prodCode) {
    if (!dirFrames || !prodCode || prodCode[0] == '\0') return false;
    for (int i = 0; i < 15; i++) {
        const uint8_t *e = dirFrames[i + 1];
        if (e[0] != 0x51u || !mc_dir_entry_xor_ok(e)) continue;
        char tmp[21];
        mc_copy_prodcode(tmp, e + 0x0Au, 20u);
        if (strcmp(tmp, prodCode) == 0) return true;
    }
    return false;
}

void mc_build_dir_chain_entries(uint8_t dirFrames[16][128], const McSaveEntry *srcSave,
                                const uint8_t dstBlocks[15], int blockCount) {
    if (!dirFrames || !srcSave || !dstBlocks || blockCount < 1) return;
    if (blockCount > (int)MC_MAX_BLOCKS) blockCount = (int)MC_MAX_BLOCKS;

    for (int k = 0; k < blockCount; k++) {
        uint8_t b = dstBlocks[k];
        if (b < 1u || b > 15u) continue;
        uint8_t *e = dirFrames[b];
        memset(e, 0, 128u);

        if (k == 0) {
            size_t n = 0;
            e[0] = 0x51u;
            mc_wr32le(e + 4, (uint32_t)blockCount * (uint32_t)MC_BLOCK_SIZE);
            while (n < 20u && srcSave->prodCode[n] != '\0') {
                e[0x0Au + n] = (uint8_t)srcSave->prodCode[n];
                n++;
            }
        } else if (k + 1 < blockCount) {
            e[0] = 0x52u;
        } else {
            e[0] = 0x53u;
        }

        uint16_t nextIdx = 0xFFFFu;
        if (k + 1 < blockCount) {
            uint8_t nb = dstBlocks[k + 1];
            if (nb >= 1u && nb <= 15u) nextIdx = (uint16_t)(nb - 1u);
        }
        mc_wr16le(e + 8, nextIdx);
        mc_dir_entry_sign(e);
    }
}

void mc_delete_dir_chain(uint8_t dirFrames[16][128], const McSaveEntry *save) {
    if (!dirFrames || !save) return;
    for (int k = 0; k < (int)save->blockCount && k < (int)MC_MAX_BLOCKS; k++) {
        uint8_t b = save->chain[k];
        if (b < 1u || b > 15u) continue;
        uint8_t *e = dirFrames[b];
        if (e[0] == 0x51u)      e[0] = 0xA1u;
        else if (e[0] == 0x52u) e[0] = 0xA2u;
        else if (e[0] == 0x53u) e[0] = 0xA3u;
        else                    e[0] = 0xA0u;
        mc_dir_entry_sign(e);
    }
}

void mc_build_broken_sector_frame(uint8_t frame128[128]) {
    if (!frame128) return;
    memset(frame128, 0, 128u);
    frame128[0] = 0xFFu;
    frame128[1] = 0xFFu;
    frame128[2] = 0xFFu;
    frame128[3] = 0xFFu;
    frame128[8] = 0xFFu;
    frame128[9] = 0xFFu;
    mc_dir_entry_sign(frame128);
}

void mc_format_block0(uint8_t dirFrames[16][128]) {
    if (!dirFrames) return;
    memset(dirFrames, 0, 16u * 128u);
    dirFrames[0][0] = 'M';
    dirFrames[0][1] = 'C';
    mc_dir_entry_sign(dirFrames[0]);
    for (int i = 1; i < 16; i++) {
        dirFrames[i][0] = 0xA0u;
        dirFrames[i][8] = 0xFFu;
        dirFrames[i][9] = 0xFFu;
        mc_dir_entry_sign(dirFrames[i]);
    }
}
