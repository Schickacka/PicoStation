/* PS1 Memory Card raw SIO0 (multi-slot 0/1) + PicoStation Config PS1 save. */
#include "pm_memcard_core.h"
#include "pm_crc32.h"

#include <string.h>

#include "ps1/registers.h"
#include "psxproject/irq.h"
#include "psxproject/delay.h"
#include "psxproject/system.h"
#include "controller.h"
#include "gpu.h"

#define MC_TIMEOUT           200000u
#define MC_ACK_TIMEOUT       20000u
#define MC_WRITE_ACK_TIMEOUT 120000u
#define MC_RETRIES           3
#define MC_WRITE_RETRIES     10
#define MC_CMD_READ    0x52u
#define MC_CMD_WRITE   0x57u
#define MC_SELECT      0x81u
#define MC_ID1         0x5Cu
#define MC_ID1_ALT     0x5Au
#define MC_ID2         0x5Du
#define MC_GOOD        0x47u
#define MC_WRITE_OK    0x47u

static volatile bool s_mc_lastAck = false;
static uint8_t s_mc_lastWriteStage = 0;
static uint8_t s_mc_lastWriteVal = 0;
static uint8_t s_mc_lastMismatchOff = 0;
static uint8_t s_mc_lastMismatchExp = 0;
static uint8_t s_mc_lastMismatchGot = 0;
static uint8_t s_mc_lastWriteFlag = 0;

void pmMcGetLastWriteDiag(uint8_t *stage, uint8_t *val) {
    if (stage) *stage = s_mc_lastWriteStage;
    if (val)   *val   = s_mc_lastWriteVal;
}

void pmMcGetLastWriteMismatch(uint8_t *offset, uint8_t *expected, uint8_t *got) {
    if (offset)   *offset   = s_mc_lastMismatchOff;
    if (expected) *expected = s_mc_lastMismatchExp;
    if (got)      *got      = s_mc_lastMismatchGot;
}

uint8_t pmMcGetLastWriteFlag(void) {
    return s_mc_lastWriteFlag;
}

/* Exchange one byte on SIO0; returns received byte.
 *
 * /ACK polarity on PS1 SIO_STAT: SIO_STAT_DSR = 1 when /ACK active, 0 idle;
 * /ACK pulse ~2-4us. SIO_STAT_IRQ is *latched* in hardware (+ IRQ_SIO0).
 * Clear SIO_CTRL_ACKNOWLEDGE + IRQ latch BEFORE sending; enable SIO_CTRL_DSR_IRQ_ENABLE;
 * wait SIO_STAT_IRQ with timeout; wait !(SIO_STAT_DSR) with timeout; safe empty slot. */
static uint8_t mc_exchange_ex(uint8_t tx, bool waitAck, uint32_t ackTimeout) {
    uint32_t t = 0;
    s_mc_lastAck = false;

    /* Clear prior latched ack first, then arm DSR IRQ (matches controller.c order) */
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    if (waitAck) {
        SIO_CTRL(0) |= SIO_CTRL_DSR_IRQ_ENABLE;
    } else {
        SIO_CTRL(0) &= (uint16_t)~SIO_CTRL_DSR_IRQ_ENABLE;
    }
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);

    /* Wait TX ready BEFORE sending */
    while (!(SIO_STAT(0) & SIO_STAT_TX_NOT_FULL) && t++ < MC_TIMEOUT) { }

    SIO_DATA(0) = tx;

    t = 0;
    while (!(SIO_STAT(0) & SIO_STAT_TX_NOT_FULL) && t++ < MC_TIMEOUT) { }
    t = 0;
    while (!(SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) && t++ < MC_TIMEOUT) { }
    uint8_t rx = SIO_DATA(0);

    if (waitAck) {
        /* Wait latched /ACK IRQ (SIO_STAT_IRQ + IRQ_SIO0) with safe timeout */
        t = 0;
        while (!(SIO_STAT(0) & SIO_STAT_IRQ) && !(IRQ_STAT & (1u << IRQ_SIO0)) && t++ < ackTimeout) { }
        bool irq = (SIO_STAT(0) & SIO_STAT_IRQ) != 0u;

        /* Wait /ACK deasserted: !(SIO_STAT_DSR) with safe timeout */
        t = 0;
        while ((SIO_STAT(0) & SIO_STAT_DSR) && t++ < ackTimeout) { }

        s_mc_lastAck = ((SIO_STAT(0) & SIO_STAT_IRQ) != 0u) || irq;
    }

    /* Clear latched ack/IRQ afterward (controller.c order) */
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);
    return rx;
}

static uint8_t mc_exchange(uint8_t tx) {
    return mc_exchange_ex(tx, true, MC_ACK_TIMEOUT);
}

static uint8_t mc_exchange_write(uint8_t tx) {
    return mc_exchange_ex(tx, true, MC_WRITE_ACK_TIMEOUT);
}

static uint8_t mc_exchange_noack(uint8_t tx) {
    return mc_exchange_ex(tx, false, MC_ACK_TIMEOUT);
}

static void mc_select(int slot) {
    uint16_t portBit = slot ? SIO_CTRL_CS_PORT_2 : SIO_CTRL_CS_PORT_1;
    SIO_MODE(0) = (uint16_t)(SIO_MODE_BAUD_DIV1 | SIO_MODE_DATA_8 | SIO_MODE_PARITY_NONE);
    SIO_BAUD(0) = (uint16_t)(F_CPU / 250000);
    SIO_CTRL(0) = (uint16_t)(SIO_CTRL_TX_ENABLE | SIO_CTRL_RX_ENABLE |
                             SIO_CTRL_ACKNOWLEDGE | SIO_CTRL_DSR_IRQ_ENABLE | portBit);
    while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
        (void)SIO_DATA(0);
    }
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);
    SIO_CTRL(0) |= SIO_CTRL_DTR;
    delayMicroseconds(20);
}

static void mc_deselect(void) {
    SIO_CTRL(0) &= (uint16_t)~SIO_CTRL_DTR;
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);
    delayMicroseconds(20);
}

/* Read one 128-byte frame `frame` into `out` from `slot` (0/1). frame = block*64 + idx.
 * Matches exact Sony PS1 / sd2psXtd / OWMC SIO0 Read ('R' = 0x52) wire sequence. */
static bool mc_read_frame_once(int slot, uint16_t frame, uint8_t *out) {
    uint8_t msb = (uint8_t)(frame >> 8);
    uint8_t lsb = (uint8_t)(frame & 0xFFu);
    bool reenable = disableInterrupts();

    mc_select(slot);
    mc_exchange(MC_SELECT);
    if (!s_mc_lastAck) { mc_deselect(); if (reenable) enableInterrupts(); return false; }
    mc_exchange(MC_CMD_READ);
    if (!s_mc_lastAck) { mc_deselect(); if (reenable) enableInterrupts(); return false; }
    uint8_t id1 = mc_exchange(0x00);
    uint8_t id2 = mc_exchange(0x00);
    if (id1 != MC_ID1_ALT || id2 != MC_ID2) { mc_deselect(); if (reenable) enableInterrupts(); return false; }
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

    if (reenable) enableInterrupts();
    return ack1 == MC_ID1 && ack2 == MC_ID2 &&
           echoMsb == msb && echoLsb == lsb &&
           gotSum == sum && good == MC_GOOD;
}

static bool mc_read_frame(int slot, uint16_t frame, uint8_t *out) {
    for (int a = 0; a < MC_RETRIES; a++) {
        if (mc_read_frame_once(slot, frame, out)) return true;
        delayMicroseconds(100);
    }
    return false;
}

/* Write-only select/deselect matching Sony BIOS pad.c (baud 0x88, ctrl portBit|0x1003,
 * no RX_ENABLE during write, ctrl=0 on deselect). Does NOT touch read path helpers. */
static void mc_select_write(int slot) {
    uint16_t portBit = slot ? SIO_CTRL_CS_PORT_2 : SIO_CTRL_CS_PORT_1;
    SIO_MODE(0) = (uint16_t)(SIO_MODE_BAUD_DIV1 | SIO_MODE_DATA_8 | SIO_MODE_PARITY_NONE);
    SIO_BAUD(0) = 0x0088u;
    SIO_CTRL(0) = (uint16_t)(SIO_CTRL_TX_ENABLE | SIO_CTRL_ACKNOWLEDGE |
                             SIO_CTRL_DSR_IRQ_ENABLE | portBit);
    while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
        (void)SIO_DATA(0);
    }
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);
    SIO_CTRL(0) |= SIO_CTRL_DTR;
    delayMicroseconds(20);
}

static void mc_deselect_write(void) {
    SIO_CTRL(0) = 0u;
    IRQ_STAT = (uint16_t)~(1u << IRQ_SIO0);
    delayMicroseconds(20);
}

/* Write one 128-byte frame `frame` to `slot` (0/1).
 * Matches exact Sony PS1 / sd2psXtd / OWMC SIO0 Write ('W' = 0x57) wire sequence. */
static bool mc_write_frame_once(int slot, uint16_t frame, const uint8_t *data) {
    uint8_t msb = (uint8_t)(frame >> 8);
    uint8_t lsb = (uint8_t)(frame & 0xFFu);
    uint8_t sum = mc_frame_checksum(msb, lsb, data, 128u);
    s_mc_lastWriteStage = 0;
    s_mc_lastWriteVal = 0;
    bool reenable = disableInterrupts();

    mc_select_write(slot);
    mc_exchange_write(MC_SELECT);
    if (!s_mc_lastAck) { s_mc_lastWriteStage = 1; s_mc_lastWriteVal = 0x81u; mc_deselect_write(); if (reenable) enableInterrupts(); return false; }
    uint8_t flag = mc_exchange_write(MC_CMD_WRITE);
    s_mc_lastWriteFlag = flag;
    if (!s_mc_lastAck) { s_mc_lastWriteStage = 2; s_mc_lastWriteVal = flag; mc_deselect_write(); if (reenable) enableInterrupts(); return false; }
    uint8_t id1 = mc_exchange(0x00);
    uint8_t id2 = mc_exchange(0x00);
    if (id1 != MC_ID1_ALT || id2 != MC_ID2) {
        s_mc_lastWriteStage = 3;
        s_mc_lastWriteVal = (id1 != MC_ID1_ALT) ? id1 : id2;
        mc_deselect_write();
        if (reenable) enableInterrupts();
        return false;
    }
    mc_exchange(msb);
    (void)mc_exchange(lsb);
    for (int i = 0; i < 128; i++) {
        mc_exchange(data[i]);
    }
    mc_exchange_write(sum);
    uint8_t ack1 = mc_exchange_write(0x00);
    uint8_t ack2 = mc_exchange_write(0x00);
    uint8_t res = mc_exchange_noack(0x00); /* final 0x47 has NO /ACK on PS1 */
    mc_deselect_write();

    if (reenable) enableInterrupts();
    if (ack1 != MC_ID1 || ack2 != MC_ID2 || res != MC_WRITE_OK) {
        s_mc_lastWriteStage = 8;
        s_mc_lastWriteVal = res;
        return false;
    }
    delayMicroseconds(20000);
    return true;
}

static bool mc_write_frame_raw(int slot, uint16_t frame, const uint8_t *data) {
    for (int a = 0; a < MC_WRITE_RETRIES; a++) {
        if (mc_write_frame_once(slot, frame, data)) {
            return true;
        }
        delayMicroseconds(12000u + (uint32_t)a * 4000u);
    }
    return false;
}

static bool mc_write_frame(int slot, uint16_t frame, const uint8_t *data) {
    uint8_t verify[MC_FRAME_SIZE];
    for (int a = 0; a < MC_WRITE_RETRIES; a++) {
        if (mc_write_frame_once(slot, frame, data)) {
            bool readOk = mc_read_frame_once(slot, frame, verify);
            if (!readOk) {
                delayMicroseconds(15000);
                readOk = mc_read_frame_once(slot, frame, verify);
            }
            if (!readOk) {
                s_mc_lastWriteStage = 7;
                s_mc_lastWriteVal = 0xFFu;
            } else if (memcmp(verify, data, MC_FRAME_SIZE) != 0) {
                uint8_t mmOff = 0;
                for (uint8_t i = 0; i < (uint8_t)MC_FRAME_SIZE; i++) {
                    if (verify[i] != data[i]) { mmOff = i; break; }
                }
                s_mc_lastWriteStage = 9;
                s_mc_lastWriteVal = verify[mmOff];
                s_mc_lastMismatchOff = mmOff;
                s_mc_lastMismatchExp = data[mmOff];
                s_mc_lastMismatchGot = verify[mmOff];
            } else {
                return true;
            }
        }
        delayMicroseconds(12000u + (uint32_t)a * 4000u);
    }
    return false;
}

static void mc_restore_controller(void) { initControllerBus(); }

_Static_assert(sizeof(PicoCfgPayload) <= MC_FRAME_SIZE, "PicoCfgPayload must fit in 1 MC frame");

bool pmMcPresentSlot(int slot) {
    waitForDMADone(); waitForGP0Ready();
    uint8_t tmp[128];
    bool ok = mc_read_frame_once(slot, 0, tmp);
    if (!ok) {
        delayMicroseconds(100);
        ok = mc_read_frame_once(slot, 0, tmp);
    }
    mc_restore_controller();
    return ok;
}

bool pmMcPresent(void) {
    waitForDMADone(); waitForGP0Ready();
    uint8_t tmp[128];
    bool ok = mc_read_frame_once(0, 0, tmp);
    if (!ok) {
        delayMicroseconds(100);
        ok = mc_read_frame_once(0, 0, tmp);
    }
    mc_restore_controller();
    if (!ok) return false;
    return tmp[0] == 'M' && tmp[1] == 'C';
}

bool pmMcReadFrame(int slot, uint16_t frame, uint8_t *out128) {
    if (!out128 || frame >= 1024u) return false;
    waitForDMADone(); waitForGP0Ready();
    bool ok = mc_read_frame(slot, frame, out128);
    mc_restore_controller();
    return ok;
}

bool pmMcWriteFrame(int slot, uint16_t frame, const uint8_t *data128) {
    if (!data128 || frame >= 1024u) return false;
    waitForDMADone(); waitForGP0Ready();
    bool ok = mc_write_frame(slot, frame, data128);
    mc_restore_controller();
    return ok;
}

bool pmMcWriteFrameNoVerify(int slot, uint16_t frame, const uint8_t *data128) {
    if (!data128 || frame >= 1024u) return false;
    waitForDMADone(); waitForGP0Ready();
    bool ok = mc_write_frame_raw(slot, frame, data128);
    mc_restore_controller();
    return ok;
}

bool pmMcReadBlock(int slot, uint8_t block, uint8_t *out8192) {
    if (!out8192 || block < 1u || block > MC_MAX_BLOCKS) return false;
    waitForDMADone(); waitForGP0Ready();
    uint16_t base = (uint16_t)block * MC_FRAMES_PER_BLOCK;
    for (uint16_t f = 0; f < MC_FRAMES_PER_BLOCK; f++) {
        if (!mc_read_frame(slot, (uint16_t)(base + f),
                           out8192 + (uint32_t)f * MC_FRAME_SIZE)) {
            mc_restore_controller();
            return false;
        }
    }
    mc_restore_controller();
    return true;
}

bool pmMcWriteBlock(int slot, uint8_t block, const uint8_t *data8192) {
    if (!data8192 || block < 1u || block > MC_MAX_BLOCKS) return false;
    waitForDMADone(); waitForGP0Ready();
    uint16_t base = (uint16_t)block * MC_FRAMES_PER_BLOCK;
    for (uint16_t f = 0; f < MC_FRAMES_PER_BLOCK; f++) {
        if (!mc_write_frame(slot, (uint16_t)(base + f),
                            data8192 + (uint32_t)f * MC_FRAME_SIZE)) {
            mc_restore_controller();
            return false;
        }
        if (f + 1u < MC_FRAMES_PER_BLOCK) {
            delayMicroseconds(17000);
        }
    }
    mc_restore_controller();
    return true;
}

bool pmMcReadSave(PicoCfgPayload *out) {
    waitForDMADone(); waitForGP0Ready();

    uint8_t f0[MC_FRAME_SIZE];
    if (!mc_read_frame(0, 0, f0) || f0[0] != 'M' || f0[1] != 'C') {
        mc_restore_controller();
        return false;
    }

    /* Scan directory frames 1..15 (stop immediately on match; max ~17 frames total!) */
    uint16_t foundBlock = 0;
    uint8_t entry[MC_FRAME_SIZE];
    for (uint16_t i = 0; i < MC_MAX_BLOCKS; i++) {
        if (!mc_read_frame(0, (uint16_t)(i + 1u), entry)) {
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
    if (!mc_read_frame(0, (uint16_t)(foundBlock * MC_FRAMES_PER_BLOCK + 2u), pframe)) {
        mc_restore_controller();
        return false;
    }
    mc_restore_controller();

    return mc_decode_payload(pframe, out);
}

static bool mc_dir_xor_ok(const uint8_t *e) { uint8_t c=0; for (int i=0;i<127;i++) c^=e[i]; return c==e[127]; }

bool pmMcWriteSave(const PicoCfgPayload *payload) {
    waitForDMADone(); waitForGP0Ready();

    /* Read ONLY frames 0..15 of block 0 (2 KB instead of 8 KB) */
    uint8_t dir[16u * MC_FRAME_SIZE];
    for (uint16_t f = 0; f < 16u; f++) {
        if (!mc_read_frame(0, f, dir + (uint32_t)f * MC_FRAME_SIZE)) {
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
            targetBlock = (uint16_t)(i + 1u);
            reuse = true;
            break;
        }
    }
    if (!reuse) {
        for (uint16_t i = 0; i < MC_MAX_BLOCKS; i++) {
            const uint8_t *e = dir + ((uint32_t)i + 1u) * MC_FRAME_SIZE;
            uint8_t st = e[0];
            if (st == 0xA0u || st == 0xA1u || st == 0xA2u || st == 0xA3u || st == 0x00u) {
                dirSlot = (int)i;
                targetBlock = (uint16_t)(dirSlot + 1u);
                break;
            }
        }
        if (dirSlot < 0 || targetBlock == 0) { mc_restore_controller(); return false; }
    }

    /* Build ONLY frames 0, 1, 2 (384 B) of targetBlock */
    uint8_t s_head[3u * MC_FRAME_SIZE];
    mc_build_save_head(s_head, payload);

    /* Write ONLY frames 0, 1, 2 of targetBlock (3 frames instead of 64!) */
    uint16_t baseFrame = (uint16_t)(targetBlock * MC_FRAMES_PER_BLOCK);
    for (uint16_t f = 0; f < 3u; f++) {
        if (!mc_write_frame(0, (uint16_t)(baseFrame + f), s_head + (uint32_t)f * MC_FRAME_SIZE)) {
            mc_restore_controller();
            return false;
        }
        delayMicroseconds(17000);
    }

    /* Update ONLY dirSlot's 128-byte frame and write ONLY that 1 directory frame */
    uint8_t *e = dir + ((uint32_t)dirSlot + 1u) * MC_FRAME_SIZE;
    memset(e, 0, MC_FRAME_SIZE);
    e[0] = 0x51u; e[0x04u] = (uint8_t)(MC_BLOCK_SIZE & 0xFFu); e[0x05u] = (uint8_t)((MC_BLOCK_SIZE >> 8) & 0xFFu);
    e[0x08u] = 0xFFu; e[0x09u] = 0xFFu;
    memcpy(e + 0x0Au, MC_SAVE_NAME, strlen(MC_SAVE_NAME));
    { uint8_t c = 0; for (int i = 0; i < 127; i++) c ^= e[i]; e[127] = c; }
    bool ok = mc_write_frame(0, (uint16_t)(dirSlot + 1), e);

    /* Read back ONLY payload frame + updated dir frame to verify integrity */
    bool verified = false;
    if (ok) {
        uint8_t rpay[MC_FRAME_SIZE];
        uint8_t rdir[MC_FRAME_SIZE];
        if (mc_read_frame(0, (uint16_t)(baseFrame + 2u), rpay) &&
            mc_read_frame(0, (uint16_t)(dirSlot + 1), rdir)) {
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
