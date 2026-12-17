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
