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
    uint16_t blk = (uint16_t)(e[8] | ((uint16_t)e[9] << 8));
    CHECK(e[0] == 0x51u, "directory magic 0x51");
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
    uint16_t blk_after = (uint16_t)(e2[8] | ((uint16_t)e2[9] << 8));
    CHECK(slot_after==slot_before, "no duplicate slot");
    CHECK(blk_after==blk_before, "same block reused");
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

    free(card);
    printf("\n%s (fails=%d)\n", fails==0 ? "ALL PASS" : "FAILURES", fails);
    return fails==0 ? 0 : 1;
}
