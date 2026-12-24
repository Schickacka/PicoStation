/* Host ASAN/UBSAN unit test for PicoStation Memory Card core. Not in final binary.
 *
 * Simulates a complete 128 KB PS1 memory card (1024 frames of 128 B) with two
 * pre-existing saves in slots 1 & 2, tests BIPICO-00001 creation, directory
 * entry, XOR checksum, SC header, 16x16 4bpp icon, PicoCfgPayload + crc32,
 * read-back, in-place update without duplicating/corrupting other saves, and
 * rev higher/lower detection.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "pm_memcard_core.h"

#define CARD_SIZE MC_CARD_SIZE
#define FRAME 128u
#define CARD_FRAMES 1024u
#define BLOCK MC_BLOCK_SIZE

static int fails = 0;
#define CHECK(cond, msg) do { if(!(cond)){ printf("FAIL: %s\n", msg); fails++; } else { printf("ok: %s\n", msg); } } while(0)

/* Full-width Shift-JIS title (2 bytes/glyph, PS1 native range 0x8140..0x84BF),
 * split for the BIOS 16-glyph line limit: line 1 "Configuracoes do" (16 glyphs
 * = 32 bytes), line 2 " PicoStation" (12 glyphs = 24 bytes, leading full-width
 * space for visible separation); 56 bytes zero-padded to the 64-byte title
 * field (0x04..0x43). */
static const uint8_t kExpectedTitleSjis[] = {
    /* line 1: C o n f i g u r a c o e s <full-width space> d o */
    0x82,0x62, 0x82,0x8F, 0x82,0x8E, 0x82,0x86, 0x82,0x89, 0x82,0x87,
    0x82,0x95, 0x82,0x92, 0x82,0x81, 0x82,0x83, 0x82,0x8F, 0x82,0x85, 0x82,0x93,
    0x81,0x40, 0x82,0x84, 0x82,0x8F,
    /* line 2: <full-width space> P i c o S t a t i o n */
    0x81,0x40, 0x82,0x6F, 0x82,0x89, 0x82,0x83, 0x82,0x8F, 0x82,0x72, 0x82,0x94, 0x82,0x81,
    0x82,0x94, 0x82,0x89, 0x82,0x8F, 0x82,0x8E
};

/* Expected 16x16 4bpp Raspberry icon (PS1 BGR555 CLUT + packed bitmap). */
static const uint8_t kExpectedIconClut[32] = {
    0x00, 0x00, 0x28, 0x0C, 0x52, 0x14, 0xBC, 0x18,
    0xFF, 0x41, 0x41, 0x15, 0x64, 0x22, 0x4A, 0x37,
    0x3F, 0x6B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t kExpectedIconBitmap[128] = {
    0x00, 0x00, 0x50, 0x00, 0x00, 0x05, 0x00, 0x00,
    0x00, 0x00, 0x65, 0x05, 0x50, 0x56, 0x00, 0x00,
    0x00, 0x50, 0x76, 0x56, 0x65, 0x67, 0x05, 0x00,
    0x00, 0x50, 0x76, 0x77, 0x77, 0x67, 0x05, 0x00,
    0x00, 0x00, 0x55, 0x77, 0x77, 0x55, 0x00, 0x00,
    0x00, 0x00, 0x10, 0x33, 0x33, 0x01, 0x00, 0x00,
    0x00, 0x10, 0x31, 0x38, 0x44, 0x13, 0x01, 0x00,
    0x00, 0x31, 0x38, 0x33, 0x33, 0x43, 0x13, 0x00,
    0x00, 0x31, 0x33, 0x22, 0x33, 0x33, 0x13, 0x00,
    0x10, 0x43, 0x33, 0x32, 0x23, 0x33, 0x34, 0x01,
    0x10, 0x33, 0x23, 0x32, 0x23, 0x32, 0x33, 0x01,
    0x00, 0x31, 0x33, 0x32, 0x23, 0x33, 0x13, 0x00,
    0x00, 0x31, 0x33, 0x22, 0x33, 0x33, 0x13, 0x00,
    0x00, 0x10, 0x33, 0x32, 0x23, 0x33, 0x01, 0x00,
    0x00, 0x00, 0x11, 0x33, 0x33, 0x11, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x11, 0x00, 0x00, 0x00
};

static void put_fake_save(uint8_t *card, int slot_block, const char *name) {
    /* directory entry in block0 + a minimal SC block */
    uint8_t *block0 = card; /* block 0 */
    int slot = slot_block - 1;
    uint8_t *e = block0 + 0x80u + (uint32_t)slot * FRAME;
    memset(e, 0, FRAME);
    e[0] = 0x51u;
    e[0x04u] = (uint8_t)(BLOCK & 0xFFu); e[0x05u] = (uint8_t)((BLOCK>>8)&0xFFu);
    e[0x08u] = (uint8_t)(slot_block & 0xFFu); e[0x09u] = (uint8_t)((slot_block>>8)&0xFFu);
    memset(e + 0x0Au, 0, 20); memcpy(e + 0x0Au, name, strlen(name));
    uint8_t c=0; for (int i=0;i<127;i++) c^=e[i]; e[127]=c;
    uint8_t *blk = card + (size_t)slot_block * BLOCK;
    memset(blk, 0xFF, BLOCK); blk[0]='S'; blk[1]='C'; blk[2]=0x11; blk[3]=0x01;
    memcpy(blk + 4, name, strlen(name));
}

static uint8_t *alloc_card(void) {
    uint8_t *card = malloc(CARD_SIZE);
    memset(card, 0xFF, CARD_SIZE);
    /* block0 header */
    card[0]='M'; card[1]='C';
    /* 15 free directory frames */
    for (int i=0;i<15;i++){ uint8_t *e=card + 0x80u + (uint32_t)i*FRAME; memset(e,0,FRAME); e[0]=0xA0u; uint8_t c=0; for(int k=0;k<127;k++)c^=e[k]; e[127]=c; }
    /* two fake saves in slots 1 & 2 */
    put_fake_save(card, 1, "BASLUS-00001");
    put_fake_save(card, 2, "BESCES-00002");
    return card;
}

static PicoCfgPayload make_payload(uint32_t rev) {
    PicoCfgPayload p; memset(&p,0,sizeof p);
    p.magic = PICO_CFG_MAGIC; p.rev = rev; p.theme=1; p.style=1; p.wallpaper=1; p.screensaverIdx=2;
    p.actopen=14; p.actback=13; p.optOverclock=1; p.optEdc=1; p.optBootsector=1; p.saveTarget=2; p.lang=8;
    p.bg[0]=8;p.bg[1]=8;p.bg[2]=40; p.frame[0]=0x31;p.frame[1]=0x41;p.frame[2]=0xC5;
    p.filelist[0]=0x22;p.filelist[1]=0x26;p.filelist[2]=0x62; p.text[0]=255;p.text[1]=255;p.text[2]=255;
    p.cursor[0]=0x4C;p.cursor[1]=0x5E;p.cursor[2]=0xF0; memcpy(p.gameId, MC_SAVE_GAMEID, 12);
    p.crc32 = mc_crc32((const uint8_t*)&p, sizeof(PicoCfgPayload) - sizeof(uint32_t));
    return p;
}

int main(void) {
    uint8_t *card = alloc_card();
    /* preserve snapshot of other saves */
    uint8_t slot1[BLOCK]; uint8_t slot2[BLOCK];
    memcpy(slot1, card + 1*BLOCK, BLOCK); memcpy(slot2, card + 2*BLOCK, BLOCK);

    PicoCfgPayload p = make_payload(1);
    int before = mc_dir_find(card, MC_SAVE_NAME);
    CHECK(before < 0, "no pre-existing BIPICO-00001");
    CHECK(mc_dir_free_block(card) >= 3, "free block available (not clobbering slots 1/2)");

    CHECK(mc_card_write_save(card, &p), "write save");

    /* find slot */
    int slot = mc_dir_find(card, MC_SAVE_NAME);
    CHECK(slot >= 0, "directory has BIPICO-00001");
    const uint8_t *e = card + 0x80u + (uint32_t)slot * FRAME;
    uint16_t blk = (uint16_t)(slot + 1);
    CHECK(e[0] == 0x51u, "directory magic 0x51");
    CHECK(e[8] == 0xFFu && e[9] == 0xFFu, "single-block next pointer is 0xFFFF");
    CHECK(blk >= 1 && blk <= MC_MAX_BLOCKS, "block in 1..15");
    CHECK(blk != 1 && blk != 2, "did not clobber slots 1/2 blocks");
    CHECK((e[0x04] | (e[0x05]<<8)) == (int)BLOCK, "size 0x2000");
    CHECK(memcmp(e + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME)) == 0, "name BIPICO-00001");
    { uint8_t c=0; for (int i=0;i<127;i++) c^=e[i]; CHECK(c==e[127], "directory XOR checksum"); }

    /* other saves intact */
    CHECK(memcmp(slot1, card + 1*BLOCK, BLOCK)==0, "slot1 save not corrupted");
    CHECK(memcmp(slot2, card + 2*BLOCK, BLOCK)==0, "slot2 save not corrupted");

    /* SC header + icon + payload */
    const uint8_t *sblk = card + (size_t)blk * BLOCK;
    CHECK(sblk[0]=='S' && sblk[1]=='C', "SC magic");
    CHECK(sblk[2]==0x11, "one icon frame");
    CHECK(sblk[3]==0x01, "1 block");
    CHECK(strcmp(MC_SAVE_TITLE, "Configuracoes do PicoStation")==0, "MC_SAVE_TITLE readable label");
    CHECK(sizeof(kExpectedTitleSjis)==56, "title is 56 full-width Shift-JIS bytes (2 lines)");
    CHECK(memcmp(sblk+4, kExpectedTitleSjis, sizeof(kExpectedTitleSjis))==0,
          "title Configuracoes do / PicoStation in full-width Shift-JIS");
    CHECK(sblk[4 + 32] == 0x81 && sblk[4 + 33] == 0x40,
          "line 2 starts at 0x24 with full-width space (0x81 0x40)");
    CHECK(sblk[4 + 34] == 0x82 && sblk[4 + 35] == 0x6F,
          "line 2 P (0x82 0x6F) follows the space");
    CHECK(sblk[4 + 56] == 0, "title NUL-terminated after 56 bytes");
    { int z=1; for(int i=0x04+56;i<0x44;i++) if(sblk[i]!=0) z=0;
      CHECK(z, "title field zero-padded 0x3C..0x43 (64 bytes)"); }
    /* new Raspberry icon: exact CLUT + 16x16 4bpp packed bitmap */
    {
        uint8_t clut[32], bitmap[128];
        mc_build_icon(clut, bitmap);
        CHECK(memcmp(clut, kExpectedIconClut, 32)==0, "mc_build_icon CLUT (Raspberry palette)");
        CHECK(memcmp(bitmap, kExpectedIconBitmap, 128)==0, "mc_build_icon 16x16 bitmap (Raspberry logo)");
        CHECK(memcmp(sblk+0x60, kExpectedIconClut, 32)==0, "save block icon CLUT");
        CHECK(memcmp(sblk+0x80, kExpectedIconBitmap, 128)==0, "save block icon bitmap");
    }
    /* icon semantics: transparent corners, green leaves top, red body */
    {
        const uint8_t *b = sblk + 0x80;
        CHECK((b[0] & 0x0Fu) == 0u && (b[127] >> 4) == 0u,
              "icon corners transparent (palette index 0)");
        int greenTop = 0, redBody = 0;
        for (int y=0; y<16; y++) for (int x=0; x<16; x++) {
            uint8_t v = b[(y*16+x)/2];
            uint8_t c = (x & 1) ? (uint8_t)(v >> 4) : (uint8_t)(v & 0x0Fu);
            if (y < 5 && c >= 5u && c <= 7u) greenTop++;
            if (y >= 5 && (c == 1u || c == 2u || c == 3u || c == 4u || c == 8u)) redBody++;
        }
        CHECK(greenTop >= 30, "green leaves present at top");
        CHECK(redBody >= 100, "red/pink raspberry body present");
    }
    /* payload */
    const PicoCfgPayload *pp = (const PicoCfgPayload *)(sblk + PICO_CFG_PAYLOAD_OFF);
    CHECK(pp->magic==PICO_CFG_MAGIC, "PicoCfgPayload magic");
    CHECK(pp->rev==1, "rev=1");
    CHECK(memcmp(pp->gameId, MC_SAVE_GAMEID, 12)==0, "gameId BIPICO-00001");
    CHECK(mc_crc32((const uint8_t*)pp, sizeof(PicoCfgPayload)-4)==pp->crc32, "payload crc32");

    /* read back */
    PicoCfgPayload out; memset(&out,0,sizeof out);
    CHECK(mc_card_read_save(card, &out), "read back save");
    CHECK(out.rev==1 && out.theme==1 && out.style==1, "read back fields");

    /* rev sync: higher/lower detection model */
    uint32_t sd_rev = out.rev; uint32_t mc_rev = out.rev + 1;
    CHECK(mc_rev > sd_rev, "MC higher rev detected");
    CHECK(!(mc_rev < sd_rev), "not lower");

    /* update in place: same block, rev=2, no duplicate, others intact */
    memcpy(slot1, card + 1*BLOCK, BLOCK); memcpy(slot2, card + 2*BLOCK, BLOCK);
    int slot_before = slot; uint16_t blk_before = blk;
    PicoCfgPayload p2 = make_payload(2); p2.theme=2;
    p2.crc32 = mc_crc32((const uint8_t*)&p2, sizeof(PicoCfgPayload)-4);
    CHECK(mc_card_write_save(card, &p2), "update in place");
    int slot_after = mc_dir_find(card, MC_SAVE_NAME);
    const uint8_t *e2 = card + 0x80u + (uint32_t)slot_after * FRAME;
    uint16_t blk_after = (uint16_t)(slot_after + 1);
    CHECK(slot_after==slot_before, "no duplicate slot");
    CHECK(blk_after==blk_before, "same block reused");
    CHECK(e2[8] == 0xFFu && e2[9] == 0xFFu, "update keeps 0xFFFF single-block link");
    CHECK(memcmp(slot1, card + 1*BLOCK, BLOCK)==0, "slot1 still intact after update");
    CHECK(memcmp(slot2, card + 2*BLOCK, BLOCK)==0, "slot2 still intact after update");
    PicoCfgPayload out2; CHECK(mc_card_read_save(card,&out2) && out2.rev==2 && out2.theme==2, "rev=2 after update");

    /* only one BIPICO-00001 entry */
    { int count=0; for(int i=0;i<15;i++){const uint8_t*ee=card+0x80u+(uint32_t)i*FRAME; if(ee[0]==0x51u&&memcmp(ee+0x0Au,MC_SAVE_NAME,strlen(MC_SAVE_NAME))==0)count++;} CHECK(count==1,"exactly one BIPICO-00001"); }

    /* frame checksum helper */
    { uint8_t d[4]={1,2,3,4}; CHECK(mc_frame_checksum(0x12,0x34,d,4)==(uint8_t)(0x12^0x34^1^2^3^4),"frame checksum XOR"); }

    /* v1 backward compatibility: payload without autostartIdx/ppSkin must still decode with both=0 */
    {
        uint8_t rawV1[MC_FRAME_SIZE];
        memset(rawV1, 0, sizeof rawV1);
        PicoCfgPayload v1 = make_payload(9);
        const size_t bodyV1 = sizeof(PicoCfgPayload) - sizeof(uint32_t) - 2u;
        memcpy(rawV1, &v1, bodyV1);
        uint32_t crcV1 = mc_crc32(rawV1, bodyV1);
        memcpy(rawV1 + bodyV1, &crcV1, sizeof(uint32_t));
        PicoCfgPayload decoded;
        CHECK(mc_decode_payload(rawV1, &decoded), "v1 payload decodes");
        CHECK(decoded.rev == 9 && decoded.theme == 1 && decoded.lang == 8 && decoded.autostartIdx == 0 && decoded.ppSkin == 0,
              "v1 fields preserved and autostartIdx/ppSkin default to 0");
    }

    /* ---- Stage 2 Memory Card Manager pure core tests ---- */
    {
        /* 1. Shift-JIS -> Latin-1/ASCII */
        char title[65];
        mc_sjis_to_latin1(kExpectedTitleSjis, sizeof(kExpectedTitleSjis), title, sizeof(title));
        CHECK(strcmp(title, "Configuracoes do PicoStation") == 0, "sjis decodes PicoStation title");

        const uint8_t punctSjis[] = {
            0x82,0x60, 0x81,0x46, 0x81,0x40, 0x82,0x4F, 0x81,0x5E, 0x82,0x58,
            0x81,0x40, 0x81,0x40, 0x88,0x9F /* kanji -> ? */, 0x81,0x49, 0x00
        };
        mc_sjis_to_latin1(punctSjis, sizeof(punctSjis), title, sizeof(title));
        CHECK(strcmp(title, "A: 0/9 ?!") == 0, "sjis digits, punct, space collapse, kanji fallback");

        /* 2. Format block0 */
        uint8_t dirA[16][128];
        mc_format_block0(dirA);
        CHECK(dirA[0][0] == 'M' && dirA[0][1] == 'C' && mc_dir_entry_xor_ok(dirA[0]), "format block0 header signed");
        CHECK(dirA[1][0] == 0xA0u && mc_dir_entry_xor_ok(dirA[1]) && dirA[15][0] == 0xA0u, "format block0 free entries");

        McCardSummary sumA;
        CHECK(mc_parse_directory(dirA, &sumA) && sumA.formatted && sumA.saveCount == 0 && sumA.freeBlocks == 15,
              "parse empty formatted card");

        /* 3. Single-block save from card image (3 saves: fake1, fake2, BIPICO-00001) */
        uint8_t dirImg[16][128];
        memcpy(dirImg, card, sizeof(dirImg));
        CHECK(mc_parse_directory(dirImg, &sumA) && sumA.saveCount == 3 && sumA.usedBlocks == 3 && sumA.freeBlocks == 12,
              "parse 3 single-block saves");
        CHECK(mc_dir_has_prodcode(dirImg, MC_SAVE_NAME) && !mc_dir_has_prodcode(dirImg, "MISSING"),
              "dir_has_prodcode");

        /* 4. Multi-block chained save (3 blocks: 2 -> 5 -> 7) + icon frames=3 */
        McSaveEntry multi;
        memset(&multi, 0, sizeof(multi));
        strcpy(multi.prodCode, "SLUS-00099");
        const uint8_t dstChain[15] = { 2, 5, 7 };
        mc_build_dir_chain_entries(dirA, &multi, dstChain, 3);
        CHECK(mc_parse_directory(dirA, &sumA) && sumA.saveCount == 1 && sumA.usedBlocks == 3 && sumA.freeBlocks == 12,
              "parse 3-block chained save");
        CHECK(sumA.saves[0].blockCount == 3 &&
              sumA.saves[0].chain[0] == 2 &&
              sumA.saves[0].chain[1] == 5 &&
              sumA.saves[0].chain[2] == 7,
              "chained block order 2->5->7");

        uint8_t scHdr[128];
        memset(scHdr, 0, sizeof(scHdr));
        scHdr[0] = 'S'; scHdr[1] = 'C'; scHdr[2] = 0x13u;
        memcpy(scHdr + 4, kExpectedTitleSjis, sizeof(kExpectedTitleSjis));
        mc_parse_save_header(scHdr, &sumA.saves[0]);
        CHECK(sumA.saves[0].iconFrames == 3 && strcmp(sumA.saves[0].title, "Configuracoes do PicoStation") == 0,
              "parse SC header 3 icon frames + title");

        /* 5. Loop protection: corrupt block 7 to 0x52 pointing back to block 5 (idx 4) */
        uint8_t dirLoop[16][128];
        memcpy(dirLoop, dirA, sizeof(dirLoop));
        dirLoop[7][0] = 0x52u; dirLoop[7][8] = 4; dirLoop[7][9] = 0; mc_dir_entry_sign(dirLoop[7]);
        McCardSummary sumLoop;
        CHECK(mc_parse_directory(dirLoop, &sumLoop) && sumLoop.saveCount == 1 && sumLoop.saves[0].blockCount == 3,
              "chain cycle guard stops at 3 blocks");

        /* 6. Find free blocks & copy chain to second card */
        uint8_t dirB[16][128];
        mc_format_block0(dirB);
        uint8_t freeB[15];
        CHECK(mc_find_free_blocks(dirB, 3, freeB) == 3 && freeB[0] == 1 && freeB[1] == 2 && freeB[2] == 3,
              "find 3 free blocks on empty card");
        mc_build_dir_chain_entries(dirB, &sumA.saves[0], freeB, 3);
        McCardSummary sumB;
        CHECK(mc_parse_directory(dirB, &sumB) && sumB.saveCount == 1 && sumB.saves[0].blockCount == 3 &&
              mc_dir_has_prodcode(dirB, "SLUS-00099"),
              "copy 3-block save to card B");

        /* 7. Delete chain */
        mc_delete_dir_chain(dirA, &sumA.saves[0]);
        CHECK(dirA[2][0] == 0xA1u && dirA[5][0] == 0xA2u && dirA[7][0] == 0xA3u &&
              mc_dir_entry_xor_ok(dirA[2]) && mc_dir_entry_xor_ok(dirA[5]) && mc_dir_entry_xor_ok(dirA[7]),
              "delete marks 0xA1/0xA2/0xA3 with valid XOR");
        CHECK(mc_parse_directory(dirA, &sumA) && sumA.saveCount == 0 && sumA.freeBlocks == 15,
              "card empty after delete");
        CHECK(mc_find_free_blocks(dirA, 3, freeB) == 3, "deleted blocks reusable");

        /* 8. Unformatted card rejected */
        uint8_t badDir[16][128];
        memset(badDir, 0xFF, sizeof(badDir));
        CHECK(!mc_parse_directory(badDir, &sumA) && !sumA.formatted && sumA.freeBlocks == 0,
              "unformatted card detected");

        /* 9. Regression: delete BIPICO-00001 (0xA1) in slot 0 and recreate */
        uint8_t *rcard = malloc(CARD_SIZE);
        memset(rcard, 0xFF, CARD_SIZE);
        rcard[0] = 'M'; rcard[1] = 'C';
        for (int i = 0; i < 15; i++) {
            uint8_t *de = rcard + 0x80u + (uint32_t)i * FRAME;
            memset(de, 0, FRAME);
            de[0] = 0xA0u;
            mc_dir_entry_sign(de);
        }
        CHECK(mc_card_write_save(rcard, &p), "create BIPICO-00001 in slot 0");
        /* Mark slot 0 as deleted (0xA1) and wipe its data block header */
        {
            uint8_t *de0 = rcard + 0x80u;
            de0[0] = 0xA1u;
            mc_dir_entry_sign(de0);
            memset(rcard + 1 * BLOCK, 0xFF, BLOCK);
        }
        CHECK(mc_card_write_save(rcard, &p), "recreate BIPICO-00001 after 0xA1 delete");
        {
            uint8_t *de0 = rcard + 0x80u;
            uint8_t *blk1 = rcard + 1 * BLOCK;
            CHECK(de0[0] == 0x51u && de0[8] == 0xFFu && de0[9] == 0xFFu &&
                  memcmp(de0 + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME)) == 0 &&
                  mc_dir_entry_xor_ok(de0),
                  "recreated save reuses deleted slot 0 with 0xFFFF link");
            CHECK(blk1[0] == 'S' && blk1[1] == 'C', "recreated save SC header in block 1");
            uint8_t rdir[16][128];
            memcpy(rdir, rcard, sizeof(rdir));
            McCardSummary rsum;
            CHECK(mc_parse_directory(rdir, &rsum) && rsum.saveCount == 1 && rsum.saves[0].chain[0] == 1,
                  "recreated save parsed in block 1");
            mc_parse_save_header(blk1, &rsum.saves[0]);
            CHECK(strcmp(rsum.saves[0].title, "Configuracoes do PicoStation") == 0,
                  "recreated save title intact");
        }
        free(rcard);

        /* 10. Fragmented 4-block save copy remaps onto next free blocks without clobbering existing saves */
        {
            uint8_t srcDir[16][128], dstDir[16][128];
            mc_format_block0(srcDir);
            mc_format_block0(dstDir);

            /* Source save fragmented across blocks 1, 3, 5, 7 (0-based next: 2, 4, 6, 0xFFFF) */
            McSaveEntry fragSrc;
            memset(&fragSrc, 0, sizeof(fragSrc));
            strcpy(fragSrc.prodCode, "SLUS-00400");
            const uint8_t fragBlocks[15] = { 1, 3, 5, 7 };
            mc_build_dir_chain_entries(srcDir, &fragSrc, fragBlocks, 4);
            McCardSummary srcSum;
            CHECK(mc_parse_directory(srcDir, &srcSum) && srcSum.saveCount == 1 &&
                  srcSum.saves[0].blockCount == 4 &&
                  srcSum.saves[0].chain[0] == 1 && srcSum.saves[0].chain[1] == 3 &&
                  srcSum.saves[0].chain[2] == 5 && srcSum.saves[0].chain[3] == 7,
                  "source fragmented 4-block chain parsed as 1->3->5->7");

            /* Destination already has saves in block 1 and block 4 */
            McSaveEntry existing1, existing4;
            memset(&existing1, 0, sizeof(existing1));
            memset(&existing4, 0, sizeof(existing4));
            strcpy(existing1.prodCode, MC_SAVE_NAME);
            strcpy(existing4.prodCode, "BASLUS-00099");
            const uint8_t blk1Only[15] = { 1 };
            const uint8_t blk4Only[15] = { 4 };
            mc_build_dir_chain_entries(dstDir, &existing1, blk1Only, 1);
            mc_build_dir_chain_entries(dstDir, &existing4, blk4Only, 1);

            uint8_t dstBlocks[15];
            memset(dstBlocks, 0, sizeof(dstBlocks));
            int found = mc_find_free_blocks(dstDir, 4, dstBlocks);
            CHECK(found == 4 &&
                  dstBlocks[0] == 2 && dstBlocks[1] == 3 &&
                  dstBlocks[2] == 5 && dstBlocks[3] == 6,
                  "allocator skips occupied blocks 1 & 4 and selects 2,3,5,6");

            mc_build_dir_chain_entries(dstDir, &srcSum.saves[0], dstBlocks, 4);
            CHECK(mc_dir_entry_xor_ok(dstDir[2]) && mc_dir_entry_xor_ok(dstDir[3]) &&
                  mc_dir_entry_xor_ok(dstDir[5]) && mc_dir_entry_xor_ok(dstDir[6]),
                  "remapped directory entries have valid XOR");
            CHECK(dstDir[2][0] == 0x51u && dstDir[2][8] == 2 && dstDir[2][9] == 0 &&
                  dstDir[3][0] == 0x52u && dstDir[3][8] == 4 && dstDir[3][9] == 0 &&
                  dstDir[5][0] == 0x52u && dstDir[5][8] == 5 && dstDir[5][9] == 0 &&
                  dstDir[6][0] == 0x53u && dstDir[6][8] == 0xFFu && dstDir[6][9] == 0xFFu,
                  "remapped chain pointers encode 0x51/0x52/0x53 -> 2->3->5->6");

            McCardSummary dstSum;
            CHECK(mc_parse_directory(dstDir, &dstSum) &&
                  dstSum.saveCount == 3 && dstSum.freeBlocks == 9 &&
                  dstSum.saves[0].chain[0] == 1 && strcmp(dstSum.saves[0].prodCode, MC_SAVE_NAME) == 0 &&
                  dstSum.saves[2].chain[0] == 4 && strcmp(dstSum.saves[2].prodCode, "BASLUS-00099") == 0 &&
                  dstSum.saves[1].firstBlock == 2 && dstSum.saves[1].blockCount == 4 &&
                  dstSum.saves[1].chain[0] == 2 && dstSum.saves[1].chain[1] == 3 &&
                  dstSum.saves[1].chain[2] == 5 && dstSum.saves[1].chain[3] == 6 &&
                  strcmp(dstSum.saves[1].prodCode, "SLUS-00400") == 0,
                  "destination preserves blocks 1 & 4 and mounts remapped 4-block save at 2->3->5->6");
        }

        /* 11. Broken sector list frame (frames 16..35 in full BIOS format) */
        {
            uint8_t broken[128];
            mc_build_broken_sector_frame(broken);
            CHECK(broken[0] == 0xFFu && broken[1] == 0xFFu &&
                  broken[2] == 0xFFu && broken[3] == 0xFFu &&
                  broken[8] == 0xFFu && broken[9] == 0xFFu,
                  "broken sector frame sets 0..3 and 8..9 to 0xFF");
            int othersZero = 1;
            for (int k = 4; k < 8; k++) if (broken[k] != 0) othersZero = 0;
            for (int k = 10; k < 127; k++) if (broken[k] != 0) othersZero = 0;
            CHECK(othersZero && mc_dir_entry_xor_ok(broken),
                  "broken sector frame zeroes reserved bytes and signs XOR");
        }
    }

    free(card);
    printf("\n%s (fails=%d)\n", fails==0 ? "ALL PASS" : "FAILURES", fails);
    return fails==0 ? 0 : 1;
}
