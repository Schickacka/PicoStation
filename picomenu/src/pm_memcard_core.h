#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pm_memcard.h"

/* Pure (host-testable) PS1 memory-card formatting helpers. No PS1 hardware. */

uint8_t mc_frame_checksum(uint8_t msb, uint8_t lsb, const uint8_t *data, uint32_t len);
void mc_build_icon(uint8_t *clut_out, uint8_t *bitmap_out);
void mc_build_save_head(uint8_t *head /*384: frames 0..2*/, const PicoCfgPayload *payload);
void mc_build_save_block(uint8_t *blk /*8192*/, const PicoCfgPayload *payload);
uint32_t mc_crc32(const uint8_t *data, size_t len);

/* directory in block0 (block0+0x80 + i*128) */
int  mc_dir_find(const uint8_t *block0, const char *name);
int  mc_dir_free_slot(const uint8_t *block0);
int  mc_dir_free_block(const uint8_t *block0);

/* operate on a full 128 KB card image (1024 frames of 128 B) */
#define MC_CARD_SIZE (128u * 1024u)
bool mc_decode_payload(const uint8_t *raw128, PicoCfgPayload *out);
bool mc_card_read_save(uint8_t *card, PicoCfgPayload *out);
bool mc_card_write_save(uint8_t *card, const PicoCfgPayload *payload);

/* ---- Memory Card Manager helpers (pure, host-testable) ---- */
typedef struct {
    uint8_t firstBlock;      /* 1..15 */
    uint8_t blockCount;      /* 1..15 */
    uint8_t chain[15];       /* block numbers 1..15 in order */
    uint8_t iconFrames;      /* 1..3 */
    char    prodCode[21];    /* directory entry name (entry + 0x0A, NUL-terminated) */
    char    title[65];       /* Shift-JIS converted to Latin-1/ASCII */
    bool    valid;
} McSaveEntry;

typedef struct {
    bool        formatted;
    int         saveCount;
    int         usedBlocks;
    int         freeBlocks;
    McSaveEntry saves[15];
} McCardSummary;

void mc_sjis_to_latin1(const uint8_t *sjis, size_t maxBytes, char *out, size_t outSize);
bool mc_dir_entry_xor_ok(const uint8_t *frame128);
void mc_dir_entry_sign(uint8_t *frame128);
bool mc_parse_directory(const uint8_t dirFrames[16][128], McCardSummary *out);
void mc_parse_save_header(const uint8_t scFrame0[128], McSaveEntry *entry);
int  mc_find_free_blocks(const uint8_t dirFrames[16][128], int needed, uint8_t outBlocks[15]);
bool mc_dir_has_prodcode(const uint8_t dirFrames[16][128], const char *prodCode);
void mc_build_dir_chain_entries(uint8_t dirFrames[16][128], const McSaveEntry *srcSave,
                                const uint8_t dstBlocks[15], int blockCount);
void mc_delete_dir_chain(uint8_t dirFrames[16][128], const McSaveEntry *save);
void mc_build_broken_sector_frame(uint8_t frame128[128]);
void mc_format_block0(uint8_t dirFrames[16][128]);
