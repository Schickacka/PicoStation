/* PS1 Memory Card slot 1 raw SIO0 + PicoStation Config PS1 save. */
#include "pm_memcard.h"
#include "pm_crc32.h"

#include <string.h>

#include "ps1/registers.h"
#include "psxproject/irq.h"
#include "psxproject/delay.h"
#include "controller.h"
#include "gpu.h"

#define MC_TIMEOUT 200000u
#define MC_ACK_TIMEOUT 20000u
#define MC_CMD_READ   0x52u
#define MC_CMD_WRITE  0x57u
#define MC_SELECT     0x81u
#define MC_ID1        0x5Cu
#define MC_ID1_ALT    0x5Au
#define MC_ID2        0x5Du
#define MC_GOOD       0x47u
#define MC_WRITE_OK   0x47u


static volatile bool s_mc_lastAck = false;

/* exchange one byte on SIO0 slot 1; returns received byte.
 *
 * /ACK polarity on PS1 SIO_STAT: SIO_STAT_DSR = 1 when /ACK active, 0 idle;
 * /ACK pulse ~2-4us. SIO_STAT_IRQ is *latched* in hardware (+ IRQ_SIO0).
 * Clear SIO_CTRL_ACKNOWLEDGE + IRQ latch BEFORE sending; enable SIO_CTRL_DSR_IRQ_ENABLE;
 * wait SIO_STAT_IRQ with timeout; wait !(SIO_STAT_DSR) with timeout; safe empty slot. */
static uint8_t mc_exchange_ex(uint8_t tx, bool waitAck) {
    uint32_t t = 0;
    s_mc_lastAck = false;

    /* clear prior latched ack first, then arm DSR IRQ (matches controller.c order) */
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    if (waitAck) {
        SIO_CTRL(0) |= SIO_CTRL_DSR_IRQ_ENABLE;
    } else {
        SIO_CTRL(0) &= (uint16_t)~SIO_CTRL_DSR_IRQ_ENABLE;
    }
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);

    /* wait TX ready BEFORE sending */
    while (!(SIO_STAT(0) & SIO_STAT_TX_NOT_FULL) && t++ < MC_TIMEOUT) { }

    SIO_DATA(0) = tx;

    t = 0;
    while (!(SIO_STAT(0) & SIO_STAT_TX_NOT_FULL) && t++ < MC_TIMEOUT) { }
    t = 0;
    while (!(SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) && t++ < MC_TIMEOUT) { }
    uint8_t rx = SIO_DATA(0);

    if (waitAck) {
        /* wait latched /ACK IRQ (SIO_STAT_IRQ + IRQ_SIO0) with safe timeout */
        t = 0;
        while (!(SIO_STAT(0) & SIO_STAT_IRQ) && !(IRQ_STAT & (1u << IRQ_SIO0)) && t++ < MC_ACK_TIMEOUT) { }
        bool irq = (SIO_STAT(0) & SIO_STAT_IRQ) != 0u;

        /* wait /ACK deasserted: !(SIO_STAT_DSR) with safe timeout */
        t = 0;
        while ((SIO_STAT(0) & SIO_STAT_DSR) && t++ < MC_ACK_TIMEOUT) { }

        s_mc_lastAck = ((SIO_STAT(0) & SIO_STAT_IRQ) != 0u) || irq;
    }

    /* clear latched ack/IRQ afterward (controller.c order) */
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);
    return rx;
}

static uint8_t mc_exchange(uint8_t tx) {
    return mc_exchange_ex(tx, true);
}

static uint8_t mc_exchange_noack(uint8_t tx) {
    return mc_exchange_ex(tx, false);
}

static void mc_select(void) {
    SIO_MODE(0) = (uint16_t)(SIO_MODE_BAUD_DIV16 | SIO_MODE_DATA_8 | SIO_MODE_PARITY_NONE);
    SIO_BAUD(0) = 0x0088u;
    SIO_CTRL(0) = (uint16_t)(SIO_CTRL_DTR | SIO_CTRL_TX_ENABLE | SIO_CTRL_RX_ENABLE |
                             SIO_CTRL_ACKNOWLEDGE | SIO_CTRL_DSR_IRQ_ENABLE | SIO_CTRL_CS_PORT_1);
    (void)SIO_DATA(0);
    delayMicroseconds(20);
}

static void mc_deselect(void) {
    SIO_CTRL(0) &= (uint16_t)~SIO_CTRL_DTR;
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    delayMicroseconds(20);
}

static uint8_t mc_frame_checksum(uint8_t msb, uint8_t lsb, const uint8_t *data, uint32_t len) {
    uint8_t c = (uint8_t)(msb ^ lsb);
    for (uint32_t i = 0; i < len; i++) c ^= data[i];
    return c;
}

/* read one 128-byte frame `frame` into `out`. frame = block*64 + idx.
 * Matches exact Sony PS1 / sd2psXtd / OWMC SIO0 Read ('R' = 0x52) wire sequence. */
static bool mc_read_frame(uint16_t frame, uint8_t *out) {
    uint8_t msb = (uint8_t)(frame >> 8);
    uint8_t lsb = (uint8_t)(frame & 0xFFu);
    mc_select();
    mc_exchange(MC_SELECT);
    if (!s_mc_lastAck) { mc_deselect(); return false; }
    mc_exchange(MC_CMD_READ);
    if (!s_mc_lastAck) { mc_deselect(); return false; }
    uint8_t id1 = mc_exchange(0x00);
    uint8_t id2 = mc_exchange(0x00);
    if (id1 != MC_ID1_ALT || id2 != MC_ID2) { mc_deselect(); return false; }
    mc_exchange(msb);
    mc_exchange(lsb);
    uint8_t ack1 = mc_exchange(0x00);
    uint8_t ack2 = mc_exchange(0x00);
    uint8_t echoMsb = mc_exchange(0x00);
    uint8_t echoLsb = mc_exchange(0x00);
    uint8_t sum = (uint8_t)(msb ^ lsb);
    for (int i = 0; i < 128; i++) { out[i] = mc_exchange(0x00); sum ^= out[i]; }
    uint8_t gotSum = mc_exchange(0x00);
    uint8_t good = mc_exchange_noack(0x00); /* final 0x47 has NO /ACK on PS1 */
    mc_deselect();
    return ack1 == MC_ID1 && ack2 == MC_ID2 &&
           echoMsb == msb && echoLsb == lsb &&
           gotSum == sum && good == MC_GOOD;
}

/* write one 128-byte frame `frame`.
 * Matches exact Sony PS1 / sd2psXtd / OWMC SIO0 Write ('W' = 0x57) wire sequence. */
static bool mc_write_frame(uint16_t frame, const uint8_t *data) {
    uint8_t msb = (uint8_t)(frame >> 8);
    uint8_t lsb = (uint8_t)(frame & 0xFFu);
    uint8_t sum = mc_frame_checksum(msb, lsb, data, 128u);
    mc_select();
    mc_exchange(MC_SELECT);
    if (!s_mc_lastAck) { mc_deselect(); return false; }
    mc_exchange(MC_CMD_WRITE);
    if (!s_mc_lastAck) { mc_deselect(); return false; }
    uint8_t id1 = mc_exchange(0x00);
    uint8_t id2 = mc_exchange(0x00);
    if (id1 != MC_ID1_ALT || id2 != MC_ID2) { mc_deselect(); return false; }
    mc_exchange(msb);
    uint8_t echoMsb = mc_exchange(lsb);
    for (int i = 0; i < 128; i++) mc_exchange(data[i]);
    mc_exchange(sum);
    uint8_t ack1 = mc_exchange(0x00);
    uint8_t ack2 = mc_exchange(0x00);
    uint8_t res = mc_exchange_noack(0x00); /* final 0x47 has NO /ACK on PS1 */
    mc_deselect();
    delayMicroseconds(150);
    return echoMsb == msb && ack1 == MC_ID1 && ack2 == MC_ID2 && res == MC_WRITE_OK;
}

static void mc_restore_controller(void) { initControllerBus(); }

_Static_assert(sizeof(PicoCfgPayload) <= MC_FRAME_SIZE, "PicoCfgPayload must fit in 1 MC frame");

/* 16x16 color icon + 16-color CLUT for OWMC / MemCard PRO. */
static void mc_build_icon(uint8_t *clut_out, uint8_t *bitmap_out) {
    /* 16 colors: 0=transparent,1=PS1 blue,2=white,3=red,4=yellow, rest grey */
    uint16_t clut[16] = {0x0000, 0x7C00, 0x7FFF, 0x001F, 0x03FF, 0x7FFF, 0x4210, 0x2108,
                         0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000};
    /* PS1 15-bit: 0xRRRRR GGGGG BBBBB; make blue = 0x7C00 */
    clut[1] = 0x7C00; clut[2] = 0x7FFF; clut[3] = 0x001F;
    memcpy(clut_out, clut, 32);
    memset(bitmap_out, 0, 128);
    /* simple border + inner block using colors 1/2 */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint8_t c;
            if (x < 2 || y < 2 || x >= 14 || y >= 14) c = 2;
            else if (x >= 5 && x < 11 && y >= 5 && y < 11) c = 3;
            else c = 1;
            uint8_t *px = bitmap_out + (y * 16 + x) / 2;
            if (x & 1) *px = (uint8_t)((*px & 0x0Fu) | (c << 4));
            else       *px = (uint8_t)((*px & 0xF0u) | c);
        }
    }
}

bool pmMcPresent(void) {
    waitForDMADone(); waitForGP0Ready();
    uint8_t tmp[128];
    bool ok = mc_read_frame(0, tmp);
    mc_restore_controller();
    if (!ok) return false;
    return tmp[0] == 'M' && tmp[1] == 'C';
}

bool pmMcReadSave(PicoCfgPayload *out) {
    waitForDMADone(); waitForGP0Ready();

    uint8_t f0[MC_FRAME_SIZE];
    if (!mc_read_frame(0, f0) || f0[0] != 'M' || f0[1] != 'C') {
        mc_restore_controller();
        return false;
    }

    /* scan directory frames 1..15 (stop immediately on match; max ~17 frames total!) */
    uint16_t foundBlock = 0;
    uint8_t entry[MC_FRAME_SIZE];
    for (uint16_t i = 0; i < MC_MAX_BLOCKS; i++) {
        if (!mc_read_frame((uint16_t)(i + 1u), entry)) {
            mc_restore_controller();
            return false;
        }
        if (entry[0] == 0x51u && memcmp(entry + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME)) == 0) {
            foundBlock = (uint16_t)(entry[0x08u] | ((uint16_t)entry[0x09u] << 8));
            if (foundBlock == 0 || foundBlock > MC_MAX_BLOCKS) foundBlock = (uint16_t)(i + 1u);
            break;
        }
    }
    if (foundBlock == 0) {
        mc_restore_controller();
        return false;
    }

    /* Read ONLY the payload frame (offset 0x100 = frame 2 of targetBlock) */
    uint8_t pframe[MC_FRAME_SIZE];
    if (!mc_read_frame((uint16_t)(foundBlock * MC_FRAMES_PER_BLOCK + 2u), pframe)) {
        mc_restore_controller();
        return false;
    }
    mc_restore_controller();

    const PicoCfgPayload *p = (const PicoCfgPayload *)pframe;
    if (p->magic != PICO_CFG_MAGIC) return false;
    uint32_t crc = pmCrc32((const uint8_t *)p, sizeof(PicoCfgPayload) - sizeof(uint32_t));
    if (crc != p->crc32) return false;
    memcpy(out, p, sizeof(PicoCfgPayload));
    return true;
}

static bool mc_dir_xor_ok(const uint8_t *e) { uint8_t c=0; for (int i=0;i<127;i++) c^=e[i]; return c==e[127]; }

bool pmMcWriteSave(const PicoCfgPayload *payload) {
    waitForDMADone(); waitForGP0Ready();

    /* Read ONLY frames 0..15 of block 0 (2 KB instead of 8 KB) */
    uint8_t dir[16u * MC_FRAME_SIZE];
    for (uint16_t f = 0; f < 16u; f++) {
        if (!mc_read_frame(f, dir + (uint32_t)f * MC_FRAME_SIZE)) {
            mc_restore_controller();
            return false;
        }
    }

    /* NO write without validating frame 0 + all 15 directory frames */
    if (dir[0] != 'M' || dir[1] != 'C') { mc_restore_controller(); return false; }
    for (uint16_t i = 0; i < MC_MAX_BLOCKS; i++) {
        const uint8_t *e = dir + ((uint32_t)i + 1u) * MC_FRAME_SIZE;
        if (!mc_dir_xor_ok(e)) { mc_restore_controller(); return false; }
    }

    int dirSlot = -1;
    uint16_t targetBlock = 0;
    bool reuse = false;

    for (uint16_t i = 0; i < MC_MAX_BLOCKS; i++) {
        const uint8_t *e = dir + ((uint32_t)i + 1u) * MC_FRAME_SIZE;
        if (e[0] == 0x51u && memcmp(e + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME)) == 0) {
            dirSlot = (int)i;
            uint16_t b = (uint16_t)(e[0x08u] | ((uint16_t)e[0x09u] << 8));
            targetBlock = (b >= 1 && b <= MC_MAX_BLOCKS) ? b : (uint16_t)(i + 1u);
            reuse = true;
            break;
        }
    }
    if (!reuse) {
        bool usedBlock[MC_MAX_BLOCKS + 1] = {0}; usedBlock[0] = true;
        for (uint16_t i = 0; i < MC_MAX_BLOCKS; i++) {
            const uint8_t *e = dir + ((uint32_t)i + 1u) * MC_FRAME_SIZE;
            uint8_t st = e[0];
            if (dirSlot < 0 && (st == 0xA0u || st == 0x00u)) dirSlot = (int)i;
            if (st == 0x51u || st == 0x52u || st == 0x53u || st == 0x54u) {
                uint16_t b = (uint16_t)(e[0x08u] | ((uint16_t)e[0x09u] << 8));
                if (b >= 1 && b <= MC_MAX_BLOCKS) usedBlock[b] = true; else usedBlock[i + 1u] = true;
            }
        }
        for (uint16_t b = 1; b <= MC_MAX_BLOCKS; b++) if (!usedBlock[b]) { targetBlock = b; break; }
        if (dirSlot < 0 || targetBlock == 0) { mc_restore_controller(); return false; }
    }

    /* Build ONLY frames 0, 1, 2 (384 B) of targetBlock */
    uint8_t s_head[3u * MC_FRAME_SIZE];
    memset(s_head, 0, sizeof(s_head));
    s_head[0] = 'S'; s_head[1] = 'C'; s_head[2] = 0x11; s_head[3] = 0x01;
    {
        const char *title = MC_SAVE_TITLE;
        size_t tl = strlen(title);
        if (tl > 64) tl = 64;
        memcpy(s_head + 0x04, title, tl);
    }
    mc_build_icon(s_head + 0x60, s_head + 0x80);
    memcpy(s_head + PICO_CFG_PAYLOAD_OFF, payload, sizeof(PicoCfgPayload));

    /* Write ONLY frames 0, 1, 2 of targetBlock (3 frames instead of 64!) */
    uint16_t baseFrame = (uint16_t)(targetBlock * MC_FRAMES_PER_BLOCK);
    for (uint16_t f = 0; f < 3u; f++) {
        if (!mc_write_frame((uint16_t)(baseFrame + f), s_head + (uint32_t)f * MC_FRAME_SIZE)) {
            mc_restore_controller();
            return false;
        }
    }

    /* Update ONLY dirSlot's 128-byte frame and write ONLY that 1 directory frame */
    uint8_t *e = dir + ((uint32_t)dirSlot + 1u) * MC_FRAME_SIZE;
    memset(e, 0, MC_FRAME_SIZE);
    e[0] = 0x51u; e[0x04u] = (uint8_t)(MC_BLOCK_SIZE & 0xFFu); e[0x05u] = (uint8_t)((MC_BLOCK_SIZE >> 8) & 0xFFu);
    e[0x08u] = (uint8_t)(targetBlock & 0xFFu); e[0x09u] = (uint8_t)((targetBlock >> 8) & 0xFFu);
    memcpy(e + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME));
    { uint8_t c = 0; for (int i = 0; i < 127; i++) c ^= e[i]; e[127] = c; }
    bool ok = mc_write_frame((uint16_t)(dirSlot + 1), e);

    /* Read back ONLY payload frame + updated dir frame to verify integrity */
    bool verified = false;
    if (ok) {
        uint8_t rpay[MC_FRAME_SIZE];
        uint8_t rdir[MC_FRAME_SIZE];
        if (mc_read_frame((uint16_t)(baseFrame + 2u), rpay) &&
            mc_read_frame((uint16_t)(dirSlot + 1), rdir)) {
            const PicoCfgPayload *pp = (const PicoCfgPayload *)rpay;
            uint32_t crc = pmCrc32((const uint8_t *)pp, sizeof(PicoCfgPayload) - sizeof(uint32_t));
            bool payOk = (pp->magic == PICO_CFG_MAGIC && crc == pp->crc32);
            bool dirOk = (rdir[0] == 0x51u &&
                          memcmp(rdir + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME)) == 0 &&
                          mc_dir_xor_ok(rdir));
            verified = payOk && dirOk;
        }
    }
    mc_restore_controller();
    return ok && verified;
}
