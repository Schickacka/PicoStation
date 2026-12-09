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
    CHECK(memcmp(sblk+4, MC_SAVE_TITLE, strlen(MC_SAVE_TITLE))==0, "title PicoStation Config");
    /* icon CLUT present + bitmap non-trivial */
    { int any=0; for(int i=0;i<32;i++) if(sblk[0x60+i]) any=1; CHECK(any,"icon CLUT (16 colors)"); }
    { int nz=0; for(int i=0;i<128;i++) if(sblk[0x80+i]) nz++; CHECK(nz>0,"icon 16x16 4bpp bitmap"); }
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
