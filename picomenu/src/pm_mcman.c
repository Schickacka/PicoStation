/*
 * PicoMenu - Native 320x240p Memory Card Manager (Slots 1 & 2)
 * with dynamic Game ID mounting from SD card (OWMC / MemCard PRO / SD2PSX).
 *
 * Uses proven free VRAM region 768..895 x 0..51 for 4bpp animated save icons:
 *   Slot 0 icons: x = 768..827, y = 0..47 (15 saves x 3 frames x 4 hw)
 *   Slot 0 CLUTs: x = 768..831, y = 48..51 (15 x 16 hw)
 *   Slot 1 icons: x = 832..891, y = 0..47
 *   Slot 1 CLUTs: x = 832..895, y = 48..51
 */

#include "pm_mcman.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controller.h"
#include "file_manager.h"
#include "gpu.h"
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_memcard.h"
#include "pm_memcard_core.h"
#include "pm_proto.h"
#include "pm_settings.h"
#include "pm_ui.h"
#include "pp_iso_scan.h"
#include "pp_skin.h"
#include "pu20_skin.h"
#include "ps1/cdrom.h"
#include "ps1/gpucmd.h"
#include "ps1/registers.h"
#include "psxproject/cdrom.h"
#include "psxproject/delay.h"

extern uint16_t pmLoadDirectoryListing(uint8_t cmd, uint16_t arg);

#define MCMAN_VISIBLE_ROWS    5
#define MCMAN_SD_VISIBLE_ROWS 8
#define MCMAN_TOAST_FRAMES    150
#define MCMAN_OWMC_SWITCH_MS  600000
#define MCMAN_OWMC_RESTORE_MS 400000
#define MCMAN_DEFAULT_ID      "PICO-00001"

typedef enum {
    MCM_STATE_BROWSE = 0,
    MCM_STATE_ACTIONS,
    MCM_STATE_CONFIRM_DEL,
    MCM_STATE_CONFIRM_FMT,
    MCM_STATE_COPYING,
    MCM_STATE_SD_PICKER
} McManState;

typedef struct {
    bool          present;
    uint8_t       dirFrames[16][128];
    McCardSummary summary;
    TextureInfo   icons[15][3];
    bool          iconReady[15][3];
    uint16_t      selectedMask;
    int           selected;
    int           scroll;
} McSlotState;

static McSlotState s_slots[2];
static int         s_activeSlot = 0;
static McManState  s_state = MCM_STATE_BROWSE;
static uint32_t    s_animTick = 0;
static uint8_t     s_insertDebounce[2];
static uint8_t     s_removeDebounce[2];

/* Sub-modal selection state */
static int         s_actionSel = 0;
static int         s_actionCount = 0;
static int         s_actionIds[4];
static int         s_confirmSel = 0; /* 0 = Nao (default), 1 = Sim */

/* Atomic multi-block copy/move batch state (VBlank-paced: 1x 128B frame per VBlank) */
static int         s_copySrcSlot = 0;
static int         s_copyDstSlot = 1;
static uint8_t     s_copyDstBlocks[15];
static int         s_copyStep = 0;
static int         s_copyFrame = 0;
static int         s_copyTotal = 0;
static bool        s_copyBlockLoaded = false;
static bool        s_copyPrimed = false;
static bool        s_copyVerifying = false;
static uint8_t     s_copyWaitTicks = 0;
static uint8_t    *s_copyBuf = NULL;

static McSaveEntry s_batchEntries[15];
static int         s_batchCount = 0;
static int         s_batchPos = 0;
static bool        s_batchIsMove = false;
static int         s_batchDone = 0;
static int         s_batchSkipped = 0;

/* Dynamic Game ID / SD picker state */
static char        s_activeGameId[32] = MCMAN_DEFAULT_ID;
static bool        s_customGameId = false;
static uint8_t     s_targetSlotMask = 0x01u; /* 0x03=Ambos, 0x01=Slot 1, 0x02=Slot 2 */
static uint16_t    s_sdCount = 0;
static int         s_sdSel = 0;
static int         s_sdScroll = 0;
static uint8_t     s_sdDepth = 0;
static uint16_t    s_sdStack[16];
static bool        s_dirChanged = false;
static bool        s_sdNeedsRootReload = false;

/* Toast banner */
static char        s_toast[64];
static int         s_toastFrames = 0;
static bool        s_toastIsError = false;

/* Action IDs */
enum {
    ACT_COPY      = 1,
    ACT_DELETE    = 2,
    ACT_FORMAT    = 3,
    ACT_MOVE      = 4,
    ACT_CLEAR_SEL = 5
};

static int countSelectedSaves(const McSlotState *st) {
    if (!st->present || !st->summary.formatted) return 0;
    int cnt = 0;
    for (int i = 0; i < st->summary.saveCount && i < 15; i++) {
        if (st->selectedMask & (uint16_t)(1u << i)) cnt++;
    }
    return cnt;
}

static int countSelectedBlocks(const McSlotState *st) {
    if (!st->present || !st->summary.formatted) return 0;
    int blk = 0;
    for (int i = 0; i < st->summary.saveCount && i < 15; i++) {
        if (st->selectedMask & (uint16_t)(1u << i)) {
            blk += (int)st->summary.saves[i].blockCount;
        }
    }
    return blk;
}

static void setToast(const char *msg, bool isError) {
    if (!msg) {
        s_toast[0] = '\0';
        s_toastFrames = 0;
        s_toastIsError = false;
        return;
    }
    size_t n = 0;
    while (msg[n] && n + 1 < sizeof(s_toast)) {
        s_toast[n] = msg[n];
        n++;
    }
    s_toast[n] = '\0';
    s_toastFrames = isError ? 600 : MCMAN_TOAST_FRAMES;
    s_toastIsError = isError;
}

static bool mcWaitFlag(volatile bool *flag, int maxMs) {
    int loops = maxMs * 10;
    for (int i = 0; i < loops; i++) {
        if (!(*flag) || !waitingForInt5) return !(*flag);
        delayMicroseconds(100);
    }
    return false;
}

static void freeCopyBuf(void) {
    if (s_copyBuf) {
        free(s_copyBuf);
        s_copyBuf = NULL;
    }
}

static void uploadSaveIcon(int slot, int idx, int frame,
                           const uint8_t *bitmap128, const uint8_t *clut32) {
    int baseX = (slot == 0) ? 768 : 832;
    int iconX = baseX + (idx % 5) * 12 + frame * 4;
    int iconY = (idx / 5) * 16;
    int clutX = baseX + (idx % 4) * 16;
    int clutY = 48 + (idx / 4);

    if (frame == 0) {
        uploadIndexedTexture(&s_slots[slot].icons[idx][0],
                             bitmap128, clut32,
                             iconX, iconY, clutX, clutY,
                             16, 16, GP0_COLOR_4BPP);
    } else {
        /* Reuse frame 0's CLUT; only upload 16x16 4bpp bitmap (4 hw x 16 rows). */
        sendVRAMData(bitmap128, iconX, iconY, 4, 16);
        waitForDMADone();
        TextureInfo *t = &s_slots[slot].icons[idx][frame];
        t->page   = gp0_page(iconX / 64, iconY / 256, GP0_BLEND_SEMITRANS, GP0_COLOR_4BPP);
        t->clut   = gp0_clut(clutX / 16, clutY);
        t->u      = (uint8_t)((iconX % 64) * 4);
        t->v      = (uint8_t)(iconY % 256);
        t->width  = 16;
        t->height = 16;
        GPU_GP0   = 0x01000000u;
    }
    s_slots[slot].iconReady[idx][frame] = true;
}

static void scanSlot(int slot) {
    McSlotState *st = &s_slots[slot];
    memset(st, 0, sizeof(*st));

    if (!pmMcPresentSlot(slot)) {
        st->present = false;
        return;
    }
    st->present = true;

    for (uint16_t f = 0; f < 16u; f++) {
        if (!pmMcReadFrame(slot, f, st->dirFrames[f])) {
            st->present = false;
            return;
        }
    }

    if (!mc_parse_directory(st->dirFrames, &st->summary)) {
        return;
    }

    uint8_t hdr[4][128];
    for (int i = 0; i < st->summary.saveCount; i++) {
        McSaveEntry *sv = &st->summary.saves[i];
        uint16_t base = (uint16_t)sv->firstBlock * MC_FRAMES_PER_BLOCK;

        if (!pmMcReadFrame(slot, base, hdr[0])) {
            strncpy(sv->title, sv->prodCode, sizeof(sv->title) - 1);
            sv->title[sizeof(sv->title) - 1] = '\0';
            sv->iconFrames = 1;
            continue;
        }
        mc_parse_save_header(hdr[0], sv);

        int nf = (int)sv->iconFrames;
        if (nf < 1) nf = 1;
        if (nf > 3) nf = 3;

        int loaded = 0;
        for (int f = 0; f < nf; f++) {
            if (pmMcReadFrame(slot, (uint16_t)(base + 1u + (uint16_t)f), hdr[1 + f])) {
                uploadSaveIcon(slot, i, f, hdr[1 + f], hdr[0] + 0x60u);
                loaded++;
            } else {
                break;
            }
        }
        if (loaded > 0) {
            sv->iconFrames = (uint8_t)loaded;
        } else {
            sv->iconFrames = 1;
        }
    }
}

static void clampSelection(McSlotState *st) {
    if (st->summary.saveCount <= 0) {
        st->selected = 0;
        st->scroll = 0;
        return;
    }
    if (st->selected >= st->summary.saveCount) st->selected = st->summary.saveCount - 1;
    if (st->selected < 0) st->selected = 0;
    if (st->selected < st->scroll) st->scroll = st->selected;
    if (st->selected >= st->scroll + MCMAN_VISIBLE_ROWS) {
        st->scroll = st->selected - MCMAN_VISIBLE_ROWS + 1;
    }
    if (st->scroll < 0) st->scroll = 0;
}

static void reloadBothSlots(void) {
    int prevSel0 = s_slots[0].selected;
    int prevSel1 = s_slots[1].selected;
    scanSlot(0);
    scanSlot(1);
    s_slots[0].selected = prevSel0;
    s_slots[1].selected = prevSel1;
    clampSelection(&s_slots[0]);
    clampSelection(&s_slots[1]);
}

static void buildActionsForActiveSlot(void) {
    McSlotState *st = &s_slots[s_activeSlot];
    s_actionCount = 0;
    s_actionSel = 0;

    if (st->present && st->summary.formatted && st->summary.saveCount > 0) {
        s_actionIds[s_actionCount++] = ACT_COPY;
        s_actionIds[s_actionCount++] = ACT_MOVE;
        s_actionIds[s_actionCount++] = ACT_DELETE;
        if (countSelectedSaves(st) > 0) {
            s_actionIds[s_actionCount++] = ACT_CLEAR_SEL;
        }
    } else if (st->present && !st->summary.formatted) {
        s_actionIds[s_actionCount++] = ACT_FORMAT;
    }
}

static void pollHotPlug(void) {
    if ((s_animTick % 10u) != 0u) return;
    int slot = (int)((s_animTick / 10u) & 1u);
    bool nowPresent = pmMcPresentSlot(slot);

    if (s_slots[slot].present && !nowPresent) {
        s_removeDebounce[slot]++;
        if (s_removeDebounce[slot] >= 2u) {
            memset(&s_slots[slot], 0, sizeof(s_slots[slot]));
            s_insertDebounce[slot] = 0;
            s_removeDebounce[slot] = 0;
            if (slot == s_activeSlot && s_state != MCM_STATE_BROWSE) {
                s_state = MCM_STATE_BROWSE;
            }
        }
    } else if (!s_slots[slot].present && nowPresent) {
        s_removeDebounce[slot] = 0;
        s_insertDebounce[slot]++;
        if (s_insertDebounce[slot] >= 2u) {
            s_insertDebounce[slot] = 0;
            scanSlot(slot);
            clampSelection(&s_slots[slot]);
        }
    } else if (nowPresent) {
        s_removeDebounce[slot] = 0;
    } else {
        s_insertDebounce[slot] = 0;
        s_removeDebounce[slot] = 0;
    }
}

static void prepareNextBatchItem(void) {
    const McSaveEntry *sv = &s_batchEntries[s_batchPos];
    int needed = (int)sv->blockCount;
    (void)mc_find_free_blocks(s_slots[s_copyDstSlot].dirFrames, needed, s_copyDstBlocks);
    s_copyStep = 0;
    s_copyFrame = 0;
    s_copyTotal = needed;
    s_copyBlockLoaded = false;
    s_copyVerifying = false;
    s_copyWaitTicks = 0;
}

static void startTransferSelected(bool isMove) {
    int src = s_activeSlot;
    int dst = src ^ 1;
    McSlotState *stSrc = &s_slots[src];
    McSlotState *stDst = &s_slots[dst];

    if (!stSrc->present || !stSrc->summary.formatted || stSrc->summary.saveCount <= 0) {
        setToast(isMove ? "Nada para mover" : "Nada para copiar", true);
        s_state = MCM_STATE_BROWSE;
        return;
    }
    if (!stDst->present) {
        setToast(dst == 0 ? "Slot 1 ausente" : "Slot 2 ausente", true);
        s_state = MCM_STATE_BROWSE;
        return;
    }
    if (!stDst->summary.formatted) {
        setToast(dst == 0 ? "Slot 1 n\xe3""o formatado" : "Slot 2 n\xe3""o formatado", true);
        s_state = MCM_STATE_BROWSE;
        return;
    }

    int selCount = countSelectedSaves(stSrc);
    s_batchCount = 0;
    s_batchSkipped = 0;
    int totalNeededBlocks = 0;

    for (int i = 0; i < stSrc->summary.saveCount && i < 15; i++) {
        bool pick = (selCount > 0) ? ((stSrc->selectedMask & (uint16_t)(1u << i)) != 0u)
                                   : (i == stSrc->selected);
        if (!pick) continue;

        const McSaveEntry *sv = &stSrc->summary.saves[i];
        if (mc_dir_has_prodcode(stDst->dirFrames, sv->prodCode)) {
            s_batchSkipped++;
            continue;
        }
        int needed = (int)sv->blockCount;
        if (needed < 1 || needed > 15) {
            setToast("Save inv\xe1""lido", true);
            s_state = MCM_STATE_BROWSE;
            return;
        }
        s_batchEntries[s_batchCount++] = *sv;
        totalNeededBlocks += needed;
    }

    if (s_batchCount == 0) {
        setToast((selCount > 1) ? "Saves j\xe1"" existem no destino"
                                : "Save j\xe1"" existe no destino", true);
        s_state = MCM_STATE_BROWSE;
        return;
    }

    if (totalNeededBlocks > stDst->summary.freeBlocks) {
        setToast("Espa\xe7""o insuficiente no destino", true);
        s_state = MCM_STATE_BROWSE;
        return;
    }

    freeCopyBuf();
    s_copyBuf = (uint8_t *)malloc(MC_BLOCK_SIZE);
    if (!s_copyBuf) {
        setToast("Sem mem\xf3""ria RAM", true);
        s_state = MCM_STATE_BROWSE;
        return;
    }

    s_copySrcSlot = src;
    s_copyDstSlot = dst;
    s_batchPos = 0;
    s_batchIsMove = isMove;
    s_batchDone = 0;
    s_copyPrimed = false;
    prepareNextBatchItem();
    s_state = MCM_STATE_COPYING;
}

static void stepCopyState(void) {
    if (s_copyWaitTicks > 0) {
        s_copyWaitTicks--;
        return;
    }
    if (!s_copyPrimed) {
        /* Mirror Sony BIOS card_mount(): dummy write sector 63 (0x3F) to clear FLAG.3 (0x08). */
        (void)pmMcWriteFrameNoVerify(s_copyDstSlot, 63u, s_slots[s_copyDstSlot].dirFrames[0]);
        s_copyPrimed = true;
        s_copyWaitTicks = 2;
        return;
    }
    const McSaveEntry *sv = &s_batchEntries[s_batchPos];
    if (s_copyStep < s_copyTotal) {
        uint8_t srcBlk = sv->chain[s_copyStep];
        uint8_t dstBlk = s_copyDstBlocks[s_copyStep];
        if (!s_copyBlockLoaded) {
            if (!pmMcReadBlock(s_copySrcSlot, srcBlk, s_copyBuf)) {
                freeCopyBuf();
                s_removeDebounce[s_copyDstSlot] = 0;
                setToast("Erro ao ler bloco", true);
                s_state = MCM_STATE_BROWSE;
                return;
            }
            s_copyFrame = 0;
            s_copyVerifying = false;
            s_copyBlockLoaded = true;
            s_copyWaitTicks = 1;
            return;
        }
        if (!s_copyVerifying) {
            uint16_t dstFrame = (uint16_t)((uint16_t)dstBlk * MC_FRAMES_PER_BLOCK + (uint16_t)s_copyFrame);
            if (!pmMcWriteFrameNoVerify(s_copyDstSlot, dstFrame,
                                        s_copyBuf + (uint32_t)s_copyFrame * MC_FRAME_SIZE)) {
                uint8_t st = 0, val = 0;
                char msg[40];
                pmMcGetLastWriteDiag(&st, &val);
                snprintf(msg, sizeof(msg), "Gravar F%d S%u=%02X FL%02X",
                         s_copyFrame, (unsigned)st, (unsigned)val, (unsigned)pmMcGetLastWriteFlag());
                freeCopyBuf();
                s_removeDebounce[s_copyDstSlot] = 0;
                setToast(msg, true);
                s_state = MCM_STATE_BROWSE;
                return;
            }
            s_copyFrame++;
            if (s_copyFrame >= (int)MC_FRAMES_PER_BLOCK) {
                s_copyVerifying = true;
                s_copyFrame = 0;
                s_copyWaitTicks = 2;
                return;
            }
            s_copyWaitTicks = 1;
            return;
        }
        /* Post-block full verification (4 frames per VBlank, no 0x52 interleaved during writes). */
        for (int n = 0; n < 4 && s_copyFrame < (int)MC_FRAMES_PER_BLOCK; n++) {
            uint8_t verify[MC_FRAME_SIZE];
            uint16_t dstFrame = (uint16_t)((uint16_t)dstBlk * MC_FRAMES_PER_BLOCK + (uint16_t)s_copyFrame);
            const uint8_t *expected = s_copyBuf + (uint32_t)s_copyFrame * MC_FRAME_SIZE;
            bool readOk = pmMcReadFrame(s_copyDstSlot, dstFrame, verify);
            if (!readOk || memcmp(verify, expected, MC_FRAME_SIZE) != 0) {
                if (!pmMcWriteFrame(s_copyDstSlot, dstFrame, expected)) {
                    char msg[40];
                    bool reReadOk = pmMcReadFrame(s_copyDstSlot, dstFrame, verify);
                    if (reReadOk && memcmp(verify, expected, MC_FRAME_SIZE) != 0) {
                        uint8_t mmOff = 0;
                        for (uint8_t i = 0; i < (uint8_t)MC_FRAME_SIZE; i++) {
                            if (verify[i] != expected[i]) { mmOff = i; break; }
                        }
                        snprintf(msg, sizeof(msg), "F%d B%u @%02X W%02X R%02X FL%02X",
                                 s_copyFrame, (unsigned)dstBlk, (unsigned)mmOff,
                                 (unsigned)expected[mmOff], (unsigned)verify[mmOff],
                                 (unsigned)pmMcGetLastWriteFlag());
                    } else {
                        snprintf(msg, sizeof(msg), "Verif F%d B%u FL%02X",
                                 s_copyFrame, (unsigned)dstBlk, (unsigned)pmMcGetLastWriteFlag());
                    }
                    freeCopyBuf();
                    s_removeDebounce[s_copyDstSlot] = 0;
                    setToast(msg, true);
                    s_state = MCM_STATE_BROWSE;
                    return;
                }
            }
            s_copyFrame++;
        }
        if (s_copyFrame >= (int)MC_FRAMES_PER_BLOCK) {
            s_copyFrame = 0;
            s_copyStep++;
            s_copyBlockLoaded = false;
            s_copyVerifying = false;
            s_copyWaitTicks = 1;
        }
        return;
    }

    /* All data blocks written & verified - commit directory entries in BIOS order
     * (0x52/0x53 links first, 0x51 head entry last), with no 0x52 reads in between. */
    uint8_t newDir[16][128];
    memcpy(newDir, s_slots[s_copyDstSlot].dirFrames, sizeof(newDir));
    mc_build_dir_chain_entries(newDir, sv, s_copyDstBlocks, s_copyTotal);

    bool ok = true;
    uint8_t failBlk = 0;
    for (int k = 1; k < s_copyTotal; k++) {
        uint8_t b = s_copyDstBlocks[k];
        if (!pmMcWriteFrameNoVerify(s_copyDstSlot, (uint16_t)b, newDir[b])) {
            failBlk = b;
            ok = false;
            break;
        }
        delayMicroseconds(20000);
    }
    if (ok) {
        uint8_t b0 = s_copyDstBlocks[0];
        if (!pmMcWriteFrameNoVerify(s_copyDstSlot, (uint16_t)b0, newDir[b0])) {
            failBlk = b0;
            ok = false;
        }
    }

    bool mismatchFail = false;
    uint8_t mmOff = 0, mmExp = 0, mmGot = 0;
    if (ok) {
        delayMicroseconds(20000);
        for (int k = 0; k < s_copyTotal; k++) {
            uint8_t b = s_copyDstBlocks[k];
            uint8_t verify[MC_FRAME_SIZE];
            bool readOk = pmMcReadFrame(s_copyDstSlot, (uint16_t)b, verify);
            if (!readOk || memcmp(verify, newDir[b], MC_FRAME_SIZE) != 0) {
                if (!pmMcWriteFrame(s_copyDstSlot, (uint16_t)b, newDir[b])) {
                    failBlk = b;
                    ok = false;
                    bool reReadOk = pmMcReadFrame(s_copyDstSlot, (uint16_t)b, verify);
                    if (reReadOk && memcmp(verify, newDir[b], MC_FRAME_SIZE) != 0) {
                        for (uint8_t i = 0; i < (uint8_t)MC_FRAME_SIZE; i++) {
                            if (verify[i] != newDir[b][i]) { mmOff = i; break; }
                        }
                        mmExp = newDir[b][mmOff];
                        mmGot = verify[mmOff];
                        mismatchFail = true;
                    }
                    break;
                }
            }
        }
    }

    if (ok) {
        memcpy(s_slots[s_copyDstSlot].dirFrames, newDir, sizeof(newDir));
        if (s_batchIsMove) {
            bool delOk = true;
            mc_delete_dir_chain(s_slots[s_copySrcSlot].dirFrames, sv);
            for (int k = 0; k < (int)sv->blockCount && k < 15; k++) {
                uint8_t b = sv->chain[k];
                if (b >= 1u && b <= 15u) {
                    if (!pmMcWriteFrame(s_copySrcSlot, (uint16_t)b,
                                        s_slots[s_copySrcSlot].dirFrames[b])) {
                        delOk = false;
                        break;
                    }
                    if (k + 1 < (int)sv->blockCount && k + 1 < 15) {
                        delayMicroseconds(25000);
                    }
                }
            }
            if (!delOk) {
                freeCopyBuf();
                s_slots[s_copySrcSlot].selectedMask = 0;
                s_removeDebounce[s_copyDstSlot] = 0;
                s_removeDebounce[s_copySrcSlot] = 0;
                delayMicroseconds(10000);
                scanSlot(s_copyDstSlot);
                scanSlot(s_copySrcSlot);
                clampSelection(&s_slots[s_copyDstSlot]);
                clampSelection(&s_slots[s_copySrcSlot]);
                setToast("Copiado, erro ao remover origem", true);
                s_state = MCM_STATE_BROWSE;
                return;
            }
        }
        s_batchDone++;
        s_batchPos++;
        if (s_batchPos < s_batchCount) {
            prepareNextBatchItem();
            s_copyWaitTicks = 2;
            return;
        }
    }

    freeCopyBuf();
    s_slots[s_copySrcSlot].selectedMask = 0;
    s_removeDebounce[s_copyDstSlot] = 0;
    if (ok) {
        delayMicroseconds(10000);
        scanSlot(s_copyDstSlot);
        clampSelection(&s_slots[s_copyDstSlot]);
        if (s_batchIsMove) {
            s_removeDebounce[s_copySrcSlot] = 0;
            scanSlot(s_copySrcSlot);
            clampSelection(&s_slots[s_copySrcSlot]);
        }
        char msg[56];
        if (s_batchDone == 1 && s_batchSkipped == 0) {
            setToast(s_batchIsMove ? "Save movido!" : "Save copiado!", false);
        } else if (s_batchSkipped > 0) {
            snprintf(msg, sizeof(msg), "%d %s (%d j\xe1"" existiam)",
                     s_batchDone,
                     s_batchIsMove ? (s_batchDone == 1 ? "movido" : "movidos")
                                   : (s_batchDone == 1 ? "copiado" : "copiados"),
                     s_batchSkipped);
            setToast(msg, false);
        } else {
            snprintf(msg, sizeof(msg), "%d saves %s!",
                     s_batchDone,
                     s_batchIsMove ? "movidos" : "copiados");
            setToast(msg, false);
        }
    } else {
        if (s_batchDone > 0) {
            delayMicroseconds(10000);
            scanSlot(s_copyDstSlot);
            clampSelection(&s_slots[s_copyDstSlot]);
            if (s_batchIsMove) {
                s_removeDebounce[s_copySrcSlot] = 0;
                scanSlot(s_copySrcSlot);
                clampSelection(&s_slots[s_copySrcSlot]);
            }
        }
        uint8_t st = 0, val = 0;
        char msg[40];
        pmMcGetLastWriteDiag(&st, &val);
        if (mismatchFail) {
            snprintf(msg, sizeof(msg), "Dir B%u @%02X W%02X R%02X FL%02X",
                     (unsigned)failBlk, (unsigned)mmOff, (unsigned)mmExp, (unsigned)mmGot,
                     (unsigned)pmMcGetLastWriteFlag());
        } else {
            snprintf(msg, sizeof(msg), "Erro dir B%u S%u=%02X FL%02X",
                     (unsigned)failBlk, (unsigned)st, (unsigned)val,
                     (unsigned)pmMcGetLastWriteFlag());
        }
        setToast(msg, true);
    }
    s_state = MCM_STATE_BROWSE;
}

static void executeDeleteSelected(void) {
    McSlotState *st = &s_slots[s_activeSlot];
    if (!st->present || !st->summary.formatted || st->summary.saveCount <= 0) {
        s_state = MCM_STATE_BROWSE;
        return;
    }

    int selCount = countSelectedSaves(st);
    int delCount = 0;
    uint16_t dirtyMask = 0;
    for (int i = 0; i < st->summary.saveCount && i < 15; i++) {
        bool pick = (selCount > 0) ? ((st->selectedMask & (uint16_t)(1u << i)) != 0u)
                                   : (i == st->selected);
        if (!pick) continue;
        const McSaveEntry *sv = &st->summary.saves[i];
        mc_delete_dir_chain(st->dirFrames, sv);
        for (int k = 0; k < (int)sv->blockCount && k < 15; k++) {
            uint8_t b = sv->chain[k];
            if (b >= 1u && b <= 15u) {
                dirtyMask |= (uint16_t)(1u << b);
            }
        }
        delCount++;
    }

    bool ok = true;
    int written = 0;
    for (uint8_t b = 1u; b <= 15u; b++) {
        if ((dirtyMask & (uint16_t)(1u << b)) == 0u) continue;
        if (written > 0) {
            delayMicroseconds(25000);
        }
        if (!pmMcWriteFrame(s_activeSlot, (uint16_t)b, st->dirFrames[b])) {
            ok = false;
            break;
        }
        written++;
    }
    st->selectedMask = 0;
    s_removeDebounce[s_activeSlot] = 0;
    scanSlot(s_activeSlot);
    clampSelection(st);
    if (ok) {
        if (delCount > 1) {
            char msg[32];
            snprintf(msg, sizeof(msg), "%d saves apagados!", delCount);
            setToast(msg, false);
        } else {
            setToast("Save apagado!", false);
        }
    } else {
        setToast(delCount > 1 ? "Erro ao apagar saves" : "Erro ao apagar save", true);
    }
    s_state = MCM_STATE_BROWSE;
}

static void executeFormatActiveSlot(void) {
    McSlotState *st = &s_slots[s_activeSlot];
    if (!st->present) {
        s_state = MCM_STATE_BROWSE;
        return;
    }
    mc_format_block0(st->dirFrames);
    bool ok = true;
    for (uint16_t f = 0; f < 16u; f++) {
        if (!pmMcWriteFrame(s_activeSlot, f, st->dirFrames[f])) {
            ok = false;
            break;
        }
        delayMicroseconds(25000);
    }
    if (ok) {
        uint8_t brokenFrame[128];
        mc_build_broken_sector_frame(brokenFrame);
        for (uint16_t f = 16u; f < 36u; f++) {
            if (!pmMcWriteFrame(s_activeSlot, f, brokenFrame)) {
                ok = false;
                break;
            }
            delayMicroseconds(25000);
        }
    }
    if (ok) {
        if (!pmMcWriteFrame(s_activeSlot, 63u, st->dirFrames[0])) {
            ok = false;
        }
    }
    s_removeDebounce[s_activeSlot] = 0;
    scanSlot(s_activeSlot);
    clampSelection(st);
    setToast(ok ? "Cart\xe3""o formatado!" : "Erro ao formatar", !ok);
    s_state = MCM_STATE_BROWSE;
}

static void restoreMenuCdToc(void) {
    cdromBusy = false;
    initCDROM();
    issueCDROMCommand(CDROM_CMD_INIT, NULL, 0);
    if (mcWaitFlag(&waitingForInt3, 400)) {
        mcWaitFlag(&waitingForInt2, 1000);
    }
    uint8_t session = 1;
    issueCDROMCommand(CDROM_CMD_SETSESSION, &session, sizeof(session));
    if (mcWaitFlag(&waitingForInt3, 400)) {
        mcWaitFlag(&waitingForInt2, 2000);
    }
    issueCDROMCommand(CDROM_CMD_NOP, NULL, 0);
    mcWaitFlag(&waitingForInt3, 300);
    delayMicroseconds(50000);
    cdromBusy = false;
}

static void mountGameIdFromSd(uint16_t rawIdx) {
    char bootId[32];
    char canonId[64];
    bool gotId = false;

    waitForDMADone();
    waitForGP0Ready();

    /* Bit 15 tells RP2040 NOT to overwrite lastgame.txt (inspection only). */
    picoSendCommand(PICO_CMD_MOUNT_FILE, (uint16_t)(rawIdx | 0x8000u));
    delayMicroseconds(180000);

    cdromBusy = false;
    initCDROM();
    issueCDROMCommand(CDROM_CMD_INIT, NULL, 0);
    if (mcWaitFlag(&waitingForInt3, 400)) {
        mcWaitFlag(&waitingForInt2, 600);
    }
    uint8_t session = 1;
    issueCDROMCommand(CDROM_CMD_SETSESSION, &session, sizeof(session));
    if (mcWaitFlag(&waitingForInt3, 400)) {
        mcWaitFlag(&waitingForInt2, 800);
    }
    issueCDROMCommand(CDROM_CMD_NOP, NULL, 0);
    mcWaitFlag(&waitingForInt3, 300);
    delayMicroseconds(60000);

    memset(bootId, 0, sizeof(bootId));
    memset(canonId, 0, sizeof(canonId));
    if (ppIsoReadBootId(bootId, sizeof(bootId))) {
        if (pmFormatCanonicalGameId(bootId, canonId, sizeof(canonId))) {
            gotId = true;
        } else if (bootId[0] != '\0') {
            strncpy(canonId, bootId, sizeof(canonId) - 1);
            gotId = true;
        }
    }

    /* Always restore RP2040 virtual menu disc before talking SIO0. */
    picoSendCommand(PICO_CMD_PICOPLAYER, PICO_PP_EXIT);
    delayMicroseconds(100000);
    restoreMenuCdToc();
    s_sdDepth = 0;
    s_sdSel = 0;
    s_sdScroll = 0;
    s_dirChanged = true;
    s_sdNeedsRootReload = true;

    if (gotId) {
        sendGameID(canonId, s_targetSlotMask);
        /* OWMC FlushPending() + SD 128 KB load takes ~250-600 ms. */
        delayMicroseconds(MCMAN_OWMC_SWITCH_MS);

        strncpy(s_activeGameId, canonId, sizeof(s_activeGameId) - 1);
        s_activeGameId[sizeof(s_activeGameId) - 1] = '\0';
        s_customGameId = (strcmp(s_activeGameId, MCMAN_DEFAULT_ID) != 0);

        if (s_targetSlotMask & 0x01u) scanSlot(0);
        if (s_targetSlotMask & 0x02u) scanSlot(1);
        clampSelection(&s_slots[0]);
        clampSelection(&s_slots[1]);

        char msg[64];
        snprintf(msg, sizeof(msg), "ID montado: %s", s_activeGameId);
        setToast(msg, false);
    } else {
        setToast("Game ID indispon\xed""vel", true);
    }
    s_state = MCM_STATE_BROWSE;
}

static void restoreDefaultGameId(uint8_t slotMask) {
    uint8_t mask = (slotMask & 0x03u);
    if (mask == 0u) mask = 0x01u;
    sendGameID(MCMAN_DEFAULT_ID, mask);
    delayMicroseconds(MCMAN_OWMC_RESTORE_MS);
    strcpy(s_activeGameId, MCMAN_DEFAULT_ID);
    s_customGameId = false;
    if (mask == 0x03u) {
        reloadBothSlots();
    } else {
        if (mask & 0x01u) scanSlot(0);
        if (mask & 0x02u) scanSlot(1);
        clampSelection(&s_slots[0]);
        clampSelection(&s_slots[1]);
    }
    setToast("ID padr\xe3""o restaurado", false);
    s_state = MCM_STATE_BROWSE;
}

static int sdPrefixCount(void) {
    return (s_sdDepth > 0u) ? 2 : 1;
}

static int sdTotalItems(void) {
    return sdPrefixCount() + (int)s_sdCount;
}

static void clampSdSel(void) {
    int total = sdTotalItems();
    if (total <= 0) {
        s_sdSel = 0;
        s_sdScroll = 0;
        return;
    }
    if (s_sdSel >= total) s_sdSel = total - 1;
    if (s_sdSel < 0) s_sdSel = 0;
    if (s_sdSel < s_sdScroll) s_sdScroll = s_sdSel;
    if (s_sdSel >= s_sdScroll + MCMAN_SD_VISIBLE_ROWS) {
        s_sdScroll = s_sdSel - MCMAN_SD_VISIBLE_ROWS + 1;
    }
    if (s_sdScroll < 0) s_sdScroll = 0;
}

static void sdGoParent(void) {
    waitForDMADone();
    waitForGP0Ready();
    uint8_t cmd = (s_sdDepth <= 1u) ? PICO_CMD_GOTO_ROOT : PICO_CMD_GOTO_PARENT;
    s_sdCount = pmLoadDirectoryListing(cmd, 0);
    s_dirChanged = true;
    if (s_sdCount == 0) {
        restoreMenuCdToc();
        s_sdCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
        s_sdDepth = 0;
        s_sdSel = 0;
        s_sdScroll = 0;
        return;
    }
    if (s_sdDepth > 0u) s_sdDepth--;
    s_sdSel = (int)s_sdStack[s_sdDepth];
    clampSdSel();
}

/* ------------------------------------------------------------------------- */
/* Public lifecycle                                                          */
/* ------------------------------------------------------------------------- */

void pmMcManEnter(uint16_t fileCount) {
    s_activeSlot = 0;
    s_state = MCM_STATE_BROWSE;
    s_animTick = 0;
    s_toast[0] = '\0';
    s_toastFrames = 0;
    s_toastIsError = false;
    s_customGameId = false;
    strcpy(s_activeGameId, MCMAN_DEFAULT_ID);
    s_targetSlotMask = 0x01u;
    s_sdCount = fileCount;
    s_sdSel = 0;
    s_sdScroll = 0;
    s_sdDepth = 0;
    s_dirChanged = false;
    s_sdNeedsRootReload = false;
    s_insertDebounce[0] = 0;
    s_insertDebounce[1] = 0;
    s_removeDebounce[0] = 0;
    s_removeDebounce[1] = 0;
    freeCopyBuf();

    reloadBothSlots();
}

void pmMcManLeave(void) {
    freeCopyBuf();
    if (s_customGameId) {
        sendGameID(MCMAN_DEFAULT_ID, 0x03u);
        delayMicroseconds(MCMAN_OWMC_RESTORE_MS);
        s_customGameId = false;
        strcpy(s_activeGameId, MCMAN_DEFAULT_ID);
    }
}

bool pmMcManDirChanged(void) {
    return s_dirChanged;
}

bool pmMcManIsBusy(void) {
    return (s_state == MCM_STATE_COPYING);
}

/* ------------------------------------------------------------------------- */
/* Rendering helpers                                                         */
/* ------------------------------------------------------------------------- */

/* ------------------------------------------------------------------------- */
/* BIOS PU-20 / PSone PM-41 visual helpers                                   */
/* ------------------------------------------------------------------------- */

static bool mcIsSlim(void) {
    return (g_cfg.theme == PM_THEME_PSONE_SLIM);
}

static void mcDrawSolid(DMAChain *chain, int x, int y, int w, int h, Pu20Rgb c) {
    RgbColor rc = { c.r, c.g, c.b };
    pmDrawSolidRect(chain, x, y, w, h, rc);
}

static void mcDrawScrollArrow(DMAChain *chain, int cx, int y, bool up) {
    Pu20Rgb col = mcIsSlim() ? (Pu20Rgb){ 32, 34, 32 } : (Pu20Rgb){ 224, 232, 255 };
    Pu20Rgb shd = mcIsSlim() ? (Pu20Rgb){ 216, 218, 212 } : (Pu20Rgb){ 10, 14, 42 };
    for (int i = 0; i < 5; i++) {
        int half = up ? i : (4 - i);
        mcDrawSolid(chain, cx - half + 1, y + i + 1, half * 2 + 1, 1, shd);
    }
    for (int i = 0; i < 5; i++) {
        int half = up ? i : (4 - i);
        mcDrawSolid(chain, cx - half, y + i, half * 2 + 1, 1, col);
    }
}

static void mcDrawText(DMAChain *chain, const TextureInfo *font,
                       int x, int y, const char *str, int maxX, bool forceLight) {
    if (mcIsSlim() && !forceLight) {
        pu20DrawText(chain, font, x, y, str, maxX, (Pu20Rgb){ 32, 34, 32 });
    } else {
        pu20DrawTextShadow(chain, font, x, y, str, maxX, (Pu20Rgb){ 255, 255, 255 });
    }
}

static void mcDrawTextCol(DMAChain *chain, const TextureInfo *font,
                          int x, int y, const char *str, int maxX, Pu20Rgb col) {
    if (mcIsSlim()) {
        pu20DrawText(chain, font, x, y, str, maxX, col);
    } else {
        pu20DrawTextShadow(chain, font, x, y, str, maxX, col);
    }
}

static void mcDrawBevelPanel(DMAChain *chain, int x, int y, int w, int h,
                             bool active, bool opaque) {
    if (mcIsSlim()) {
        Pu20Rgb top = active ? (Pu20Rgb){ 210, 212, 206 } : (Pu20Rgb){ 194, 196, 190 };
        Pu20Rgb bot = active ? (Pu20Rgb){ 172, 174, 168 } : (Pu20Rgb){ 160, 162, 156 };
        Pu20Rgb hi  = active ? (Pu20Rgb){ 242, 244, 238 } : (Pu20Rgb){ 228, 230, 224 };
        Pu20Rgb lo  = active ? (Pu20Rgb){  52,  54,  50 } : (Pu20Rgb){  92,  94,  90 };
        pu20DrawGradientQuad(chain, x, y, x + w, y + h, top, top, bot, bot, false);
        mcDrawSolid(chain, x, y, w, 2, hi);
        mcDrawSolid(chain, x, y, 2, h, hi);
        mcDrawSolid(chain, x, y + h - 2, w, 2, lo);
        mcDrawSolid(chain, x + w - 2, y, 2, h, lo);
    } else if (opaque) {
        Pu20Rgb top = active ? (Pu20Rgb){ 30, 38, 96 } : (Pu20Rgb){ 18, 22, 68 };
        Pu20Rgb bot = active ? (Pu20Rgb){ 14, 18, 52 } : (Pu20Rgb){ 10, 12, 40 };
        Pu20Rgb hi  = active ? (Pu20Rgb){ 136, 148, 238 } : (Pu20Rgb){ 92, 102, 188 };
        Pu20Rgb lo  = (Pu20Rgb){ 6, 6, 22 };
        pu20DrawGradientQuad(chain, x, y, x + w, y + h, top, top, bot, bot, false);
        mcDrawSolid(chain, x, y, w, 2, hi);
        mcDrawSolid(chain, x, y, 1, h, hi);
        mcDrawSolid(chain, x, y + h - 2, w, 2, lo);
        mcDrawSolid(chain, x + w - 1, y, 1, h, lo);
    } else {
        pu20DrawGlossPanel(chain, x, y, w, h, active);
        if (active) {
            Pu20Rgb accent = { 130, 148, 255 };
            mcDrawSolid(chain, x, y, w, 2, accent);
            mcDrawSolid(chain, x, y + h - 2, w, 2, accent);
            mcDrawSolid(chain, x, y, 1, h, accent);
            mcDrawSolid(chain, x + w - 1, y, 1, h, accent);
        }
    }
}

static void mcDrawTitleBox(DMAChain *chain, int x, int y, int w, int h) {
    if (mcIsSlim()) {
        Pu20Rgb edge = { 148, 150, 144 };
        Pu20Rgb glow = { 216, 218, 212 };
        int midX = x + w / 2;
        pu20DrawGradientQuad(chain, x + 2, y + 2, midX, y + h - 2, edge, glow, edge, glow, false);
        pu20DrawGradientQuad(chain, midX, y + 2, x + w - 2, y + h - 2, glow, edge, glow, edge, false);
        mcDrawSolid(chain, x, y, w, 2, (Pu20Rgb){ 238, 240, 234 });
        mcDrawSolid(chain, x, y, 2, h, (Pu20Rgb){ 238, 240, 234 });
        mcDrawSolid(chain, x, y + h - 2, w, 2, (Pu20Rgb){ 80, 82, 78 });
        mcDrawSolid(chain, x + w - 2, y, 2, h, (Pu20Rgb){ 80, 82, 78 });
    } else {
        pu20DrawTitlePanelRect(chain, x, y, w, h);
    }
}

static void mcDrawItemBar(DMAChain *chain, int x, int y, int w, int h, bool selected) {
    if (mcIsSlim()) {
        Pu20Rgb fill = selected ? (Pu20Rgb){ 86, 90, 86 } : (Pu20Rgb){ 176, 178, 172 };
        Pu20Rgb hi   = selected ? (Pu20Rgb){ 146, 150, 144 } : (Pu20Rgb){ 224, 226, 220 };
        Pu20Rgb lo   = selected ? (Pu20Rgb){ 40, 42, 40 } : (Pu20Rgb){ 104, 106, 102 };
        mcDrawSolid(chain, x, y, w, h, fill);
        mcDrawSolid(chain, x, y, w, 1, hi);
        mcDrawSolid(chain, x, y, 1, h, hi);
        mcDrawSolid(chain, x, y + h - 1, w, 1, lo);
        mcDrawSolid(chain, x + w - 1, y, 1, h, lo);
    } else {
        pu20DrawShellButton(chain, x, y, w, h, selected);
    }
}

static void mcDrawBackground(DMAChain *chain) {
    switch (g_cfg.theme) {
        case PM_THEME_PSONE_SLIM:
            pu20DrawSlimBackground(chain, 320, 240, s_animTick);
            break;
        case PM_THEME_MIDNIGHT_OLED:
            mcDrawSolid(chain, 0, 0, 320, 240, (Pu20Rgb){ 0, 0, 0 });
            break;
        case PM_THEME_CUSTOM:
            pmDrawSolidRect(chain, 0, 0, 320, 240, g_cfg.bg);
            break;
        default:
            pu20DrawShellBackground(chain, 320, 240, s_animTick);
            break;
    }
    if (g_cfg.snow && !mcIsSlim()) {
        pmDrawMenuSnow(chain, s_animTick);
    }
}

static void drawSlotPanel(DMAChain *chain, const TextureInfo *font, int slot, int x) {
    const int y = 28;
    const int w = 150;
    const int h = 148;
    const McSlotState *st = &s_slots[slot];
    bool active = (s_activeSlot == slot);

    mcDrawBevelPanel(chain, x, y, w, h, active, false);

    /* Slot header */
    int selCount = countSelectedSaves(st);
    char hdrL[16];
    char hdrR[20];
    snprintf(hdrL, sizeof(hdrL), "Slot %d", slot + 1);
    if (!st->present) {
        strcpy(hdrR, "Ausente");
    } else if (!st->summary.formatted) {
        strcpy(hdrR, "N/Fmt");
    } else if (selCount > 0) {
        snprintf(hdrR, sizeof(hdrR), "%d sel.", selCount);
    } else {
        snprintf(hdrR, sizeof(hdrR), "%d/15 liv.", st->summary.freeBlocks);
    }
    mcDrawText(chain, font, x + 7, y + 4, hdrL, x + 70, false);
    int rw = pmMeasureString(hdrR);
    Pu20Rgb hdrRCol = !st->present ? (mcIsSlim() ? (Pu20Rgb){ 128, 28, 28 } : (Pu20Rgb){ 220, 140, 140 })
                    : !st->summary.formatted ? (mcIsSlim() ? (Pu20Rgb){ 136, 78, 8 } : (Pu20Rgb){ 235, 190, 60 })
                    : (selCount > 0) ? (mcIsSlim() ? (Pu20Rgb){ 8, 88, 40 } : (Pu20Rgb){ 64, 240, 136 })
                    : (mcIsSlim() ? (Pu20Rgb){ 10, 74, 34 } : (Pu20Rgb){ 92, 232, 144 });
    mcDrawTextCol(chain, font, x + w - 7 - rw, y + 4, hdrR, x + w - 4, hdrRCol);

    /* BIOS-style 15-block visual gauge bar */
    bool used[15];
    memset(used, 0, sizeof(used));
    if (st->present && st->summary.formatted) {
        for (int i = 0; i < st->summary.saveCount; i++) {
            const McSaveEntry *sv = &st->summary.saves[i];
            for (int k = 0; k < (int)sv->blockCount && k < 15; k++) {
                uint8_t b = sv->chain[k];
                if (b >= 1u && b <= 15u) used[b - 1u] = true;
            }
        }
    }
    int bx0 = x + 8;
    int by0 = y + 20;
    for (int b = 0; b < 15; b++) {
        int bx = bx0 + b * 9;
        Pu20Rgb fill;
        if (!st->present || !st->summary.formatted) {
            fill = mcIsSlim() ? (Pu20Rgb){ 136, 138, 132 } : (Pu20Rgb){ 24, 28, 62 };
        } else if (used[b]) {
            fill = mcIsSlim() ? (Pu20Rgb){ 28, 168, 84 } : (Pu20Rgb){ 78, 196, 255 };
        } else {
            fill = mcIsSlim() ? (Pu20Rgb){ 158, 160, 154 } : (Pu20Rgb){ 28, 34, 80 };
        }
        mcDrawSolid(chain, bx, by0, 7, 5, fill);
        mcDrawSolid(chain, bx, by0 + 4, 7, 1,
                    mcIsSlim() ? (Pu20Rgb){ 92, 94, 90 } : (Pu20Rgb){ 10, 12, 28 });
    }

    mcDrawSolid(chain, x + 5, y + 28, w - 10, 1,
                mcIsSlim() ? (Pu20Rgb){ 100, 102, 98 } : (Pu20Rgb){ 96, 112, 210 });

    if (!st->present) {
        const char *m = "Sem cart\xe3""o";
        mcDrawText(chain, font, x + (w - pmMeasureString(m)) / 2, y + 76, m, x + w - 6, false);
        return;
    }
    if (!st->summary.formatted) {
        const char *m = "N\xe3""o formatado";
        mcDrawText(chain, font, x + (w - pmMeasureString(m)) / 2, y + 76, m, x + w - 6, false);
        return;
    }
    if (st->summary.saveCount == 0) {
        const char *m = "Cart\xe3""o vazio";
        mcDrawText(chain, font, x + (w - pmMeasureString(m)) / 2, y + 76, m, x + w - 6, false);
        return;
    }

    for (int row = 0; row < MCMAN_VISIBLE_ROWS; row++) {
        int idx = st->scroll + row;
        if (idx >= st->summary.saveCount) break;
        const McSaveEntry *sv = &st->summary.saves[idx];
        int ry = y + 35 + row * 21;
        bool isSel = (active && idx == st->selected);
        bool isMarked = ((st->selectedMask & (uint16_t)(1u << idx)) != 0u);

        if (isSel) {
            mcDrawItemBar(chain, x + 4, ry - 1, w - 8, 19, true);
        } else if (isMarked) {
            Pu20Rgb markBg = mcIsSlim() ? (Pu20Rgb){ 162, 186, 166 } : (Pu20Rgb){ 24, 58, 52 };
            mcDrawSolid(chain, x + 4, ry - 1, w - 8, 19, markBg);
        }

        if (isMarked) {
            Pu20Rgb markBar = mcIsSlim() ? (Pu20Rgb){ 20, 152, 72 } : (Pu20Rgb){ 40, 224, 110 };
            mcDrawSolid(chain, x + 2, ry - 1, 3, 19, markBar);
        }

        /* Subtle 18x18 inset frame around 16x16 animated icon */
        mcDrawSolid(chain, x + 6, ry - 1, 18, 18,
                    mcIsSlim() ? (Pu20Rgb){ 112, 114, 110 } : (Pu20Rgb){ 10, 12, 34 });
        int fcount = (int)sv->iconFrames;
        if (fcount < 1) fcount = 1;
        if (fcount > 3) fcount = 3;
        int f = (int)((s_animTick / 15u) % (uint32_t)fcount);
        if (!st->iconReady[idx][f]) f = 0;
        if (st->iconReady[idx][f]) {
            pmDrawTexture(chain, &st->icons[idx][f], x + 7, ry);
        } else {
            mcDrawSolid(chain, x + 7, ry, 16, 16, (Pu20Rgb){ 48, 56, 88 });
        }
        if (isMarked) {
            mcDrawSolid(chain, x + 7, ry, 4, 4,
                        mcIsSlim() ? (Pu20Rgb){ 20, 152, 72 } : (Pu20Rgb){ 40, 224, 110 });
        }

        char bBadge[8];
        snprintf(bBadge, sizeof(bBadge), "%uB", (unsigned)sv->blockCount);
        int bw = pmMeasureString(bBadge);
        mcDrawText(chain, font, x + w - 7 - bw, ry + 2, bBadge, x + w - 4, isSel);
        mcDrawText(chain, font, x + 27, ry + 2, sv->title, x + w - 10 - bw, isSel);

        if (isSel) {
            pu20DrawArrow(chain, x + w - 18, ry + 11, s_animTick);
        }
    }

    /* Symmetrical 5px scroll indicators */
    if (st->scroll > 0) {
        mcDrawScrollArrow(chain, x + w / 2, y + 29, true);
    }
    if (st->scroll + MCMAN_VISIBLE_ROWS < st->summary.saveCount) {
        mcDrawScrollArrow(chain, x + w / 2, y + h - 9, false);
    }
}

static void drawDetailsBox(DMAChain *chain, const TextureInfo *font) {
    const int x = 8, y = 178, w = 304, h = 34;
    mcDrawBevelPanel(chain, x, y, w, h, false, true);

    if (s_toastFrames > 0 && s_toast[0] != '\0') {
        Pu20Rgb tTop, tBot;
        if (s_toastIsError) {
            tTop = mcIsSlim() ? (Pu20Rgb){ 196, 48, 52 } : (Pu20Rgb){ 188, 44, 48 };
            tBot = mcIsSlim() ? (Pu20Rgb){ 136, 24, 28 } : (Pu20Rgb){ 126, 20, 26 };
        } else {
            tTop = mcIsSlim() ? (Pu20Rgb){ 32, 164, 84 } : (Pu20Rgb){ 44, 152, 92 };
            tBot = mcIsSlim() ? (Pu20Rgb){ 20, 120, 62 } : (Pu20Rgb){ 22, 96, 58 };
        }
        pu20DrawGradientQuad(chain, x + 2, y + 2, x + w - 2, y + h - 2,
                             tTop, tTop, tBot, tBot, false);
        int tw = pmMeasureString(s_toast);
        pu20DrawTextShadow(chain, font, x + (w - tw) / 2, y + 11, s_toast, x + w - 6,
                           (Pu20Rgb){ 255, 255, 255 });
        return;
    }

    const McSlotState *st = &s_slots[s_activeSlot];
    if (!st->present) {
        mcDrawText(chain, font, x + 8, y + 11,
                   "Insira um Memory Card no slot selecionado.", x + w - 6, false);
    } else if (!st->summary.formatted) {
        mcDrawText(chain, font, x + 8, y + 11,
                   "Cart\xe3""o n\xe3""o formatado. Pressione \x91 para formatar.", x + w - 6, false);
    } else if (st->summary.saveCount == 0) {
        mcDrawText(chain, font, x + 8, y + 11,
                   "Nenhum save neste cart\xe3""o (15 blocos livres).", x + w - 6, false);
    } else if (countSelectedSaves(st) > 0) {
        int selCount = countSelectedSaves(st);
        int selBlocks = countSelectedBlocks(st);
        char line1[56];
        char line2[64];
        snprintf(line1, sizeof(line1), "%d save%s selecionado%s (%d bloco%s)",
                 selCount, (selCount == 1) ? "" : "s",
                 (selCount == 1) ? "" : "s",
                 selBlocks, (selBlocks == 1) ? "" : "s");
        snprintf(line2, sizeof(line2), "%c A\xe7""\xf5""es  |  \x90 %s  |  \x8d/\x8e todos",
                 (char)g_cfg.openGlyph, g_lang->mcMark);
        mcDrawText(chain, font, x + 8, y + 4, line1, x + w - 8, false);
        Pu20Rgb dim = mcIsSlim() ? (Pu20Rgb){ 36, 38, 36 } : (Pu20Rgb){ 184, 196, 255 };
        mcDrawTextCol(chain, font, x + 8, y + 18, line2, x + w - 6, dim);
    } else {
        const McSaveEntry *sv = &st->summary.saves[st->selected];
        mcDrawText(chain, font, x + 8, y + 4, sv->title, x + w - 8, false);
        char info[48];
        snprintf(info, sizeof(info), "%u bloco%s  |  \xcd""cone %uf",
                 (unsigned)sv->blockCount,
                 (sv->blockCount == 1) ? "" : "s",
                 (unsigned)sv->iconFrames);
        int iw = pmMeasureString(info);
        Pu20Rgb dim = mcIsSlim() ? (Pu20Rgb){ 36, 38, 36 } : (Pu20Rgb){ 184, 196, 255 };
        mcDrawTextCol(chain, font, x + 8, y + 18, sv->prodCode, x + w - 16 - iw, dim);
        mcDrawTextCol(chain, font, x + w - 8 - iw, y + 18, info, x + w - 6, dim);
    }
}

static void drawActionsModal(DMAChain *chain, const TextureInfo *font) {
    const int w = 204;
    const int h = 36 + s_actionCount * 18 + 22;
    const int x = (320 - w) / 2;
    const int y = (240 - h) / 2;
    int selCount = countSelectedSaves(&s_slots[s_activeSlot]);
    int dstSlotNum = (s_activeSlot == 0) ? 2 : 1;

    mcDrawBevelPanel(chain, x, y, w, h, true, true);
    mcDrawTitleBox(chain, x + 4, y + 4, w - 8, 19);
    char title[28];
    if (selCount > 0) {
        snprintf(title, sizeof(title), "A\xe7""\xf5""es - %d sel.", selCount);
    } else {
        snprintf(title, sizeof(title), "A\xe7""\xf5""es - Slot %d", s_activeSlot + 1);
    }
    mcDrawText(chain, font, x + (w - pmMeasureString(title)) / 2, y + 7, title, x + w - 8, false);

    for (int i = 0; i < s_actionCount; i++) {
        int ry = y + 29 + i * 18;
        bool sel = (i == s_actionSel);
        mcDrawItemBar(chain, x + 8, ry - 1, w - 16, 16, sel);
        char lblBuf[36];
        const char *lbl = lblBuf;
        if (s_actionIds[i] == ACT_COPY) {
            if (selCount > 0) snprintf(lblBuf, sizeof(lblBuf), "Copiar %d p/ Slot %d", selCount, dstSlotNum);
            else snprintf(lblBuf, sizeof(lblBuf), "Copiar para Slot %d", dstSlotNum);
        } else if (s_actionIds[i] == ACT_MOVE) {
            if (selCount > 0) snprintf(lblBuf, sizeof(lblBuf), "Mover %d p/ Slot %d", selCount, dstSlotNum);
            else snprintf(lblBuf, sizeof(lblBuf), "Mover para Slot %d", dstSlotNum);
        } else if (s_actionIds[i] == ACT_DELETE) {
            if (selCount > 1) snprintf(lblBuf, sizeof(lblBuf), "Apagar %d saves", selCount);
            else if (selCount == 1) strcpy(lblBuf, "Apagar 1 save");
            else strcpy(lblBuf, "Apagar Save");
        } else if (s_actionIds[i] == ACT_CLEAR_SEL) {
            lbl = "Limpar sele\xe7""\xe3""o";
        } else if (s_actionIds[i] == ACT_FORMAT) {
            lbl = "Formatar Cart\xe3""o";
        } else {
            lbl = "";
        }
        mcDrawText(chain, font, x + 14, ry + 1, lbl, x + w - 22, sel);
        if (sel) {
            pu20DrawArrow(chain, x + w - 18, ry + 9, s_animTick);
        }
    }

    mcDrawSolid(chain, x + 6, y + h - 20, w - 12, 1,
                mcIsSlim() ? (Pu20Rgb){ 100, 102, 98 } : (Pu20Rgb){ 96, 112, 210 });
    {
        char ftr[48];
        snprintf(ftr, sizeof(ftr), "%c OK    %c Cancelar",
                 (char)g_cfg.openGlyph, (char)g_cfg.backGlyph);
        pmPrintString(chain, font, x + 14, y + h - 16, ftr, x + w - 6);
    }
}

static void drawConfirmModal(DMAChain *chain, const TextureInfo *font, bool isFormat) {
    const int w = 224, h = 80;
    const int x = (320 - w) / 2;
    const int y = (240 - h) / 2;

    mcDrawBevelPanel(chain, x, y, w, h, true, true);
    mcDrawTitleBox(chain, x + 4, y + 4, w - 8, 19);
    char titleBuf[36];
    const char *title;
    if (isFormat) {
        title = "Formatar Cart\xe3""o?";
    } else {
        int selCount = countSelectedSaves(&s_slots[s_activeSlot]);
        if (selCount > 1) {
            snprintf(titleBuf, sizeof(titleBuf), "Apagar %d saves?", selCount);
            title = titleBuf;
        } else {
            title = "Apagar este save?";
        }
    }
    mcDrawText(chain, font, x + (w - pmMeasureString(title)) / 2, y + 7, title, x + w - 8, false);

    const char *opts[2] = { "N\xe3""o", "Sim" };
    for (int i = 0; i < 2; i++) {
        int bx = x + 30 + i * 92;
        int by = y + 32;
        bool sel = (s_confirmSel == i);
        mcDrawItemBar(chain, bx, by, 72, 18, sel);
        mcDrawText(chain, font, bx + (72 - pmMeasureString(opts[i])) / 2, by + 3, opts[i], bx + 70, sel);
        if (sel) {
            pu20DrawArrow(chain, bx + 72 - 12, by + 11, s_animTick);
        }
    }

    {
        char ftr[64];
        snprintf(ftr, sizeof(ftr), "Padr\xe3""o: N\xe3""o   %c Confirmar  %c Voltar",
                 (char)g_cfg.openGlyph, (char)g_cfg.backGlyph);
        pmPrintString(chain, font, x + 14, y + 58, ftr, x + w - 8);
    }
}

static void drawCopyingModal(DMAChain *chain, const TextureInfo *font) {
    const int w = 208, h = 62;
    const int x = (320 - w) / 2;
    const int y = (240 - h) / 2;

    mcDrawBevelPanel(chain, x, y, w, h, true, true);
    mcDrawTitleBox(chain, x + 4, y + 4, w - 8, 18);
    char msg[40];
    int curBlk = (s_copyStep < s_copyTotal) ? (s_copyStep + 1) : s_copyTotal;
    if (s_batchCount > 1) {
        int curItem = (s_batchPos < s_batchCount) ? (s_batchPos + 1) : s_batchCount;
        const char *verb = s_copyVerifying ? "Verif." : (s_batchIsMove ? "Movendo" : "Copiando");
        snprintf(msg, sizeof(msg), "%s %d/%d (B%d/%d)",
                 verb, curItem, s_batchCount, curBlk, s_copyTotal);
    } else {
        const char *verb = s_copyVerifying ? "Verificando" : (s_batchIsMove ? "Movendo" : "Copiando");
        snprintf(msg, sizeof(msg), "%s bloco %d/%d...", verb, curBlk, s_copyTotal);
    }
    mcDrawText(chain, font, x + (w - pmMeasureString(msg)) / 2, y + 6, msg, x + w - 8, false);

    const int barX = x + 16, barY = y + 32, barW = w - 32, barH = 14;
    mcDrawSolid(chain, barX, barY, barW, barH,
                mcIsSlim() ? (Pu20Rgb){ 136, 138, 132 } : (Pu20Rgb){ 14, 18, 44 });
    mcDrawSolid(chain, barX, barY, barW, 1, (Pu20Rgb){ 8, 10, 20 });
    mcDrawSolid(chain, barX, barY + barH - 1, barW, 1,
                mcIsSlim() ? (Pu20Rgb){ 228, 230, 224 } : (Pu20Rgb){ 120, 134, 220 });

    int totalFrames = s_copyTotal * (int)MC_FRAMES_PER_BLOCK;
    int doneFrames  = s_copyStep * (int)MC_FRAMES_PER_BLOCK + s_copyFrame;
    if (totalFrames > 0) {
        if (doneFrames > totalFrames) doneFrames = totalFrames;
        int fillW = ((barW - 4) * doneFrames) / totalFrames;
        if (fillW > 0) {
            Pu20Rgb barCol = mcIsSlim() ? (Pu20Rgb){ 28, 168, 84 } : (Pu20Rgb){ 40, 224, 110 };
            mcDrawSolid(chain, barX + 2, barY + 2, fillW, barH - 4, barCol);
        }
    }
}

static void drawSdPickerModal(DMAChain *chain, const TextureInfo *font) {
    const int x = 18, y = 24, w = 284, h = 192;
    mcDrawBevelPanel(chain, x, y, w, h, true, true);
    mcDrawTitleBox(chain, x + 4, y + 4, w - 8, 19);
    mcDrawText(chain, font, x + 10, y + 7, "Selecionar Jogo do SD", x + 190, false);

    const char *tgt = (s_targetSlotMask == 0x03u) ? "Alvo: Ambos" :
                      (s_targetSlotMask == 0x01u) ? "Alvo: Slot 1" : "Alvo: Slot 2";
    int tw = pmMeasureString(tgt);
    mcDrawText(chain, font, x + w - 10 - tw, y + 7, tgt, x + w - 4, false);

    int total = sdTotalItems();
    int prefix = sdPrefixCount();
    if (total == 0) {
        const char *m = "Pasta vazia";
        mcDrawText(chain, font, x + (w - pmMeasureString(m)) / 2, y + 86, m, x + w - 6, false);
    } else {
        for (int row = 0; row < MCMAN_SD_VISIBLE_ROWS; row++) {
            int idx = s_sdScroll + row;
            if (idx >= total) break;

            int ry = y + 30 + row * 17;
            bool sel = (idx == s_sdSel);
            if (sel) {
                mcDrawItemBar(chain, x + 6, ry - 1, w - 12, 16, true);
            }
            if (idx == 0) {
                mcDrawText(chain, font, x + 10, ry + 1, g_lang->mcPicoDefault, x + w - 22, sel);
            } else if (s_sdDepth > 0u && idx == 1) {
                mcDrawText(chain, font, x + 10, ry + 1, "[D]", x + 32, sel);
                mcDrawText(chain, font, x + 32, ry + 1, "..", x + w - 22, sel);
            } else {
                uint16_t fileIdx = (uint16_t)(idx - prefix);
                fileData *fd = file_manager_get_file_data(fileIdx);
                if (fd) {
                    if (fd->flag & 1u) {
                        mcDrawText(chain, font, x + 10, ry + 1, "[D]", x + 32, sel);
                        mcDrawText(chain, font, x + 32, ry + 1, fd->filename, x + w - 22, sel);
                    } else {
                        mcDrawText(chain, font, x + 10, ry + 1, fd->filename, x + w - 22, sel);
                    }
                }
            }
            if (sel) {
                pu20DrawArrow(chain, x + w - 18, ry + 9, s_animTick);
            }
        }
        if (s_sdScroll > 0) {
            mcDrawScrollArrow(chain, x + w / 2, y + 24, true);
        }
        if (s_sdScroll + MCMAN_SD_VISIBLE_ROWS < total) {
            mcDrawScrollArrow(chain, x + w / 2, y + h - 28, false);
        }
    }

    mcDrawSolid(chain, x + 6, y + h - 22, w - 12, 1,
                mcIsSlim() ? (Pu20Rgb){ 100, 102, 98 } : (Pu20Rgb){ 96, 112, 210 });
    {
        char openBuf[24];
        char backBuf[24];
        snprintf(openBuf, sizeof(openBuf), "%c Montar", (char)g_cfg.openGlyph);
        snprintf(backBuf, sizeof(backBuf), (s_sdDepth > 0u) ? "%c Subir" : "%c Voltar", (char)g_cfg.backGlyph);
        const char *items[4] = {
            openBuf,
            "\x88 \x89 Alvo",
            "\x8d \x8e P\xe1""g",
            backBuf
        };
        int widths[4];
        int totalW = 0;
        for (int i = 0; i < 4; i++) {
            widths[i] = pmMeasureString(items[i]);
            totalW += widths[i];
        }
        int span = (w - 16) - totalW;
        int gap = (span > 0) ? (span / 3) : 2;
        int curX = x + 8;
        for (int i = 0; i < 4; i++) {
            pmPrintString(chain, font, curX, y + h - 18, items[i], x + w - 6);
            curX += widths[i] + gap;
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Main frame draw & input handler                                           */
/* ------------------------------------------------------------------------- */

bool pmMcManDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                          uint16_t buttons, uint16_t prevButtons,
                          void (*sfxClick)(void), void (*sfxSlide)(void)) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    s_animTick++;
    if (s_toastFrames > 0) s_toastFrames--;
    pmStepCursorAnimation();

    if (s_state == MCM_STATE_BROWSE ||
        s_state == MCM_STATE_ACTIONS ||
        s_state == MCM_STATE_CONFIRM_DEL ||
        s_state == MCM_STATE_CONFIRM_FMT) {
        pollHotPlug();
    }

    if (s_state == MCM_STATE_COPYING) {
        stepCopyState();
    } else if (s_state == MCM_STATE_BROWSE) {
        if (pressed & g_cfg.backMask) {
            if (sfxSlide) sfxSlide();
            return false;
        }
        if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
            s_activeSlot ^= 1;
            if (sfxClick) sfxClick();
        } else if (pressed & BUTTON_MASK_DOWN) {
            McSlotState *st = &s_slots[s_activeSlot];
            if (st->summary.saveCount > 0) {
                st->selected = (st->selected + 1) % st->summary.saveCount;
                clampSelection(st);
                if (sfxClick) sfxClick();
            }
        } else if (pressed & BUTTON_MASK_UP) {
            McSlotState *st = &s_slots[s_activeSlot];
            if (st->summary.saveCount > 0) {
                st->selected = (st->selected > 0) ? (st->selected - 1) : (st->summary.saveCount - 1);
                clampSelection(st);
                if (sfxClick) sfxClick();
            }
        } else if (pressed & BUTTON_MASK_SQUARE) {
            McSlotState *st = &s_slots[s_activeSlot];
            if (st->present && st->summary.formatted && st->summary.saveCount > 0) {
                st->selectedMask ^= (uint16_t)(1u << st->selected);
                if (sfxClick) sfxClick();
            }
        } else if (pressed & (BUTTON_MASK_L1 | BUTTON_MASK_R1)) {
            McSlotState *st = &s_slots[s_activeSlot];
            if (st->present && st->summary.formatted && st->summary.saveCount > 0) {
                uint16_t allMask = (uint16_t)((1u << st->summary.saveCount) - 1u);
                if ((st->selectedMask & allMask) == allMask) {
                    st->selectedMask = 0;
                } else {
                    st->selectedMask = allMask;
                }
                if (sfxClick) sfxClick();
            }
        } else if (pressed & g_cfg.openMask) {
            buildActionsForActiveSlot();
            if (s_actionCount > 0) {
                s_state = MCM_STATE_ACTIONS;
                if (sfxClick) sfxClick();
            }
        } else if (pressed & BUTTON_MASK_TRIANGLE) {
            if (s_sdNeedsRootReload) {
                waitForDMADone();
                waitForGP0Ready();
                s_sdCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
                if (s_sdCount == 0) {
                    restoreMenuCdToc();
                    s_sdCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
                }
                s_sdDepth = 0;
                s_sdNeedsRootReload = false;
            }
            s_sdSel = 0;
            s_sdScroll = 0;
            s_state = MCM_STATE_SD_PICKER;
            if (sfxSlide) sfxSlide();
        }
    } else if (s_state == MCM_STATE_ACTIONS) {
        if (pressed & g_cfg.backMask) {
            s_state = MCM_STATE_BROWSE;
            if (sfxSlide) sfxSlide();
        } else if (pressed & BUTTON_MASK_DOWN) {
            s_actionSel = (s_actionSel + 1) % s_actionCount;
            if (sfxClick) sfxClick();
        } else if (pressed & BUTTON_MASK_UP) {
            s_actionSel = (s_actionSel > 0) ? (s_actionSel - 1) : (s_actionCount - 1);
            if (sfxClick) sfxClick();
        } else if (pressed & g_cfg.openMask) {
            int act = s_actionIds[s_actionSel];
            if (sfxClick) sfxClick();
            if (act == ACT_COPY) {
                startTransferSelected(false);
            } else if (act == ACT_MOVE) {
                startTransferSelected(true);
            } else if (act == ACT_DELETE) {
                s_confirmSel = 0;
                s_state = MCM_STATE_CONFIRM_DEL;
            } else if (act == ACT_FORMAT) {
                s_confirmSel = 0;
                s_state = MCM_STATE_CONFIRM_FMT;
            } else if (act == ACT_CLEAR_SEL) {
                s_slots[s_activeSlot].selectedMask = 0;
                s_state = MCM_STATE_BROWSE;
            }
        }
    } else if (s_state == MCM_STATE_CONFIRM_DEL || s_state == MCM_STATE_CONFIRM_FMT) {
        if (pressed & g_cfg.backMask) {
            s_state = MCM_STATE_BROWSE;
            if (sfxSlide) sfxSlide();
        } else if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
            s_confirmSel ^= 1;
            if (sfxClick) sfxClick();
        } else if (pressed & g_cfg.openMask) {
            if (sfxClick) sfxClick();
            if (s_confirmSel == 1) {
                if (s_state == MCM_STATE_CONFIRM_DEL) executeDeleteSelected();
                else executeFormatActiveSlot();
            } else {
                s_state = MCM_STATE_BROWSE;
            }
        }
    } else if (s_state == MCM_STATE_SD_PICKER) {
        int total = sdTotalItems();
        if (pressed & g_cfg.backMask) {
            if (s_sdDepth > 0u) {
                sdGoParent();
            } else {
                s_state = MCM_STATE_BROWSE;
            }
            if (sfxSlide) sfxSlide();
        } else if (pressed & BUTTON_MASK_LEFT) {
            if (s_targetSlotMask == 0x03u)      s_targetSlotMask = 0x02u;
            else if (s_targetSlotMask == 0x02u) s_targetSlotMask = 0x01u;
            else                                s_targetSlotMask = 0x03u;
            if (sfxClick) sfxClick();
        } else if (pressed & BUTTON_MASK_RIGHT) {
            if (s_targetSlotMask == 0x03u)      s_targetSlotMask = 0x01u;
            else if (s_targetSlotMask == 0x01u) s_targetSlotMask = 0x02u;
            else                                s_targetSlotMask = 0x03u;
            if (sfxClick) sfxClick();
        } else if (pressed & BUTTON_MASK_L1) {
            if (total > 0) {
                s_sdSel -= MCMAN_SD_VISIBLE_ROWS;
                if (s_sdSel < 0) s_sdSel = 0;
                clampSdSel();
                if (sfxClick) sfxClick();
            }
        } else if (pressed & BUTTON_MASK_R1) {
            if (total > 0) {
                s_sdSel += MCMAN_SD_VISIBLE_ROWS;
                if (s_sdSel >= total) s_sdSel = total - 1;
                clampSdSel();
                if (sfxClick) sfxClick();
            }
        } else if (pressed & BUTTON_MASK_DOWN) {
            if (total > 0) {
                s_sdSel = (s_sdSel + 1) % total;
                clampSdSel();
                if (sfxClick) sfxClick();
            }
        } else if (pressed & BUTTON_MASK_UP) {
            if (total > 0) {
                s_sdSel = (s_sdSel > 0) ? (s_sdSel - 1) : (total - 1);
                clampSdSel();
                if (sfxClick) sfxClick();
            }
        } else if ((pressed & g_cfg.openMask) && total > 0) {
            if (s_sdSel == 0) {
                if (sfxSlide) sfxSlide();
                restoreDefaultGameId(s_targetSlotMask);
            } else if (s_sdDepth > 0u && s_sdSel == 1) {
                if (sfxClick) sfxClick();
                sdGoParent();
            } else {
                uint16_t fileIdx = (uint16_t)(s_sdSel - sdPrefixCount());
                fileData *fd = file_manager_get_file_data(fileIdx);
                if (fd) {
                    if (fd->flag & 1u) {
                        if (sfxClick) sfxClick();
                        if (strcmp(fd->filename, "..") == 0) {
                            sdGoParent();
                        } else {
                            uint16_t rawIdx = file_manager_get_file_index(fileIdx);
                            if (s_sdDepth < 16) s_sdStack[s_sdDepth++] = (uint16_t)s_sdSel;
                            waitForDMADone();
                            waitForGP0Ready();
                            s_sdCount = pmLoadDirectoryListing(PICO_CMD_GOTO_DIRECTORY, rawIdx);
                            s_dirChanged = true;
                            s_sdSel = (s_sdCount > 0) ? 2 : 1;
                            s_sdScroll = 0;
                            clampSdSel();
                        }
                    } else {
                        uint16_t rawIdx = file_manager_get_file_index(fileIdx);
                        if (sfxSlide) sfxSlide();
                        mountGameIdFromSd(rawIdx);
                    }
                }
            }
        }
    }

    /* Full 320x240p background matching PicoMenu / BIOS */
    mcDrawBackground(chain);

    /* BIOS PU-20 / PM-41 header */
    mcDrawTitleBox(chain, 8, 4, 150, 21);
    const char *hdrTitle = "Memory Card";
    mcDrawText(chain, font, 8 + (150 - pmMeasureString(hdrTitle)) / 2, 7, hdrTitle, 154, false);

    mcDrawBevelPanel(chain, 162, 4, 150, 21, false, true);
    char idLabel[40];
    snprintf(idLabel, sizeof(idLabel), "ID: %s", s_activeGameId);
    int iw = pmMeasureString(idLabel);
    int ix = 162 + (150 - iw) / 2;
    if (ix < 166) ix = 166;
    mcDrawText(chain, font, ix, 7, idLabel, 308, false);

    /* Two side-by-side slot columns */
    drawSlotPanel(chain, font, 0, 8);
    drawSlotPanel(chain, font, 1, 162);

    /* Details / Toast box */
    drawDetailsBox(chain, font);

    if (g_cfg.snow && mcIsSlim()) {
        pmDrawMenuSnow(chain, s_animTick);
    }

    /* Footer bar matching PicoMenu's exact spacing & button glyph logic */
    {
        char actBuf[24];
        char markBuf[24];
        char backBuf[24];
        snprintf(actBuf, sizeof(actBuf), "%c A\xe7""\xf5""es", (char)g_cfg.openGlyph);
        snprintf(markBuf, sizeof(markBuf), "\x90 %s", g_lang->mcMark);
        snprintf(backBuf, sizeof(backBuf), "%c Sair", (char)g_cfg.backGlyph);
        const char *items[5] = {
            "\x88 \x89 Slot",
            actBuf,
            "\x95 Montar Jogo",
            markBuf,
            backBuf
        };
        int widths[5];
        int totalW = 0;
        for (int i = 0; i < 5; i++) {
            widths[i] = pmMeasureString(items[i]);
            totalW += widths[i];
        }
        int span = (320 - 12) - totalW;
        int gap = (span > 0) ? (span / 4) : 2;
        int curX = 6;
        for (int i = 0; i < 5; i++) {
            pmPrintString(chain, font, curX, 215, items[i], 318);
            curX += widths[i] + gap;
        }
    }

    /* Active sub-modal overlay */
    if (s_state == MCM_STATE_ACTIONS) {
        drawActionsModal(chain, font);
    } else if (s_state == MCM_STATE_CONFIRM_DEL) {
        drawConfirmModal(chain, font, false);
    } else if (s_state == MCM_STATE_CONFIRM_FMT) {
        drawConfirmModal(chain, font, true);
    } else if (s_state == MCM_STATE_COPYING) {
        drawCopyingModal(chain, font);
    } else if (s_state == MCM_STATE_SD_PICKER) {
        drawSdPickerModal(chain, font);
    }

    return true;
}
