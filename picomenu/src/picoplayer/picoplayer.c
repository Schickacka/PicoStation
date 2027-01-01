/*
 * PicoStation 2.0 - PicoPlayer (PU-20 CD-DA player + SoundScope)
 *
 * The CD transport is driven through the real PS1 CD-ROM controller:
 *   GETTN (0x13) / GETTD (0x14) to build the TOC
 *   SETMODE (0x0E) with CD-DA + SETLOC (0x02) + PLAY (0x03)
 *   PAUSE (0x09) / STOP (0x08) / GETLOCP (0x11) for position reporting
 *
 * The SoundScope reads the two SPU CD capture windows (0x0000 CD-Left and
 * 0x0400 CD-Right, 512 bytes each) selecting the half that is not being
 * written using SPU_STAT bit 11.
 */

#include "picoplayer.h"
#include "pp_iso_scan.h"
#include "pp_mdec.h"
#include "pp_skin.h"
#include "pp_viz.h"
#include "pm_proto.h"
#include "pm_sysinfo.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pu20_skin.h"
#include "pm_lang.h"

#include "controller.h"
#include "file_manager.h"
#include "gpu.h"
#include "pm_config.h"
#include "pm_ui.h"

#include "ps1/cdrom.h"
#include "ps1/gpucmd.h"
#include "ps1/registers.h"
#include "psxproject/cdrom.h"
#include "psxproject/delay.h"
#include "psxproject/irq.h"
#include "psxproject/system.h"

/* Cleared after blocking CD-ROM transport calls so the next waitForVblank()
 * always aligns to a fresh VBlank instead of firing mid-scanout (no flash!). */
extern volatile bool vblank;

/* spu.h uses a pre-existing `const` return qualifier; keep -Werror clean. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wignored-qualifiers"
#include "psxproject/spu.h"
#pragma GCC diagnostic pop

/* Keep the original Portuguese player for languages without a player translation. */
typedef enum {
    PP_TXT_TRACK,
    PP_TXT_AUDIOCD,
    PP_TXT_OPTICAL,
    PP_TXT_NOCD,
    PP_TXT_DATATRACK,
    PP_TXT_CDERROR,
    PP_TXT_PLAY,
    PP_TXT_PAUSE,
    PP_TXT_STOP,
    PP_TXT_REWIND,
    PP_TXT_FORWARD,
    PP_TXT_PREV,
    PP_TXT_NEXT,
    PP_TXT_ADDED,
    PP_TXT_REMOVED,
    PP_TXT_SECONDS,
    PP_TXT_FULL,
    PP_TXT_SOURCE,
    PP_TXT_RESUME,
    PP_TXT_SHUFFLE,
    PP_TXT_PROGRAM,
    PP_TXT_REPEAT,
    PP_TXT_TIME,
    PP_TXT_EXIT,
    PP_TXT_UNMOUNT,
    PP_TXT_ASK,
    PP_TXT_CONFIRM,
    PP_TXT_CURRENT,
    PP_TXT_NO,
    PP_TXT_YES,
    PP_TXT_SELECT,
    PP_TXT_NOSD,
    PP_TXT_INSERT,
    PP_TXT_CLOSE,
    PP_TXT_FOLDER,
    PP_TXT_CHOOSE,
    PP_TXT_WATCH,
    PP_TXT_MUSIC,
    PP_TXT_OPEN,
    PP_TXT_PAGE,
    PP_TXT_VIDEO,
    PP_TXT_NOVIDEO,
    PP_TXT_ONDISC,
    PP_TXT_NOFILES,
    PP_TXT_INFOLDER,
    PP_TXT_KEYPAD,
    PP_TXT_REPALL,
    PP_TXT_TRACKLEFT,
    PP_TXT_DISCLEFT,
    PP_TXT_SHUFFLEON,
    PP_TXT_SHUFFLEOFF,
    PP_TXT_PROGRAMON,
    PP_TXT_PROGRAMOFF,
    PP_TXT_REPEATOFF,
    PP_TXT_REPEATONE,
    PP_TXT_REPEATALL,
    PP_TXT_INVALID,
    PP_TXT_READERR,
    PP_TXT_SCAN,
    PP_TXT_VIDEOS,
    PP_TXT_TABLE,
    PP_TXT_GAMEDISC,
    PP_TXT_STRVIDEOS,
    PP_TXT_NOSTR,
    PP_TXT_MUSICDIR,
    PP_TXT_UP,
    PP_TXT_PICK,
    PP_TXT_DISCVIDEO,
} PpTextId;

static const char *ppText(PpTextId id) {
    static const char *const labels[][3] = {
        /* PT-BR, EN, NL */
        [PP_TXT_TRACK] = { "FAIXA ", "TRACK ", "TRACK " },
        [PP_TXT_AUDIOCD] = { "CD DE \xc1""UDIO", "AUDIO CD", "AUDIO-CD" },
        [PP_TXT_OPTICAL] = { "DISCO \xd3""PTICO", "OPTICAL DISC", "OPTISCHE DISC" },
        [PP_TXT_NOCD] = { "SEM CD DE \xc1""UDIO", "NO AUDIO CD", "GEEN AUDIO-CD" },
        [PP_TXT_DATATRACK] = { "FAIXA DE DADOS", "DATA TRACK", "DATATRACK" },
        [PP_TXT_CDERROR] = { "ERRO DE CD", "CD ERROR", "CD-FOUT" },
        [PP_TXT_PLAY] = { "REPRODUZIR", "PLAY", "AFSPELEN" },
        [PP_TXT_PAUSE] = { "PAUSAR", "PAUSE", "PAUZE" },
        [PP_TXT_STOP] = { "PARAR", "STOP", "STOP" },
        [PP_TXT_REWIND] = { "RETROCEDER", "REWIND", "TERUGSPOELEN" },
        [PP_TXT_FORWARD] = { "AVAN\xc7""AR", "FAST FORWARD", "VOORUITSPOELEN" },
        [PP_TXT_PREV] = { "ANTERIOR", "PREVIOUS", "VORIGE" },
        [PP_TXT_NEXT] = { "PR\xd3""XIMA", "NEXT", "VOLGENDE" },
        [PP_TXT_ADDED] = { "ADICIONADA", "ADDED", "TOEGEVOEGD" },
        [PP_TXT_REMOVED] = { "REMOVIDA", "REMOVED", "VERWIJDERD" },
        [PP_TXT_SECONDS] = { "SEG", "SEC", "SEC" },
        [PP_TXT_FULL] = { "TELA CHEIA", "FULL SCREEN", "VOL SCHERM" },
        [PP_TXT_SOURCE] = { "MUDAR FONTE", "SOURCE", "BRON KIEZEN" },
        [PP_TXT_RESUME] = { "CONTINUAR", "CONTINUE", "DOORGAAN" },
        [PP_TXT_SHUFFLE] = { "ALEAT\xd3""RIO", "SHUFFLE", "SHUFFLE" },
        [PP_TXT_PROGRAM] = { "PROGRAMAR", "PROGRAM", "PROGRAMMA" },
        [PP_TXT_REPEAT] = { "REPETIR", "REPEAT", "HERHALEN" },
        [PP_TXT_TIME] = { "TEMPO", "TIME", "TIJD" },
        [PP_TXT_EXIT] = { "SAIR", "EXIT", "SLUITEN" },
        [PP_TXT_UNMOUNT] = { "DESMONTAR IMAGEM?", "UNMOUNT IMAGE?", "IMAGE LOSKOPPELEN?" },
        [PP_TXT_ASK] = { "DESEJA REALMENTE", "DO YOU WANT TO", "WIL JE DEZE IMAGE" },
        [PP_TXT_CONFIRM] = { "DESMONTAR A IMAGEM:", "UNMOUNT THIS IMAGE?", "ECHT LOSKOPPELEN?" },
        [PP_TXT_CURRENT] = { "DISCO ATUAL", "CURRENT DISC", "HUIDIGE DISC" },
        [PP_TXT_NO] = { "N\xc3""O", "NO", "NEE" },
        [PP_TXT_YES] = { "SIM", "YES", "JA" },
        [PP_TXT_SELECT] = { "SELECIONAR M\xcd""DIA", "SELECT MEDIA", "MEDIA KIEZEN" },
        [PP_TXT_NOSD] = { "NENHUM CART\xc3""O SD.", "NO SD CARD.", "GEEN SD-KAART." },
        [PP_TXT_INSERT] = { "INSIRA UM CART\xc3""O SD", "INSERT AN SD CARD", "PLAATS EEN SD-KAART" },
        [PP_TXT_CLOSE] = { "E FECHE A TAMPA", "AND CLOSE THE LID", "EN SLUIT HET DEKSEL" },
        [PP_TXT_FOLDER] = { "SD:/PASTA/", "SD:/FOLDER/", "SD:/MAP/" },
        [PP_TXT_CHOOSE] = { "ESCOLHA UM JOGO (.CUE)", "PICK A GAME (.CUE)", "KIES EEN SPEL (.CUE)" },
        [PP_TXT_WATCH] = { "PARA VER V\xcd""DEOS STR", "FOR STR VIDEOS", "VOOR STR-VIDEO'S" },
        [PP_TXT_MUSIC] = { "OU SD:/PICOPLAYER/ MP3", "OR SD:/PICOPLAYER/ MP3", "OF SD:/PICOPLAYER/ MP3" },
        [PP_TXT_OPEN] = { "X: ABRIR   O: VOLTAR", "X: OPEN   O: BACK", "X: OPENEN   O: TERUG" },
        [PP_TXT_PAGE] = { "L1/R1: PAGINAR LISTA", "L1/R1: TURN PAGE", "L1/R1: BLADEREN" },
        [PP_TXT_VIDEO] = { "GAME VIDEO", "GAME VIDEO", "SPELVIDEO" },
        [PP_TXT_NOVIDEO] = { "NENHUM V\xcd""DEO STR", "NO STR VIDEOS", "GEEN STR-VIDEO'S" },
        [PP_TXT_ONDISC] = { "ENCONTRADO NESTE DISCO", "FOUND ON THIS DISC", "OP DEZE DISC" },
        [PP_TXT_NOFILES] = { "NENHUM ARQUIVO", "NO FILES FOUND", "GEEN BESTANDEN" },
        [PP_TXT_INFOLDER] = { "EM SD:/PICOPLAYER/", "IN SD:/PICOPLAYER/", "IN SD:/PICOPLAYER/" },
        [PP_TXT_KEYPAD] = { "FAIXA >20", "TRACK >20", "TRACK >20" },
        [PP_TXT_REPALL] = { "REP TUDO", "REP ALL", "ALLES HERH." },
        [PP_TXT_TRACKLEFT] = { "REST. FAIXA", "TRACK LEFT", "REST TRACK" },
        [PP_TXT_DISCLEFT] = { "REST. DISCO", "DISC LEFT", "REST DISC" },
        [PP_TXT_SHUFFLEON] = { "ALEAT\xd3""RIO ON", "SHUFFLE ON", "SHUFFLE AAN" },
        [PP_TXT_SHUFFLEOFF] = { "ALEAT\xd3""RIO OFF", "SHUFFLE OFF", "SHUFFLE UIT" },
        [PP_TXT_PROGRAMON] = { "PROGRAMAR ON", "PROGRAM ON", "PROGRAMMA AAN" },
        [PP_TXT_PROGRAMOFF] = { "PROGRAMAR OFF", "PROGRAM OFF", "PROGRAMMA UIT" },
        [PP_TXT_REPEATOFF] = { "REPETIR OFF", "REPEAT OFF", "HERHALEN UIT" },
        [PP_TXT_REPEATONE] = { "REPETIR 1", "REPEAT ONE", "EEN HERHALEN" },
        [PP_TXT_REPEATALL] = { "REPETIR TUDO", "REPEAT ALL", "ALLES HERHALEN" },
        [PP_TXT_INVALID] = { "FAIXA INV\xc1""LIDA", "INVALID TRACK", "ONGELDIGE TRACK" },
        [PP_TXT_READERR] = { "ERRO AO LER STR ", "STR READ ERROR ", "STR-LEESFOUT " },
        [PP_TXT_SCAN] = { "ESCANEANDO DISCO...", "SCANNING DISC...", "DISC SCANNEN..." },
        [PP_TXT_VIDEOS] = { " V\xcd""DEOS", " VIDEOS", " VIDEO'S" },
        [PP_TXT_TABLE] = { "LENDO TABELA ISO...", "READING ISO TABLE...", "ISO-TABEL LEZEN..." },
        [PP_TXT_GAMEDISC] = { "GAME DISC", "GAME DISC", "SPELDISC" },
        [PP_TXT_STRVIDEOS] = { " V\xcd""DEOS STR", " STR VIDEOS", " STR-VIDEO'S" },
        [PP_TXT_NOSTR] = { "SEM V\xcd""DEOS STR", "NO STR VIDEOS", "GEEN STR-VIDEO'S" },
        [PP_TXT_MUSICDIR] = { "SD:/PICOPLAYER/ M\xda""SICA", "SD:/PICOPLAYER/ MUSIC", "SD:/PICOPLAYER/ MUZIEK" },
        [PP_TXT_UP] = { ".. (VOLTAR)", ".. (BACK)", ".. (TERUG)" },
        [PP_TXT_PICK] = { "ESCOLHA O JOGO", "SELECT GAME", "KIES EEN SPEL" },
        [PP_TXT_DISCVIDEO] = { "DISC VIDEO", "DISC VIDEO", "DISCVIDEO" },
    };
    int lang = pmLangCurrent();
    return labels[id][lang == PM_LANG_NL ? 2 : lang == 0 ? 1 : 0];
}

#define PP_MAX_TRACKS     99
#define PP_LIST_VISIBLE   8
#define PP_GRID_COLS      5
#define PP_GRID_ROWS      4
#define PP_GRID_PAGE      (PP_GRID_COLS * PP_GRID_ROWS) /* 20 cells */

#define PP_SCOPE_SAMPLES  512
#define PP_SPECTRUM_BANDS 24
#define PP_KEYPAD_DIGITS  10

#define PP_CD_FRAMES_PER_SEC 75u
#define PP_CD_VOLUME         0x7FFFu

#define PP_SCOPE_MODES    24  /* BIOS sgfx_pattern_count (0x18) */

typedef enum {
    PP_FOCUS_GRID = 0,
    PP_FOCUS_MENU,
    PP_FOCUS_KEYPAD,
    PP_FOCUS_TRANSPORT
} PpFocus;

typedef enum {
    PP_REPEAT_OFF = 0,
    PP_REPEAT_ONE,
    PP_REPEAT_ALL
} PpRepeat;

enum {
    PP_MENU_CONTINUE = 0,
    PP_MENU_SHUFFLE,
    PP_MENU_PROGRAM,
    PP_MENU_REPEAT,
    PP_MENU_TIME,
    PP_MENU_EXIT,
    PP_MENU_COUNT
};

static struct {
    bool     active;
    bool     tocValid;
    bool     dataDisc;

    uint8_t  firstTrack;
    uint8_t  lastTrack;
    uint32_t startFrame[PP_MAX_TRACKS + 1];
    uint32_t lengthFrame[PP_MAX_TRACKS + 1];
    uint32_t discEndFrame;
    bool     dataTrack[PP_MAX_TRACKS + 1];

    uint8_t  curTrack;
    uint8_t  selTrack;
    uint8_t  page;
    uint8_t  focus;
    uint8_t  gridIndex;
    uint8_t  listCursor;
    uint8_t  listScroll;
    uint8_t  catalogCount;
    uint8_t  menuIndex;
    uint8_t  transportIndex;
    uint8_t  keypadIndex;
    bool     keypad;
    uint8_t  entry;
    uint8_t  entryCount;
    uint8_t  timeMode;
    uint8_t  repeatMode;
    bool     shuffle;
    bool     program;
    bool     programmed[PP_MAX_TRACKS + 1];
    uint8_t  programOrder[PP_MAX_TRACKS + 1];
    uint8_t  programCount;
    uint8_t  shuffleDeck[PP_MAX_TRACKS];
    uint8_t  shuffleCount;
    uint8_t  shufflePos;

    bool     playing;
    bool     paused;
    bool     videoMode;
    bool     browserMode;
    bool     unmountConfirm;
    uint8_t  unmountChoice;     /* 0 = NAO (default), 1 = SIM */
    bool     unmountWasPlaying;
    bool     requestExit;
    bool     lidOpened;
    uint8_t  exitFade;
    uint8_t  menuClickTimer;
    int8_t   menuClickIdx;
    uint8_t  trackClickTimer;
    int8_t   trackClickIdx;

    uint32_t posFrame;
    uint32_t tickAcc;
    uint32_t frame;
    uint32_t pollCounter;
    uint32_t rng;
    int      discAngle;

    uint8_t  fps;
    uint8_t  scopeMode;
    uint8_t  scopePalette;
    uint8_t  scopeSpeed;
    uint8_t  scopeTrailLevel;
    uint8_t  scopeBuf;
    int16_t  pendingDispX;
    bool     hasPendingDisp;
    bool     scope;
    bool     scopeTrails;
    uint32_t scopeFrame;
    uint32_t scopePhase;
    uint16_t scopeParamA;   /* sgfx param_a 0x52FC (0x10..0x300, def 0x100) */
    uint8_t  scopeParamB;   /* sgfx param_b 0x52F4 (0..8, capture divider) */
    uint32_t scopeLevel;    /* sgfx level 0x52F8 (SQUARE += 0x400) */
    uint16_t scopeFade;     /* sgfx fade var 0x800B60A4 (0xFF00 cleared) */
    uint8_t  scopeFadeTimer;/* sgfx var 0x800B60A0 (key_circle = 0x23) */
    uint8_t  scopeAuto;     /* sgfx auto flag 0x5320 */
    int8_t   scopeAutoDir;  /* sgfx var 0x5314 */
    uint8_t  scopeAutoTimer;/* sgfx var 0x5318 */
    uint32_t scopeCapCnt;   /* sgfx frame counter 0x548C */
    uint8_t  scopeHold;     /* TRIANGLE held (sgfx_set_hold) */
    int      turtleX;
    int      turtleY;
    uint8_t  turtleDir;

    int16_t  scopeL[PP_SCOPE_SAMPLES];
    int16_t  scopeR[PP_SCOPE_SAMPLES];
    uint8_t  spectrum[PP_SPECTRUM_BANDS];
    uint8_t  peak[PP_SPECTRUM_BANDS];
    uint8_t  levelL;
    uint8_t  levelR;

    char     toast[36];
    int16_t  toastTimer;
    uint16_t toastGen;
} s_pp;

/* 16-bit PCM scratch for the capture buffers (fixed in BSS, never on stack). */
static uint8_t s_captureBuf[2048] __attribute__((aligned(4)));
static uint8_t s_captureHalf = 0;

static bool ppScopeCaptureSpuDma(void) {
    volatile uint16_t *spuRegs = (volatile uint16_t *) 0x1F801C00u;
    volatile uint32_t *spuDelay = (volatile uint32_t *) 0x1F801014u;
    uint32_t t;
    s_captureHalf = (spuRegs[0xD7] & SPU_STAT_CAPTURE_BUF) ? 1u : 0u;
    *spuDelay = (*spuDelay & 0xF0FFFFFFu) | 0x22000000u;
    DMA_DPCR = (DMA_DPCR & 0xFFF0FFFFu) | 0x00080000u;
    spuRegs[0xD3] = 0;
    t = 100000u;
    while (spuRegs[0xD3] != 0 && --t) __asm__ volatile("");
    if (t == 0u) return false;
    spuRegs[0xD5] = (uint16_t) ((spuRegs[0xD5] & 0xFFCFu) | 0x0030u);
    t = 100000u;
    while ((spuRegs[0xD7] & 0x0030u) != 0x0030u && --t) __asm__ volatile("");
    if (t == 0u) {
        spuRegs[0xD5] &= 0xFFCFu;
        return false;
    }
    DMA_MADR(DMA_SPU) = (uint32_t) s_captureBuf;
    DMA_BCR(DMA_SPU)  = 0x00200010u;
    DMA_CHCR(DMA_SPU) = 0x01000200u;
    t = 200000u;
    while ((DMA_CHCR(DMA_SPU) & DMA_CHCR_ENABLE) && --t) __asm__ volatile("");
    if (t == 0u) {
        DMA_CHCR(DMA_SPU) = 0;
    }
    spuRegs[0xD3] = 0;
    spuRegs[0xD5] &= 0xFFCFu;
    t = 100000u;
    while ((spuRegs[0xD7] & 0x0030u) != 0u && --t) __asm__ volatile("");
    return (t != 0u);
}
static int16_t s_scopeRawL[512];
static int16_t s_scopeRawR[512];
static int32_t s_scopeProcL[512];
static int32_t s_scopeProcR[512];
static uint8_t s_probeBuf[2048] __attribute__((aligned(4)));
static PpTrackMeta s_catalog[PP_MAX_TRACKS];
static bool s_ppSdMounted = false;
static bool s_ppGameMounted = false;

/* Game Video (STR/MDEC) catalog & SD Media Browser state */
static PpVideoEntry s_videos[PP_MAX_VIDEOS];
static int          s_videoCount = 0;
static char         s_gameTitle[64];

/* Browser item types: 0 = .cue game, 1 = directory, 2 = SD Music shortcut, 3 = parent ".." */
static uint16_t s_browserRawIdx[PP_MAX_TRACKS];
static uint8_t  s_browserType[PP_MAX_TRACKS];
static uint8_t  s_browserDepth = 0;
static bool     s_browserNoSd = false;
static bool     s_prevWasVideoMode = false;

/* Album art cache in PS1 RAM (preloaded during SD scan before audio mount so
 * track switching never interrupts CD-DA / I2S playback). Deduplicates identical
 * covers (e.g. album-shared cover.cov) across all 99 tracks. */
#define PP_ART_PARTS       8
#define PP_ART_PART_BYTES  2114u
#define PP_ART_RAW_BYTES   (PP_ART_PARTS * PP_ART_PART_BYTES)
#define PP_ART_MAX_SLOTS   24

/* Um slot por alocacao de 17 KB: o heap do PS1 e dominado pelo
 * fileDataBuffer do menu (4096 x 258 B ~ 1,06 MB), entao um malloc unico
 * de 406 KB (24 slots) falhava (erro de bancada c102, 2026-12-08). */
static uint8_t    *s_artSlots[PP_ART_MAX_SLOTS];
static uint8_t     s_artTmp[PP_ART_RAW_BYTES] __attribute__((aligned(4)));
static uint8_t     s_artSlotCount = 0;
static int8_t      s_trackArtSlot[PP_MAX_TRACKS];
static int8_t      s_uploadedArtSlot = -1;
static TextureInfo s_artTex;

/* Dirty-rect tracker for single-buffered 640x480i: avoids wiping and redrawing
 * the full 640x480 background every frame (which caused severe 480i flicker &
 * combing on real PS1 hardware). Only updates changed widgets (< 0.4 ms, inside
 * VBlank) so the screen stays 100% rock-solid and stripe-free! */
static struct {
    bool     bgDirty;
    uint32_t dispSec;
    uint32_t marqueeStep;
    uint8_t  curTrack;
    uint8_t  timeMode;
    uint8_t  repeatMode;
    uint8_t  focus;
    uint8_t  listCursor;
    uint8_t  listScroll;
    uint8_t  menuIndex;
    uint8_t  transportIndex;
    uint8_t  keypadIndex;
    uint8_t  entry;
    uint8_t  entryCount;
    uint8_t  menuClickTimer;
    uint8_t  trackClickTimer;
    bool     playing;
    bool     paused;
    bool     shuffle;
    bool     program;
    bool     keypad;
    bool     unmountConfirm;
    uint8_t  unmountChoice;
    bool     hadToast;
    uint16_t toastGen;
    uint8_t  vuL;
    uint8_t  vuR;
    bool     videoMode;
    bool     cursorSaved;
    int16_t  cursorSaveX;
    int16_t  cursorSaveY;
} s_vis;

/* Hardware VRAM-to-VRAM blit (GP0 0x80) takes ~5 us — lets us save/restore the
 * concentric-rings background under the cursor, transport strip and minus sign
 * in free VRAM column x=960..1023 without EVER wiping the 640x480i screen! */
static void ppVramBlit(DMAChain *chain, int srcX, int srcY, int dstX, int dstY, int w, int h) {
    uint32_t *p = allocatePacket(chain, 4);
    p[0] = gp0_vramBlit();
    p[1] = gp0_xy(srcX, srcY);
    p[2] = gp0_xy(dstX, dstY);
    p[3] = gp0_xy(w, h);
}

static void ppArtFree(void) {
    for (uint8_t s = 0; s < s_artSlotCount; s++) {
        free(s_artSlots[s]);
        s_artSlots[s] = NULL;
    }
    s_artSlotCount = 0;
    s_uploadedArtSlot = -1;
    for (int i = 0; i < PP_MAX_TRACKS; i++) {
        s_trackArtSlot[i] = -1;
    }
}

static void ppEnsureArtUploaded(int catalogIdx) {
    int8_t slot = (catalogIdx >= 0 && catalogIdx < PP_MAX_TRACKS)
                      ? s_trackArtSlot[catalogIdx] : -1;
    if (slot < 0 || (uint8_t) slot >= s_artSlotCount || !s_artSlots[slot]) {
        s_uploadedArtSlot = -1;
        return;
    }
    if (slot == s_uploadedArtSlot) return;

    const uint8_t *raw = s_artSlots[slot];
    /* Set bit 15 (STP=1) on every CLUT entry so pure black (0x0000 -> 0x8000)
     * renders as crisp opaque black instead of GPU-transparent! */
    static uint16_t s_opaqueClut[256] __attribute__((aligned(4)));
    for (int i = 0; i < 256; i++) {
        uint16_t w = (uint16_t) raw[i * 2] | ((uint16_t) raw[i * 2 + 1] << 8);
        s_opaqueClut[i] = (uint16_t)(w | 0x8000u);
    }

    waitForDMADone();
    waitForGP0Ready();
    /* VRAM (640, 360) 128x128 8bpp + CLUT (640, 505) — zero overlap with PU-20 assets */
    uploadIndexedTexture(&s_artTex, raw + 512, s_opaqueClut,
                         640, 360, 640, 505, 128, 128, GP0_COLOR_8BPP);
    s_uploadedArtSlot = slot;
}


/* ------------------------------------------------------------------------- */
/* Small drawing helpers                                                     */
/* ------------------------------------------------------------------------- */

static void ppToast(const char *text) {
    size_t i = 0;

    if (!text) return;
    while (text[i] && i < sizeof(s_pp.toast) - 1) {
        s_pp.toast[i] = text[i];
        i++;
    }
    s_pp.toast[i] = '\0';
    s_pp.toastTimer = 90;
    s_pp.toastGen++;
}

static bool ppHasAudioTracks(void) {
    if (!s_pp.tocValid) return false;
    for (int t = s_pp.firstTrack; t <= s_pp.lastTrack; t++) {
        if (!s_pp.dataTrack[t]) return true;
    }
    return false;
}

static bool ppAudioReady(void) {
    return ppHasAudioTracks() && s_pp.curTrack >= s_pp.firstTrack &&
           s_pp.curTrack <= s_pp.lastTrack && !s_pp.dataTrack[s_pp.curTrack];
}

static uint32_t ppTrackLength(uint8_t track) {
    if (track < s_pp.firstTrack || track > s_pp.lastTrack) return 0;
    return s_pp.lengthFrame[track];
}

static uint32_t ppDiscRemaining(void) {
    if (!ppAudioReady()) return 0;
    uint32_t curLen = s_pp.lengthFrame[s_pp.curTrack];
    uint32_t rem = (curLen > s_pp.posFrame) ? (curLen - s_pp.posFrame) : 0u;
    for (int t = (int) s_pp.curTrack + 1; t <= (int) s_pp.lastTrack; t++) {
        if (!s_pp.dataTrack[t]) rem += s_pp.lengthFrame[t];
    }
    return rem;
}

static void ppCopyStr(char *dst, size_t dstSize, const char *src) {
    size_t i = 0;

    if (!dst || dstSize == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    while (src[i] && i + 1 < dstSize) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static const char *ppFormatTag(uint8_t fmt) {
    switch (fmt) {
        case PP_FMT_MP3:  return "MP3";
        case PP_FMT_WAV:  return "WAV";
        case PP_FMT_FLAC: return "FLC";
        case PP_FMT_OGG:  return "OGG";
        case PP_FMT_XA:   return "XA";
        case PP_FMT_DIR:  return "DIR";
        case PP_FMT_STR:  return "STR";
        case PP_FMT_CUE:  return "CUE";
        default:          return "CDA";
    }
}

static int ppCatalogIndexForTrack(uint8_t track) {
    for (int i = 0; i < (int) s_pp.catalogCount; i++) {
        if (s_catalog[i].trackNum == track) return i;
    }
    return -1;
}

static void ppSyncListToTrack(uint8_t track) {
    int idx = ppCatalogIndexForTrack(track);

    if (idx < 0) return;
    s_pp.listCursor = (uint8_t) idx;
    if (s_pp.listCursor < s_pp.listScroll) {
        s_pp.listScroll = s_pp.listCursor;
    } else if (s_pp.listCursor >= s_pp.listScroll + PP_LIST_VISIBLE) {
        s_pp.listScroll = (uint8_t) (s_pp.listCursor - PP_LIST_VISIBLE + 1);
    }
}

/* Fallback catalogue when SD:/PicoPlayer/ has no tracks (e.g. physical CD-DA). */
static void ppBuildCatalog(void) {
    s_pp.catalogCount = 0;
    s_pp.listCursor   = 0;
    s_pp.listScroll   = 0;

    if (!ppHasAudioTracks()) return;

    for (int t = s_pp.firstTrack; t <= s_pp.lastTrack && s_pp.catalogCount < PP_MAX_TRACKS; t++) {
        PpTrackMeta *m;
        char fallback[16];
        if (s_pp.dataTrack[t]) continue;

        m = &s_catalog[s_pp.catalogCount++];
        memset(m, 0, sizeof(*m));
        m->trackNum = (uint8_t) t;

        memcpy(fallback, ppText(PP_TXT_TRACK), 6);
        fallback[6] = (char) ('0' + (t / 10));
        fallback[7] = (char) ('0' + (t % 10));
        fallback[8] = '\0';
        ppCopyStr(m->title,  sizeof(m->title),  fallback);
        ppCopyStr(m->artist, sizeof(m->artist), ppText(PP_TXT_AUDIOCD));
        ppCopyStr(m->album,  sizeof(m->album),  ppText(PP_TXT_OPTICAL));
        m->format       = PP_FMT_CDDA;
        m->bitrateKbps  = 1411;
        m->sampleRateHz = 44100;
    }
}

static void ppSetSelection(uint8_t track) {
    if (track < s_pp.firstTrack) track = s_pp.firstTrack;
    if (track > s_pp.lastTrack)  track = s_pp.lastTrack;

    s_pp.selTrack = track;
    s_pp.page = (uint8_t)(((int)track - (int)s_pp.firstTrack) / PP_GRID_PAGE);
    s_pp.gridIndex = (uint8_t)(((int)track - (int)s_pp.firstTrack) % PP_GRID_PAGE);
    ppSyncListToTrack(track);
}

/* ------------------------------------------------------------------------- */
/* CD-ROM command layer                                                      */
/* ------------------------------------------------------------------------- */

static bool ppWait3(void) {
    for (int i = 0; i < 5000 && waitingForInt3 && waitingForInt5; i++) {
        delayMicroseconds(100);
    }
    if (waitingForInt3 && waitingForInt5) {
        waitingForInt5 = false;
        return false;
    }
    return waitingForInt5;
}

static bool ppCommand(uint8_t cmd, const uint8_t *arg, size_t argLength) {
    bool ok;

    /* Finish any in-flight GPU frame before blocking on a CD-ROM command so
     * the single-buffered 640x480i framebuffer never blinks mid-transfer. */
    waitForDMADone();
    waitForGP0Ready();
    issueCDROMCommand(cmd, arg, argLength);
    ok = ppWait3();
    vblank = false;
    return ok;
}

/* Wait for a command's second response (INT2) with a bounded timeout so real
 * PS1 hardware never sees a late PAUSE/STOP INT2 collide with the next command. */
static void ppWaitInt2(int maxMs) {
    int loops = maxMs * 10; /* 100 us per step */
    for (int i = 0; i < loops; i++) {
        if (!waitingForInt2 || !waitingForInt5) break;
        delayMicroseconds(100);
    }
    vblank = false;
}

static void ppWaitSecond(void) {
    ppWaitInt2(50);
}

static bool ppReadToc(void) {
    if (cdromBusy) return false;

    issueCDROMCommand(CDROM_CMD_GET_TN, NULL, 0);
    if (!ppWait3()) return false;

    if (cdromRespLength < 3) ppWaitSecond();

    if (cdromRespLength < 3) return false;

    uint8_t first = cdrom_decodeBCD(cdromResponse[1]);
    uint8_t last  = cdrom_decodeBCD(cdromResponse[2]);

    if (first < 1 || last < first || last > PP_MAX_TRACKS) return false;

    s_pp.firstTrack = first;
    s_pp.lastTrack  = last;

    for (int t = first; t <= last; t++) {
        uint8_t bcd = cdrom_encodeBCD((uint8_t)t);

        issueCDROMCommand(CDROM_CMD_GET_TD, &bcd, 1);
        if (!ppWait3()) return false;

        if (cdromRespLength < 3) ppWaitSecond();
        if (cdromRespLength < 3) return false;

        uint32_t mm = cdrom_decodeBCD(cdromResponse[1]);
        uint32_t ss = cdrom_decodeBCD(cdromResponse[2]);

        s_pp.startFrame[t] = (mm * 60u + ss) * PP_CD_FRAMES_PER_SEC;
        s_pp.dataTrack[t]  = false;
    }

    /* Lead-out: GETTD 00 returns the disc end on all retail drives. */
    {
        uint8_t zero = 0;
        issueCDROMCommand(CDROM_CMD_GET_TD, &zero, 1);
        if (ppWait3()) {
            if (cdromRespLength < 3) ppWaitSecond();
        }
        if (waitingForInt5 && cdromRespLength >= 3) {
            uint32_t mm = cdrom_decodeBCD(cdromResponse[1]);
            uint32_t ss = cdrom_decodeBCD(cdromResponse[2]);
            s_pp.discEndFrame = (mm * 60u + ss) * PP_CD_FRAMES_PER_SEC;
        } else {
            s_pp.discEndFrame = 0;
        }
    }

    for (int t = first; t <= last; t++) {
        uint32_t end;

        if (t < last) {
            end = s_pp.startFrame[t + 1];
        } else if (s_pp.discEndFrame > s_pp.startFrame[t]) {
            end = s_pp.discEndFrame;
        } else {
            end = s_pp.startFrame[t] + 4u * 60u * PP_CD_FRAMES_PER_SEC;
        }

        s_pp.lengthFrame[t] = (end > s_pp.startFrame[t])
                                  ? end - s_pp.startFrame[t] : 0;
    }

    return true;
}

/* Reads sector 16 of track 1 and checks for an ISO9660 / PS1 signature.
 * Covers both mixed-mode discs (track 1 data + CD-DA) and data-only discs
 * (track 1 data, 0 audio tracks). */
static bool ppProbeDataTrack1(void) {
    if (s_pp.lastTrack < 1) return false;

    uint32_t abs = s_pp.startFrame[s_pp.firstTrack];
    uint32_t lba = (abs > 150u) ? abs - 150u : 0u;
    lba += 16u;

    memset(s_probeBuf, 0, 32);
    startCDROMRead(lba, s_probeBuf, 1, 2048, true, true);
    if (!waitingForInt5) return false;

    if (memcmp(s_probeBuf + 1, "CD001", 5) == 0) return true;
    if (memcmp(s_probeBuf + 8, "PLAYSTATION", 11) == 0) return true;

    return false;
}

static void ppAudioEnable(bool enable) {
    if (enable) {
        SPU_CTRL = (uint16_t)(SPU_CTRL | SPU_CTRL_CDDA);
        SPU_CDDA_VOL_L = PP_CD_VOLUME;
        SPU_CDDA_VOL_R = PP_CD_VOLUME;
    } else {
        SPU_CDDA_VOL_L = 0;
        SPU_CDDA_VOL_R = 0;
        SPU_CTRL = (uint16_t)(SPU_CTRL & (uint16_t)~SPU_CTRL_CDDA);
    }
}

static bool ppSetLocAndPlay(uint32_t absFrame) {
    uint32_t lba = (absFrame > 150u) ? absFrame - 150u : 0u;
    CDROMMSF msf;
    uint8_t  mode = CDROM_MODE_CDDA;

    cdrom_convertLBAToMSF(&msf, lba);

    if (!ppCommand(CDROM_CMD_SETMODE, &mode, 1)) return false;
    if (!ppCommand(CDROM_CMD_SETLOC, (const uint8_t *)&msf, sizeof(msf))) {
        return false;
    }
    if (!ppCommand(CDROM_CMD_PLAY, NULL, 0)) return false;

    ppAudioEnable(true);
    return true;
}

/* ------------------------------------------------------------------------- */
/* Transport logic                                                           */
/* ------------------------------------------------------------------------- */

static uint8_t ppNextAudio(uint8_t from, int dir) {
    if (!s_pp.tocValid) return 0;

    int t = (int)from;

    for (int i = 0; i < PP_MAX_TRACKS + 1; i++) {
        t += dir;

        if (t > (int)s_pp.lastTrack)  t = (int)s_pp.firstTrack;
        if (t < (int)s_pp.firstTrack) t = (int)s_pp.lastTrack;

        if (!s_pp.dataTrack[t]) return (uint8_t)t;
    }

    return from;
}

/* True Fisher-Yates shuffle deck: visits every audio track ONCE before
 * reshuffling, so shuffle NEVER repeats an already-played track in a cycle! */
static void ppShuffleBuildDeck(uint8_t refTrack, bool pinFirst) {
    uint8_t count = 0;

    for (int t = s_pp.firstTrack; t <= s_pp.lastTrack && count < PP_MAX_TRACKS; t++) {
        if (!s_pp.dataTrack[t]) {
            s_pp.shuffleDeck[count++] = (uint8_t) t;
        }
    }
    s_pp.shuffleCount = count;
    s_pp.shufflePos   = 0;
    if (count <= 1) return;

    s_pp.rng ^= (s_pp.frame * 2654435761u) ^ (s_pp.posFrame * 2246822519u) ^
                ((uint32_t) s_pp.discAngle * 3266489917u);
    for (int i = (int) count - 1; i > 0; i--) {
        s_pp.rng = s_pp.rng * 1103515245u + 12345u;
        int j = (int) ((s_pp.rng >> 16) % (uint32_t) (i + 1));
        uint8_t tmp = s_pp.shuffleDeck[i];
        s_pp.shuffleDeck[i] = s_pp.shuffleDeck[j];
        s_pp.shuffleDeck[j] = tmp;
    }

    if (refTrack >= s_pp.firstTrack && refTrack <= s_pp.lastTrack && !s_pp.dataTrack[refTrack]) {
        if (pinFirst) {
            /* Keep currently playing track at index 0 so it counts as already played */
            for (int i = 0; i < (int) count; i++) {
                if (s_pp.shuffleDeck[i] == refTrack) {
                    uint8_t tmp = s_pp.shuffleDeck[0];
                    s_pp.shuffleDeck[0] = s_pp.shuffleDeck[i];
                    s_pp.shuffleDeck[i] = tmp;
                    break;
                }
            }
        } else if (s_pp.shuffleDeck[0] == refTrack) {
            /* On cycle wrap, avoid repeating the last track back-to-back */
            uint8_t tmp = s_pp.shuffleDeck[0];
            s_pp.shuffleDeck[0] = s_pp.shuffleDeck[count - 1];
            s_pp.shuffleDeck[count - 1] = tmp;
        }
    }
}

static void ppShuffleSyncTrack(uint8_t track) {
    if (!s_pp.shuffle) return;
    if (s_pp.shuffleCount == 0) {
        ppShuffleBuildDeck(track, true);
        return;
    }
    int found = -1;
    for (int i = 0; i < (int) s_pp.shuffleCount; i++) {
        if (s_pp.shuffleDeck[i] == track) {
            found = i;
            break;
        }
    }
    if (found < 0) {
        ppShuffleBuildDeck(track, true);
        return;
    }
    if (found > (int) s_pp.shufflePos) {
        /* Advance cursor by 1 and swap chosen track into the new slot */
        if ((int) s_pp.shufflePos + 1 < (int) s_pp.shuffleCount) {
            s_pp.shufflePos++;
        }
        uint8_t tmp = s_pp.shuffleDeck[s_pp.shufflePos];
        s_pp.shuffleDeck[s_pp.shufflePos] = s_pp.shuffleDeck[found];
        s_pp.shuffleDeck[found] = tmp;
    } else {
        /* User manually picked a previously-played track: rebuild deck starting here */
        ppShuffleBuildDeck(track, true);
    }
}

static void ppPlayTrack(uint8_t track) {
    if (!ppHasAudioTracks()) {
        ppToast(ppText(PP_TXT_NOCD));
        return;
    }

    if (track < s_pp.firstTrack || track > s_pp.lastTrack) return;
    if (s_pp.dataTrack[track]) {
        ppToast(ppText(PP_TXT_DATATRACK));
        return;
    }

    uint32_t abs = s_ppSdMounted ? 150u : s_pp.startFrame[track];

    /* Cleanly pause any active CD-DA stream before switching track so
     * rapid track skipping never collides with an in-flight HC05 command. */
    cdromBusy = false;
    if (s_pp.playing && !s_pp.paused) {
        if (ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
            ppWaitInt2(600);
        }
    }

    /* Tell RP2040 which SD track index (0..98) to stream at 00:02:00 (zero sled seek!). */
    if (s_ppSdMounted) {
        picoSendCommand(PICO_CMD_PICOPLAYER,
                        (uint16_t) (PICO_PP_SELECT_TRACK_MASK | (uint16_t) (track - 1)));
        delayMicroseconds(15000);
    }

    if (!ppSetLocAndPlay(abs)) {
        /* One clean recovery attempt after PAUSE */
        if (ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
            ppWaitInt2(400);
        }
        delayMicroseconds(15000);
        if (!ppSetLocAndPlay(abs)) {
            s_pp.playing = false;
            cdromBusy = false;
            ppToast(ppText(PP_TXT_CDERROR));
            return;
        }
    }

    s_pp.curTrack  = track;
    s_pp.posFrame  = 0;
    s_pp.playing   = true;
    s_pp.paused    = false;
    s_pp.tickAcc   = 0;
    s_pp.pollCounter = 0;
    ppSetSelection(track);
}

static void ppResume(void) {
    if (!ppAudioReady()) return;

    uint32_t abs = s_pp.startFrame[s_pp.curTrack] + s_pp.posFrame;

    if (!ppSetLocAndPlay(abs)) {
        ppToast(ppText(PP_TXT_CDERROR));
        return;
    }

    s_pp.playing = true;
    s_pp.paused  = false;
    ppToast(ppText(PP_TXT_PLAY));
}

static void ppPause(void) {
    if (!s_pp.playing || s_pp.paused) return;

    if (ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
        ppWaitInt2(250);
        s_pp.paused = true;
        ppToast(ppText(PP_TXT_PAUSE));
    }
}

static void ppStop(void) {
    if (s_pp.playing || s_pp.paused) {
        if (ppCommand(CDROM_CMD_STOP, NULL, 0)) {
            ppWaitInt2(250);
        }
    }

    s_pp.playing = false;
    s_pp.paused  = false;
    s_pp.posFrame = 0;
    ppAudioEnable(false);

    if (s_pp.tocValid && s_pp.curTrack >= s_pp.firstTrack) {
        uint32_t abs = s_pp.startFrame[s_pp.curTrack];
        uint32_t lba = (abs > 150u) ? abs - 150u : 0u;
        CDROMMSF msf;
        cdrom_convertLBAToMSF(&msf, lba);
        ppCommand(CDROM_CMD_SETLOC, (const uint8_t *)&msf, sizeof(msf));
    }

    ppToast(ppText(PP_TXT_STOP));
}

static void ppSeekRelative(int seconds) {
    if (!ppAudioReady()) return;

    int32_t target = (int32_t)s_pp.posFrame + seconds * 75;
    uint32_t length = ppTrackLength(s_pp.curTrack);

    if (target < 0) target = 0;
    if (length && target > (int32_t)length - 75) {
        target = (int32_t)length - 75;
    }
    if (target < 0) target = 0;

    s_pp.posFrame    = (uint32_t)target;
    s_pp.pollCounter = 0; /* Don't let GETLOC_P clobber posFrame mid-seek! */
    s_pp.tickAcc     = 0;

    uint32_t abs = s_pp.startFrame[s_pp.curTrack] + s_pp.posFrame;

    if (s_pp.playing && !s_pp.paused) {
        /* SETLOC is only reliable after PAUSE completes (INT3 + INT2). */
        cdromBusy = false;
        if (ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
            ppWaitInt2(400);
        }
        bool ok = ppSetLocAndPlay(abs);
        if (!ok) {
            if (ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
                ppWaitInt2(300);
            }
            delayMicroseconds(10000);
            ok = ppSetLocAndPlay(abs);
        }
        if (ok) {
            ppToast(seconds < 0 ? ppText(PP_TXT_REWIND) : ppText(PP_TXT_FORWARD));
        }
    } else {
        uint32_t lba = (abs > 150u) ? abs - 150u : 0u;
        CDROMMSF msf;
        cdrom_convertLBAToMSF(&msf, lba);
        ppCommand(CDROM_CMD_SETLOC, (const uint8_t *)&msf, sizeof(msf));
        ppToast(seconds < 0 ? ppText(PP_TXT_REWIND) : ppText(PP_TXT_FORWARD));
    }
}

static void ppAdvance(void) {
    if (!s_pp.tocValid) return;

    if (s_pp.repeatMode == PP_REPEAT_ONE) {
        ppPlayTrack(s_pp.curTrack);
        return;
    }

    uint8_t next;

    if (s_pp.shuffle) {
        if (s_pp.shuffleCount == 0) {
            ppShuffleBuildDeck(s_pp.curTrack, true);
        }
        if ((int) s_pp.shufflePos + 1 < (int) s_pp.shuffleCount) {
            s_pp.shufflePos++;
            next = s_pp.shuffleDeck[s_pp.shufflePos];
        } else {
            if (s_pp.repeatMode != PP_REPEAT_ALL) {
                ppStop();
                return;
            }
            ppShuffleBuildDeck(s_pp.curTrack, false);
            next = (s_pp.shuffleCount > 0) ? s_pp.shuffleDeck[0] : 0;
        }
    } else if (s_pp.program && s_pp.programCount > 0) {
        int index = -1;
        for (int i = 0; i < s_pp.programCount; i++) {
            if (s_pp.programOrder[i] == s_pp.curTrack) {
                index = i;
                break;
            }
        }

        if (index < 0) {
            index = 0;
        } else {
            index++;
        }

        if (index >= s_pp.programCount) {
            if (s_pp.repeatMode != PP_REPEAT_ALL) {
                ppStop();
                return;
            }
            index = 0;
        }
        next = s_pp.programOrder[index];
    } else {
        next = ppNextAudio(s_pp.curTrack, 1);

        if (next <= s_pp.curTrack) {
            if (s_pp.repeatMode != PP_REPEAT_ALL) {
                ppStop();
                return;
            }
        }
    }

    if (next != 0) ppPlayTrack(next);
}

static void ppManualNext(int dir) {
    if (!ppHasAudioTracks()) {
        ppToast(ppText(PP_TXT_NOCD));
        return;
    }

    uint8_t from = ppAudioReady() ? s_pp.curTrack : s_pp.selTrack;
    uint8_t next = 0;

    if (s_pp.shuffle) {
        if (s_pp.shuffleCount == 0) {
            ppShuffleBuildDeck(from, true);
        }
        if (dir < 0) {
            if (s_pp.shufflePos > 0) {
                s_pp.shufflePos--;
            }
            next = (s_pp.shuffleCount > 0) ? s_pp.shuffleDeck[s_pp.shufflePos] : 0;
        } else {
            if ((int) s_pp.shufflePos + 1 < (int) s_pp.shuffleCount) {
                s_pp.shufflePos++;
                next = s_pp.shuffleDeck[s_pp.shufflePos];
            } else {
                /* All tracks in this shuffle cycle played — build fresh non-repeating cycle */
                ppShuffleBuildDeck(from, false);
                next = (s_pp.shuffleCount > 0) ? s_pp.shuffleDeck[0] : 0;
            }
        }
    } else if (s_pp.program && s_pp.programCount > 0) {
        int index = -1;
        for (int i = 0; i < (int) s_pp.programCount; i++) {
            if (s_pp.programOrder[i] == from) {
                index = i;
                break;
            }
        }
        if (index < 0) {
            index = (dir >= 0) ? 0 : (int) s_pp.programCount - 1;
        } else {
            index = (index + ((dir >= 0) ? 1 : -1) + (int) s_pp.programCount) % (int) s_pp.programCount;
        }
        next = s_pp.programOrder[index];
    } else {
        next = ppNextAudio(from, dir);
    }

    if (next != 0) {
        ppToast((dir < 0) ? ppText(PP_TXT_PREV) : ppText(PP_TXT_NEXT));
        ppPlayTrack(next);
    }
}

static void ppSetTrack(uint8_t track) {
    if (s_pp.dataTrack[track]) return;
    if (s_pp.playing && !s_pp.paused && track == s_pp.curTrack) {
        ppPause();
        ppToast(ppText(PP_TXT_PAUSE));
    } else if (track == s_pp.curTrack && s_pp.paused) {
        ppResume();
        ppSetSelection(track);
        ppToast(ppText(PP_TXT_PLAY));
    } else {
        ppToast(ppText(PP_TXT_PLAY));
        ppPlayTrack(track);
    }
}

static void ppProgramRebuild(void) {
    s_pp.programCount = 0;

    for (int t = s_pp.firstTrack; t <= s_pp.lastTrack; t++) {
        if (!s_pp.dataTrack[t] && s_pp.programmed[t]) {
            s_pp.programOrder[s_pp.programCount++] = (uint8_t)t;
        }
    }
}

static void ppProgramEnable(void) {
    bool any = false;

    for (int t = s_pp.firstTrack; t <= s_pp.lastTrack; t++) {
        if (s_pp.programmed[t]) {
            any = true;
            break;
        }
    }

    if (!any) {
        for (int t = s_pp.firstTrack; t <= s_pp.lastTrack; t++) {
            s_pp.programmed[t] = !s_pp.dataTrack[t];
        }
    }

    ppProgramRebuild();
}

static void ppToggleProgramTrack(uint8_t track) {
    if (track < s_pp.firstTrack || track > s_pp.lastTrack) return;
    if (s_pp.dataTrack[track]) return;

    s_pp.programmed[track] = !s_pp.programmed[track];
    ppProgramRebuild();

    ppToast(s_pp.programmed[track] ? ppText(PP_TXT_ADDED) : ppText(PP_TXT_REMOVED));
}

/* ------------------------------------------------------------------------- */
/* Position, clock and scope capture                                         */
/* ------------------------------------------------------------------------- */

static bool ppPollPosition(void) {
    if (!ppAudioReady()) return false;

    /* GETLOC_P returns only INT3 (8 bytes), NEVER INT2. Use ppCommand() so we
     * wait cleanly for INT3 (< 1 ms) without a 50 ms INT2 timeout stall! */
    if (!ppCommand(CDROM_CMD_GETLOC_P, NULL, 0)) return false;
    if (cdromRespLength < 8) return false;

    int base = (cdromRespLength >= 9) ? 1 : 0;

    uint32_t abs = ((uint32_t)cdrom_decodeBCD(cdromResponse[base + 5]) * 60u +
                    (uint32_t)cdrom_decodeBCD(cdromResponse[base + 6])) *
                       PP_CD_FRAMES_PER_SEC +
                   (uint32_t)cdrom_decodeBCD(cdromResponse[base + 7]);

    if (abs < s_pp.startFrame[s_pp.curTrack]) return false;

    uint32_t rel = abs - s_pp.startFrame[s_pp.curTrack];

    if (rel < ppTrackLength(s_pp.curTrack) + PP_CD_FRAMES_PER_SEC) {
        s_pp.posFrame = rel;
        return true;
    }

    return false;
}

/* Forward declarations for Game Video (STR/MDEC) & SD Media Browser */
static void ppVideoPlay(int videoIdx);
static void ppVideoStop(void);
static void ppVideoPause(void);
static void ppVideoResume(void);
static void ppVideoStep(int delta);
static void ppVideoToggleFullscreen(void);
static void ppOpenMediaBrowser(void);
static void ppBrowserActivate(int itemIdx);
static void ppBrowserBack(void);

static uint32_t s_videoLastVb = 0;

static void ppTick(void) {
    s_pp.frame++;

    if (s_pp.browserMode) return;

    if (s_pp.videoMode) {
        if (!s_pp.playing || s_pp.paused) return;
        /* Advance strictly by real hardware VBlank interrupts (g_vblankCounter)
         * so the MIN:SEG timer stays quartz-accurate 1.000x even when heavy
         * VLC/MDEC frames span multiple VBlanks! */
        uint32_t nowVb   = g_vblankCounter;
        uint32_t deltaVb = nowVb - s_videoLastVb;
        s_videoLastVb    = nowVb;
        if (deltaVb > 15u) deltaVb = 15u;
        if (deltaVb > 0u) {
            uint32_t step = (PP_CD_FRAMES_PER_SEC << 16) / s_pp.fps;
            s_pp.tickAcc += step * deltaVb;
            s_pp.posFrame += s_pp.tickAcc >> 16;
            s_pp.tickAcc &= 0xFFFFu;
        }
        if (ppMdecIsEof()) {
            if (s_pp.repeatMode == PP_REPEAT_ONE) {
                ppVideoPlay((int) s_pp.curTrack - 1);
            } else if ((int) s_pp.curTrack < s_videoCount) {
                ppVideoPlay((int) s_pp.curTrack);
            } else if (s_pp.repeatMode == PP_REPEAT_ALL && s_videoCount > 0) {
                ppVideoPlay(0);
            } else {
                ppVideoStop();
            }
        }
        return;
    }

    if (!s_pp.playing || s_pp.paused) return;

    uint32_t step = (PP_CD_FRAMES_PER_SEC << 16) / s_pp.fps;
    s_pp.tickAcc += step;
    s_pp.posFrame += s_pp.tickAcc >> 16;
    s_pp.tickAcc &= 0xFFFFu;

    uint32_t length = ppTrackLength(s_pp.curTrack);

    if (length && s_pp.posFrame >= length) {
        ppAdvance();
        return;
    }

    s_pp.pollCounter++;

    if (s_pp.pollCounter >= 45u) {
        s_pp.pollCounter = 0;
        ppPollPosition();
    }
}

static int16_t ppSampleAt(const uint8_t *data, int index) {
    int offset = index * 2;
    return (int16_t)((uint16_t)data[offset] |
                     ((uint16_t)data[offset + 1] << 8));
}

/* BIOS sgfx capture (func_80045398 + framequeue gfx_capture_spu):
 * the SPU capture window is 0x800 bytes: L half0/half1 + R half0/half1
 * (256 samples each). Every frame the gain func recomputes processed
 * int32 arrays: proc[i] = raw[i] * param_a >> 8 (var_5490 = 100 and the
 * magic divide by 100 make the gain exactly param_a). A fresh DMA
 * capture is requested only every divider[param_b] frames
 * (func_80043BE4; table 1,2,4,6,12,15,20,30,60). */
static void ppScopeCaptureStep(void) {
    static const uint16_t kDiv[9] = { 1, 2, 4, 6, 12, 15, 20, 30, 60 };
    int gain = (int) s_pp.scopeParamA;
    int peakL = 0, peakR = 0;
    int i;

    if (gain < 0x10) gain = 0x10;
    if (gain > 0x300) gain = 0x300;

    if (!s_pp.playing || s_pp.paused) {
        for (i = 0; i < 512; i++) {
            s_scopeRawL[i] = 0; s_scopeRawR[i] = 0;
            s_scopeProcL[i] = 0; s_scopeProcR[i] = 0;
        }
        s_pp.levelL = (uint8_t)(s_pp.levelL > 1 ? s_pp.levelL - 1 : 0);
        s_pp.levelR = (uint8_t)(s_pp.levelR > 1 ? s_pp.levelR - 1 : 0);
        return;
    }

    s_pp.scopeCapCnt++;
    if (s_pp.scope) {
        uint8_t pb = s_pp.scopeParamB <= 8u ? s_pp.scopeParamB : 8u;
        if (s_pp.scopeFade != 0xFF00 && pb == 0) pb = 1;
        if (s_pp.scopeFrame == 0u || (s_pp.scopeCapCnt % kDiv[pb]) == 0) {
            if (ppScopeCaptureSpuDma()) {
                int base = s_captureHalf ? 256 : 0;
                for (i = 0; i < 512; i++) {
                    int idx = (base + i) & 511;
                    s_scopeRawL[i] = ppSampleAt(s_captureBuf, idx);
                    s_scopeRawR[i] = ppSampleAt(s_captureBuf + 0x400, idx);
                }
            }
        }
    } else if ((s_pp.scopeCapCnt % kDiv[s_pp.scopeParamB <= 8u ? s_pp.scopeParamB : 8u]) == 0) {
        download(0x0000u, s_captureBuf, 0x800, true); /* L+R 2048 B contiguous */
        for (i = 0; i < 512; i++) {
            s_scopeRawL[i] = ppSampleAt(s_captureBuf, i);
            s_scopeRawR[i] = ppSampleAt(s_captureBuf + 0x400, i);
        }
    }

    for (i = 0; i < 512; i++) {
        int al, ar;
        s_scopeProcL[i] = ((int32_t) s_scopeRawL[i] * gain) >> 8;
        s_scopeProcR[i] = ((int32_t) s_scopeRawR[i] * gain) >> 8;
        al = s_scopeRawL[i] < 0 ? -(int) s_scopeRawL[i] : s_scopeRawL[i];
        ar = s_scopeRawR[i] < 0 ? -(int) s_scopeRawR[i] : s_scopeRawR[i];
        if (al > peakL) peakL = al;
        if (ar > peakR) peakR = ar;
    }
    s_pp.levelL = (uint8_t) (peakL >> 11 > 15 ? 15 : peakL >> 11);
    s_pp.levelR = (uint8_t) (peakR >> 11 > 15 ? 15 : peakR >> 11);
}

/* ------------------------------------------------------------------------- */
/* CD Player UI — real PU-20 BIOS layout, rendered 1:1 at 640x480i.          */
/* Video mode: the BIOS player runs at 640x480i; PicoMenu runs at 320x240p.  */

static void ppVramClear(int x, int y, int w, int h,
                        uint8_t r, uint8_t g, uint8_t b) {
    waitForDMADone();
    waitForGP0Ready();
    GPU_GP0 = gp0_vramFill() | gp0_rgb(r, g, b);
    GPU_GP0 = gp0_xy(x, y);
    GPU_GP0 = gp0_xy(w, h);
    waitForGP0Ready();
}

static void ppSetVideoMode(bool wide, bool unblank) {
    bool pal = ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL);
    int centerX = 0x760;
    int centerY = pal ? 0xA3 : 0x88;
    int resW = wide ? 640 : 320;
    int resH = wide ? (pal ? 512 : 480) : (pal ? 256 : 240);
    GP1HorizontalRes hr = wide ? GP1_HRES_640 : GP1_HRES_320;
    GP1VerticalRes   vr = wide ? GP1_VRES_512 : GP1_VRES_256;
    int offX = (resW * (int) gp1_clockMultiplierH(hr)) / 2;
    int offY = (resH / (int) gp1_clockDividerV(vr)) / 2;

    waitForDMADone();
    waitForGP0Ready();

    /* Keep display blanked while switching resolution and wiping old buffers
     * so previous 320x240 double-buffers never flash on the 640x480i screen.
     * NO gp1_resetGPU here: the FS mode switch (mdecSetFullscreenVideoMode)
     * transitions cleanly without it, and the reset flushed a garbage
     * field mid-scanout on scope<->player transitions (visible scribbles). */
    GPU_GP1 = gp1_dispBlank(true);
    GPU_GP1 = gp1_fbRangeH(centerX - offX, centerX + offX);
    GPU_GP1 = gp1_fbRangeV(centerY - offY, centerY + offY);
    GPU_GP1 = gp1_fbMode(hr, vr, pal ? GP1_MODE_PAL : GP1_MODE_NTSC, wide,
                         GP1_COLOR_16BPP);
    GPU_GP1 = gp1_dmaRequestMode(GP1_DREQ_GP0_WRITE);
    GPU_GP1 = gp1_fbOffset(0, 0);

    ppVramClear(0, 0, 640, resH, 0, 0, 32);

    GPU_GP0 = gp0_texwindow(0, 0, 0, 0);
    GPU_GP0 = gp0_fbMask(false, false);
    GPU_GP0 = (0xE3u << 24) | 0u;
    GPU_GP0 = (0xE4u << 24) | (uint32_t) (resW - 1) |
              ((uint32_t) (resH - 1) << 10);
    GPU_GP0 = (0xE5u << 24) | 0u;
    GPU_GP0 = gp0_texpage(0, false, true);

    if (unblank) {
        GPU_GP1 = gp1_dispBlank(false);
    }
}

/* Switch to disjoint double-buffered 320x240p (NTSC) / 320x256p (PAL) for
 * SoundScope. Buffers occupy (0,0,320,H) and (320,0,320,H); VRAM x>=640
 * (PicoPlayer textures, fonts, spheres, album art) is untouched. */
static void ppSetScopeVideoMode(void) {
    bool pal = ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL);
    int resW = 320;
    int resH = pal ? 256 : 240;
    int centerX = 0x760;
    int centerY = pal ? 0xA3 : 0x88;
    int offX = (resW * (int) gp1_clockMultiplierH(GP1_HRES_320)) / 2;
    int offY = (resH / (int) gp1_clockDividerV(GP1_VRES_256)) / 2;

    waitForDMADone();
    waitForGP0Ready();

    GPU_GP1 = gp1_dispBlank(true);
    GPU_GP1 = gp1_fbRangeH(centerX - offX, centerX + offX);
    GPU_GP1 = gp1_fbRangeV(centerY - offY, centerY + offY);
    GPU_GP1 = gp1_fbMode(GP1_HRES_320, GP1_VRES_256,
                         pal ? GP1_MODE_PAL : GP1_MODE_NTSC, false,
                         GP1_COLOR_16BPP);
    GPU_GP1 = gp1_dmaRequestMode(GP1_DREQ_GP0_WRITE);
    GPU_GP1 = gp1_fbOffset(320, 0);

    ppVramClear(0, 0, 640, resH, 0, 0, 0);

    GPU_GP0 = gp0_flushCache();
    GPU_GP0 = gp0_texwindow(0, 0, 0, 0);
    GPU_GP0 = gp0_fbMask(false, false);
    GPU_GP0 = gp0_fbOffset1(0, 0);
    GPU_GP0 = gp0_fbOffset2(319, resH - 1);
    GPU_GP0 = gp0_fbOrigin(0, 0);
    GPU_GP0 = gp0_texpage(0, true, true);
    waitForGP0Ready();

    GPU_GP1 = gp1_dispBlank(false);
}

/* ------------------------------------------------------------------------- */

#define PP_TRANSPORT_COUNT 7
#define PP_TRANSPORT_X     58

#define PP_GRID_X0         400
#define PP_GRID_Y0         134
#define PP_GRID_DX         48
#define PP_GRID_DY         48
#define PP_GRID_R          20

#define PP_PANEL_TITLE_X   452
#define PP_PANEL_TITLE_Y   44
#define PP_PANEL_TITLE_W   172
#define PP_PANEL_TITLE_H   47

static const uint16_t kTransportY[PP_TRANSPORT_COUNT] = {
    66, 123, 180, 237, 294, 351, 408
};

static const uint8_t kTransportR[PP_TRANSPORT_COUNT] = {
    22, 22, 28, 22, 22, 22, 22
};

static const uint8_t kTransportClut[PP_TRANSPORT_COUNT] = {
    PU20_CLUT_GREEN,
    PU20_CLUT_GREEN,
    PU20_CLUT_INDIGO,
    PU20_CLUT_RED,
    PU20_CLUT_GOLD,
    PU20_CLUT_YELLOW,
    PU20_CLUT_YELLOW
};

static const Pu20Rgb ppWhite = { 255, 255, 255 };

static void ppSolid(DMAChain *chain, int x, int y, int w, int h, Pu20Rgb c) {
    RgbColor rgb;

    rgb.r = c.r;
    rgb.g = c.g;
    rgb.b = c.b;
    pmDrawSolidRect(chain, x, y, w, h, rgb);
}

static int ppTrackClut(int track) {
    /* Exact 20-cell PU-20 BIOS palette verified from bios_cd_vazio.sav &
     * 01_bios_real_cdplayer.png:
     *   1,2,6,7 = gold | 3,4,8,13 = yellow | 5,9,10,14 = green |
     *   11,12 = red | 16,17 = purple | 15,18,19,20 = indigo */
    static const uint8_t map20[20] = {
        PU20_CLUT_GOLD,   PU20_CLUT_GOLD,   PU20_CLUT_YELLOW, PU20_CLUT_YELLOW, PU20_CLUT_GREEN,
        PU20_CLUT_GOLD,   PU20_CLUT_GOLD,   PU20_CLUT_YELLOW, PU20_CLUT_GREEN,  PU20_CLUT_GREEN,
        PU20_CLUT_RED,    PU20_CLUT_RED,    PU20_CLUT_YELLOW, PU20_CLUT_GREEN,  PU20_CLUT_INDIGO,
        PU20_CLUT_PURPLE, PU20_CLUT_PURPLE, PU20_CLUT_INDIGO, PU20_CLUT_INDIGO, PU20_CLUT_INDIGO
    };

    if (track < 1) track = 1;
    return map20[(track - 1) % 20];
}

static int ppGridTrack(int index) {
    return (int) s_pp.firstTrack + index;
}

static void ppCentered(DMAChain *chain, const TextureInfo *font, int cx,
                       int y, const char *text, Pu20Rgb color) {
    int width = pmMeasureString(text);
    int x     = cx - width / 2;

    pu20DrawTextShadow(chain, font, x, y, text, 640, color);
}

static void ppDrawDigits(DMAChain *chain, int cx, int y, const char *text) {
    int x = cx - pu20FontWidth(1, text) / 2;

    pu20DrawFont(chain, 1, x, y, text, ppWhite);
}

static void ppDrawCursor(DMAChain *chain, int tipX, int tipY) {
    pu20DrawShellCursor(chain, tipX, tipY);
}

static void ppCenteredFont(DMAChain *chain, int size, int cx, int y,
                           const char *text) {
    int w = pu20FontWidth(size, text);

    pu20DrawFont(chain, size, cx - w / 2, y, text, ppWhite);
}

static uint32_t ppDisplayFrames(void) {
    uint32_t length = ppTrackLength(s_pp.curTrack);
    uint32_t value  = s_pp.posFrame;

    if (s_pp.timeMode == 1) {
        value = (length > s_pp.posFrame) ? (length - s_pp.posFrame) : 0;
    } else if (s_pp.timeMode == 2) {
        value = ppDiscRemaining();
    }

    if (value > 99u * 60u * PP_CD_FRAMES_PER_SEC) {
        value = 99u * 60u * PP_CD_FRAMES_PER_SEC;
    }
    return value;
}

static void ppDrawPrataPanel(DMAChain *chain, int x, int y, int w, int h,
                             bool active, const PpSkinPalette *sk) {
    Pu20Rgb top = active ? sk->accentHi : sk->panelTop;
    Pu20Rgb bot = active ? sk->accent   : sk->panelBot;
    Pu20Rgb hi  = active ? sk->accentHi : sk->edgeHi;
    Pu20Rgb lo  = active ? sk->accent   : sk->edgeLo;

    pu20DrawGradientQuad(chain, x, y, x + w, y + h, top, top, bot, bot, false);
    /* 2px anti-flicker bevel borders (no 1px horizontal rules in 480i) */
    ppSolid(chain, x, y, w, 2, hi);
    ppSolid(chain, x, y, 2, h, hi);
    ppSolid(chain, x, y + h - 2, w, 2, lo);
    ppSolid(chain, x + w - 2, y, 2, h, lo);
}

static void ppDrawTransportGlyph(DMAChain *chain, int icon, int cx, int cy,
                                 bool large, Pu20Rgb col) {
    switch (icon) {
        case PU20_ICON_PLAY:
            if (large) {
                pu20DrawGradientTriangle(chain, cx - 10, cy - 9, col,
                                         cx - 10, cy + 9, col,
                                         cx + 15, cy, col, false);
            } else {
                pu20DrawGradientTriangle(chain, cx - 6, cy - 7, col,
                                         cx - 6, cy + 7, col,
                                         cx + 10, cy, col, false);
            }
            break;
        case PU20_ICON_PAUSE:
            ppSolid(chain, cx - 7, cy - 7, 5, 14, col);
            ppSolid(chain, cx + 2, cy - 7, 5, 14, col);
            break;
        case PU20_ICON_STOP:
            ppSolid(chain, cx - 6, cy - 6, 13, 13, col);
            break;
        case PU20_ICON_PREV:
            ppSolid(chain, cx - 13, cy - 7, 3, 14, col);
            pu20DrawGradientTriangle(chain, cx + 2, cy - 7, col,
                                     cx + 2, cy + 7, col,
                                     cx - 10, cy, col, false);
            pu20DrawGradientTriangle(chain, cx + 12, cy - 7, col,
                                     cx + 12, cy + 7, col,
                                     cx + 1, cy, col, false);
            break;
        case PU20_ICON_NEXT:
            ppSolid(chain, cx + 10, cy - 7, 3, 14, col);
            pu20DrawGradientTriangle(chain, cx - 12, cy - 7, col,
                                     cx - 12, cy + 7, col,
                                     cx - 1, cy, col, false);
            pu20DrawGradientTriangle(chain, cx - 2, cy - 7, col,
                                     cx - 2, cy + 7, col,
                                     cx + 10, cy, col, false);
            break;
        case PU20_ICON_FF:
            pu20DrawGradientTriangle(chain, cx - 13, cy - 7, col,
                                     cx - 13, cy + 7, col,
                                     cx + 1, cy, col, false);
            pu20DrawGradientTriangle(chain, cx, cy - 7, col,
                                     cx, cy + 7, col,
                                     cx + 13, cy, col, false);
            break;
        default: /* PU20_ICON_REW */
            pu20DrawGradientTriangle(chain, cx + 13, cy - 7, col,
                                     cx + 13, cy + 7, col,
                                     cx - 1, cy, col, false);
            pu20DrawGradientTriangle(chain, cx, cy - 7, col,
                                     cx, cy + 7, col,
                                     cx - 13, cy, col, false);
            break;
    }
}

static void ppDrawProgressBar(DMAChain *chain) {
    const PpSkinPalette *sk = ppSkinCurrent();
    int fillW = 0;

    if (s_pp.playing || s_pp.paused) {
        uint32_t len = ppTrackLength(s_pp.curTrack);
        if (len > 0u) {
            uint32_t w = (uint32_t)(((uint64_t)s_pp.posFrame * 248ull) / len);
            if (w > 248u) w = 248u;
            fillW = (int)w;
        }
    }

    ppSolid(chain, 104, 144, 248, 2, sk->edgeLo);
    ppSolid(chain, 104, 152, 248, 2, sk->edgeLo);
    ppSolid(chain, 104, 146, 248, 6, sk->trackEmpty);
    if (fillW > 0) {
        ppSolid(chain, 104, 146, fillW, 6, sk->trackFill);
    }
}

static void ppDrawVuHorizontal(DMAChain *chain) {
    const PpSkinPalette *sk = ppSkinCurrent();
    int lvlL = (int)s_pp.levelL;
    int lvlR = (int)s_pp.levelR;

    if (s_pp.videoMode) {
        /* Video: nem o esboco — restaura o fundo limpo da faixa do VU
         * (snapshot salvo no full draw, mesmo padrao do toast). */
        ppVramBlit(chain, 246, 480, 92, 405, 260, 32);
        return;
    }

    /* VU horizontal (reposicionado a pedido do usuario): 2 fileiras
     * na faixa vazia logo abaixo dos botoes REPETIR/TEMPO (terminam em
     * y402), longe do toast/hints (y296..321) e do splat SAIR (x396+).
     * Segmentos 13x6 passo 15 a partir de x109; rotulos E/D (g_lang)
     * a esquerda em x96 com o MEIO da letra alinhado ao meio da barra
     * (glifo 13 px: desenha em barraY-3). Fileiras separadas em 18 px. */
    for (int s = 0; s < 16; s++) {
        int x = 109 + s * 15;
        Pu20Rgb actCol = (s <= 9) ? sk->okGreen
                                  : ((s <= 13) ? sk->warnAmber : sk->alertRed);
        ppSolid(chain, x, 409, 13, 6, (s < lvlL) ? actCol : sk->trackEmpty);
        ppSolid(chain, x, 427, 13, 6, (s < lvlR) ? actCol : sk->trackEmpty);
    }
    pu20DrawFontClean(chain, 0, 96, 409 - 3, g_lang->vuLeft, sk->ink);
    pu20DrawFontClean(chain, 0, 96, 427 - 3, g_lang->vuRight, sk->ink);
}

static void ppDrawDisplay(DMAChain *chain, const TextureInfo *font) {
    (void) font;
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata     = ppSkinIsPrata();
    Pu20Rgb txtCol = prata ? sk->ink : ppWhite;
    Pu20Rgb subCol = prata ? sk->inkDim : ppWhite;
    uint32_t value = ppDisplayFrames();
    int seconds    = (int) ((value / PP_CD_FRAMES_PER_SEC) % 60u);
    int minutes    = (int) ((value / PP_CD_FRAMES_PER_SEC) / 60u);
    int track      = s_pp.curTrack;
    char buffer[4];

    if (s_pp.keypad) {
        if (s_pp.entryCount == 0) {
            buffer[0] = '-';
            buffer[1] = '-';
            buffer[2] = '\0';
        } else {
            buffer[0] = (char) ('0' + (s_pp.entry % 10));
            buffer[1] = '-';
            buffer[2] = '\0';
        }
    } else {
        int catIdx = ppCatalogIndexForTrack(s_pp.curTrack);
        track = (catIdx >= 0) ? (catIdx + 1) : 0;
        if (track > 99) track = 99;
        if (track >= 10) {
            buffer[0] = (char) ('0' + track / 10);
            buffer[1] = (char) ('0' + track % 10);
            buffer[2] = '\0';
        } else {
            buffer[0] = (char) ('0' + track);
            buffer[1] = '\0';
        }
    }

    bool hasAudio = ppHasAudioTracks();

    /* Track sphere (128, 95) r=26 or flat panel (102, 69, 52, 52) */
    if (prata) {
        ppDrawPrataPanel(chain, 102, 69, 52, 52, false, sk);
        pu20DrawFont(chain, 1, 128 - pu20FontWidth(1, buffer) / 2, 86, buffer, txtCol);
    } else {
        pu20DrawSphereClut(chain, 128, 95, 26, PU20_CLUT_INDIGO);
        ppDrawDigits(chain, 128, 86, buffer);
    }

    /* Minus sign: shown ONLY when counting remaining track or disc time.
     * Preto na Prata (o accent cinza sumia no painel claro). */
    if (hasAudio && (s_pp.timeMode == 1 || s_pp.timeMode == 2)) {
        if (prata) {
            ppSolid(chain, 171, 91, 24, 6, sk->ink);
        } else {
            pu20DrawSphereQuad(chain, 171, 91, 195, 97, PU20_CLUT_GOLD);
        }
    }

    /* Minutes sphere (225, 95) r=26 or flat panel (199, 69, 52, 52) */
    if (prata) {
        ppDrawPrataPanel(chain, 199, 69, 52, 52, false, sk);
    } else {
        pu20DrawSphereClut(chain, 225, 95, 26, PU20_CLUT_INDIGO);
    }
    if (hasAudio) {
        buffer[0] = (char) ('0' + minutes / 10);
        buffer[1] = (char) ('0' + minutes % 10);
        buffer[2] = '\0';
        const char *mstr = (minutes < 10) ? buffer + 1 : buffer;
        if (prata) {
            pu20DrawFont(chain, 1, 225 - pu20FontWidth(1, mstr) / 2, 86, mstr, txtCol);
        } else {
            ppDrawDigits(chain, 225, 86, mstr);
        }
    }

    /* MIN badge */
    if (prata) {
        ppDrawPrataPanel(chain, 179, 113, 34, 18, false, sk);
        pu20DrawFont(chain, 0, 196 - pu20FontWidth(0, "MIN") / 2, 117, "MIN", subCol);
    } else {
        pu20DrawSphereClut(chain, 196, 122, 17, PU20_CLUT_INDIGO);
        ppCenteredFont(chain, 0, 196, 117, "MIN");
    }

    /* Separator dot between Minutes and Seconds */
    if (prata) {
        ppSolid(chain, 259, 112, 6, 6, sk->accent);
    } else {
        pu20DrawSphereClut(chain, 262, 115, 6, PU20_CLUT_GOLD);
    }

    /* Seconds sphere (300, 95) r=26 or flat panel (274, 69, 52, 52) */
    if (prata) {
        ppDrawPrataPanel(chain, 274, 69, 52, 52, false, sk);
    } else {
        pu20DrawSphereClut(chain, 300, 95, 26, PU20_CLUT_INDIGO);
    }
    if (hasAudio) {
        buffer[0] = (char) ('0' + seconds / 10);
        buffer[1] = (char) ('0' + seconds % 10);
        buffer[2] = '\0';
        if (prata) {
            pu20DrawFont(chain, 1, 300 - pu20FontWidth(1, buffer) / 2, 86, buffer, txtCol);
        } else {
            ppDrawDigits(chain, 300, 86, buffer);
        }
    }

    /* SEG badge */
    if (prata) {
        ppDrawPrataPanel(chain, 311, 113, 34, 18, false, sk);
        pu20DrawFont(chain, 0, 328 - pu20FontWidth(0, ppText(PP_TXT_SECONDS)) / 2, 117, ppText(PP_TXT_SECONDS), subCol);
    } else {
        pu20DrawSphereClut(chain, 328, 122, 17, PU20_CLUT_INDIGO);
        ppCenteredFont(chain, 0, 328, 117, ppText(PP_TXT_SECONDS));
    }
}

static void ppDrawTransportRow(DMAChain *chain) {
    /* BIOS column order: NEXT / FF / PLAY / STOP / PAUSE / REW / PREV.
     * The active transport state enlarges to r=28 (STOP when stopped, PLAY
     * when playing, PAUSE when paused), matching real PU-20 BIOS behaviour. */
    static const uint8_t iconMap[PP_TRANSPORT_COUNT] = {
        PU20_ICON_NEXT,
        PU20_ICON_FF,
        PU20_ICON_PLAY,
        PU20_ICON_STOP,
        PU20_ICON_PAUSE,
        PU20_ICON_REW,
        PU20_ICON_PREV
    };
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata = ppSkinIsPrata();
    int activeIdx = s_pp.playing ? (s_pp.paused ? 4 : 2) : 3;

    for (int i = 0; i < PP_TRANSPORT_COUNT; i++) {
        bool isAct = (i == activeIdx);
        if (prata) {
            int s = isAct ? 26 : 21;
            ppDrawPrataPanel(chain, PP_TRANSPORT_X - s, kTransportY[i] - s,
                             s * 2, s * 2, isAct, sk);
            ppDrawTransportGlyph(chain, iconMap[i], PP_TRANSPORT_X,
                                 kTransportY[i], isAct, isAct ? ppWhite : sk->ink);
        } else {
            int r = isAct ? 28 : 22;
            /* Glifo PRETO sobre a esfera (como na BIOS): a tinta por
             * familia (pico/4) lia-se cinza/suja sobre o gloss. */
            pu20DrawSphereClut(chain, PP_TRANSPORT_X, kTransportY[i],
                               r, kTransportClut[i]);
            pu20DrawTransportIconScaled(chain, iconMap[i], PP_TRANSPORT_X,
                                        kTransportY[i], isAct,
                                        (Pu20Rgb){ 0, 0, 0 });
        }
    }
    (void) kTransportR;
}

static bool ppTrackHasBigSphere(int track) {
    if (s_pp.dataTrack[track]) return false;
    if (s_pp.program) return s_pp.programmed[track];
    /* Keep every audio track's numbered 3D sphere visible in the SD list
     * (never shrink earlier tracks when jumping ahead; only the playing
     * track replaces its number with '>'). */
    return true;
}

static void ppDrawTrackBall(DMAChain *chain, int cx, int cy, int track,
                            bool ballVisible) {
    char num[3];

    if (track >= 10) {
        num[0] = (char) ('0' + (track / 10));
        num[1] = (char) ('0' + (track % 10));
        num[2] = '\0';
    } else {
        num[0] = (char) ('0' + track);
        num[1] = '\0';
    }

    if (ballVisible) {
        pu20DrawSphereClut(chain, cx, cy, PP_GRID_R, ppTrackClut(track));
    } else {
        /* Small 3D gold/red status dot behind un-sphered tracks (PU-20 style). */
        int dotClut = (s_pp.dataTrack[track] || track == (int) s_pp.curTrack - 1)
                          ? PU20_CLUT_RED : PU20_CLUT_GOLD;
        pu20DrawSphereClut(chain, cx, cy, 5, dotClut);
    }
    ppDrawDigits(chain, cx, cy - 9, num);
}

static void ppFormatDec2(char *out, int val) {
    if (val < 0) val = 0;
    if (val > 99) val = 99;
    out[0] = (char) ('0' + (val / 10));
    out[1] = (char) ('0' + (val % 10));
    out[2] = '\0';
}

static int ppProgramPos(uint8_t track) {
    for (int i = 0; i < (int) s_pp.programCount; i++) {
        if (s_pp.programOrder[i] == track) return i + 1;
    }
    return 0;
}

static void ppExtractExtTag(char *out, size_t outSize, const char *filename, const char *fallback) {
    const char *dot = strrchr(filename, '.');
    if (!dot || dot[1] == '\0') {
        strncpy(out, fallback, outSize - 1u);
        out[outSize - 1u] = '\0';
        return;
    }
    size_t n = 0;
    for (const char *p = dot + 1; *p && n + 1u < outSize && n < 3u; p++) {
        char c = *p;
        if (c >= 'a' && c <= 'z') c = (char) (c - 'a' + 'A');
        out[n++] = c;
    }
    out[n] = '\0';
    if (n == 0u) {
        strncpy(out, fallback, outSize - 1u);
        out[outSize - 1u] = '\0';
    }
}

static void ppFormatHms(char *out, uint32_t totalSec) {
    uint32_t hh = totalSec / 3600u;
    uint32_t mm = (totalSec / 60u) % 60u;
    uint32_t ss = totalSec % 60u;
    if (hh > 99u) hh = 99u;
    out[0] = (char) ('0' + (hh / 10u));
    out[1] = (char) ('0' + (hh % 10u));
    out[2] = ':';
    out[3] = (char) ('0' + (mm / 10u));
    out[4] = (char) ('0' + (mm % 10u));
    out[5] = ':';
    out[6] = (char) ('0' + (ss / 10u));
    out[7] = (char) ('0' + (ss % 10u));
    out[8] = '\0';
}

static void ppDrawMenuBtnIcon(DMAChain *chain, const TextureInfo *font,
                              uint8_t spX, uint8_t spY, uint8_t spW, uint8_t spH,
                              int x, int y, int dstW, int dstH) {
    if (!font || font->width == 0u) return;
    uint32_t *p = allocatePacket(chain, 9);
    uint8_t u0 = (uint8_t) (font->u + spX);
    uint8_t v0 = (uint8_t) (font->v + spY);
    uint8_t u1 = (uint8_t) (u0 + spW);
    uint8_t v1 = (uint8_t) (v0 + spH);
    p[0] = gp0_quad(true, false);
    p[1] = gp0_xy(x, y);
    p[2] = gp0_uv(u0, v0, font->clut);
    p[3] = gp0_xy(x + dstW, y);
    p[4] = gp0_uv(u1, v0, font->page);
    p[5] = gp0_xy(x, y + dstH);
    p[6] = gp0_uv(u0, v1, 0);
    p[7] = gp0_xy(x + dstW, y + dstH);
    p[8] = gp0_uv(u1, v1, 0);
}

static void ppDrawVideoHintsBar(DMAChain *chain, const TextureInfo *font) {
    if (s_pp.browserMode) return;
    /* MUDAR FONTE sempre visivel, independente do status do player
     * (pedido do usuario — antes sumia durante a reproducao). */

    Pu20Rgb hintCol = ppSkinIsPrata() ? ppSkinCurrent()->inkDim
                                      : (Pu20Rgb){ 216, 224, 255 };

    /* Left-aligned tightly under the info/PiP panel (x=109, y=291): [SELECT] TELA CHEIA */
    if (s_pp.videoMode) {
        ppDrawMenuBtnIcon(chain, font, 48, 91, 10, 13, 109, 291, 15, 19);
        pu20DrawFontClean(chain, 0, 127, 296, ppText(PP_TXT_FULL), hintCol);
    }

    /* Right-aligned tightly under the info/PiP panel (ending at x=350): [TRIANGLE] MUDAR FONTE */
    {
        const char *lbl = ppText(PP_TXT_SOURCE);
        int lblW = pu20FontWidth(0, lbl);
        int tx   = 350 - lblW;
        /* Meio do icone (18 px) alinhado ao meio do texto (13 px em y296):
         * icone em y296 + (13-18)/2 = 293 (antes 291, desalinhado). */
        ppDrawMenuBtnIcon(chain, font, 72, 104, 10, 13, tx - 17, 293, 14, 18);
        pu20DrawFontClean(chain, 0, tx, 296, lbl, hintCol);
    }
}

static void ppDrawGridRow(DMAChain *chain, int row, bool partial) {
    const int listX     = 364;
    const int listW     = 262;
    const int listY0    = 106;
    const int rowH      = 28;
    const int sphereCx  = 379;
    const int titleX    = 396;
    const int badgeX    = 582;
    const int badgeW    = 40;
    const int durW      = 68;
    const int durX      = badgeX - durW - 4; /* 510..578 */
    const int titleMaxX = s_pp.videoMode ? (durX - 6) : 576;
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata          = ppSkinIsPrata();
    bool hasAudio       = (s_pp.catalogCount > 0);

    int rowY = listY0 + row * rowH;
    int cy   = rowY + 12;
    int idx  = (int) s_pp.listScroll + row;

    if (partial) {
        /* Redescentio parcial (marquee): limpa so esta fileira — cadeia
         * curta p/ caber no VBlank (sem flicker). A limpeza nao passa do
         * risco inferior (y325): na ultima fileira ela apagava o
         * delimitador e o fundo vazava por baixo dele. */
        int clearH = rowH;
        if (rowY + clearH > 325) clearH = 325 - rowY;
        if (clearH > 0) {
            if (prata) {
                /* Fatia do gradiente do painel na altura absoluta da fileira. */
                int tNum = (rowY + clearH / 2) - 102;
                Pu20Rgb cc;
                if (tNum < 0) tNum = 0;
                if (tNum > 224) tNum = 224;
                cc.r = (uint8_t) ((int) sk->panelTop.r +
                    ((int) sk->panelBot.r - (int) sk->panelTop.r) * tNum / 224);
                cc.g = (uint8_t) ((int) sk->panelTop.g +
                    ((int) sk->panelBot.g - (int) sk->panelTop.g) * tNum / 224);
                cc.b = (uint8_t) ((int) sk->panelTop.b +
                    ((int) sk->panelBot.b - (int) sk->panelTop.b) * tNum / 224);
                ppSolid(chain, 361, rowY, 266, clearH, cc);
            } else {
                ppSolid(chain, 361, rowY, 266, clearH, (Pu20Rgb){ 10, 14, 52 });
            }
        }
        if (rowY + rowH > 325) {
            if (prata) {
                ppSolid(chain, 360, 324, 268, 2, sk->edgeLo);
            } else {
                ppSolid(chain, 360, 325, 268, 1, (Pu20Rgb){ 65, 65, 139 });
            }
        }
    }

    if (!hasAudio || idx >= (int) s_pp.catalogCount) {
        if (prata) {
            ppSolid(chain, sphereCx - 3, cy - 3, 6, 6, sk->edgeLo);
        } else {
            pu20DrawSphereClut(chain, sphereCx, cy, 4, ppTrackClut(row + 1));
        }
        return;
    }

    const PpTrackMeta *m = &s_catalog[idx];
    bool focused   = (s_pp.focus == PP_FOCUS_GRID && (int) s_pp.listCursor == idx);
    bool isCurrent = (!s_pp.browserMode && m->trackNum == s_pp.curTrack);
    bool isPlaying = (isCurrent && s_pp.playing && !s_pp.paused);
    /* Browser (.cue/voltar): sem bolinha numerada — so ponteiro e o
     * destaque da fileira (pedido do usuario; "voltar" nao e numero). */
    bool bigBall   = !s_pp.browserMode &&
                     (isCurrent || focused ||
                      (!s_pp.videoMode && ppTrackHasBigSphere(m->trackNum)) ||
                      (s_pp.videoMode && idx < s_videoCount));
    /* Cor da bolinha = bolinha menor do slot (ppTrackClut por fileira),
     * nao a cor por formato (vermelho fixo no CD-DA). Pedido do usuario. */
    int  clut      = ppTrackClut(row + 1);
    Pu20Rgb rowBg  = prata ? sk->accent : (Pu20Rgb){ 65, 65, 139 };
    Pu20Rgb bdgCol = prata ? (focused ? sk->accentHi : (isCurrent ? sk->accent : sk->trackEmpty))
                           : (isCurrent ? (Pu20Rgb){ 88, 92, 190 }
                                        : (Pu20Rgb){ 56, 58, 128 });
    Pu20Rgb bdgTxt = prata ? ((focused || !isCurrent) ? sk->ink : ppWhite) : ppWhite;
    const char *tag = ppFormatTag(m->format);

    if (focused) {
        if (prata) {
            ppSolid(chain, listX, rowY, listW, 24, rowBg);
        } else {
            pu20DrawSemiRect(chain, listX, rowY, listW, 24, rowBg);
        }
    }

    /* Sphere/disc ahead of the track name (full r=11 or small dot r=4) */
    if (bigBall) {
        char num[3];
        int showNum = idx + 1;
        if (s_pp.program) {
            int qpos = ppProgramPos(m->trackNum);
            if (qpos > 0) showNum = qpos;
        }
        Pu20Rgb discTxt = ppWhite;
        if (prata) {
            ppDrawPrataPanel(chain, sphereCx - 11, cy - 10, 22, 20, isCurrent, sk);
            if (!isCurrent) discTxt = sk->ink;
        } else {
            /* Esfera da grade no tamanho anterior (r11) — r20 ficou
             * grande demais (pedido do usuario, 2026-12-08). */
            pu20DrawSphereClut(chain, sphereCx, cy, 11, clut);
        }
        if (isPlaying) {
            pu20DrawFont(chain, 0, sphereCx + 1 - pu20FontWidth(0, ">") / 2, cy - 5, ">", discTxt);
        } else if (showNum >= 10) {
            num[0] = (char) ('0' + (showNum / 10));
            num[1] = (char) ('0' + (showNum % 10));
            num[2] = '\0';
            pu20DrawFont(chain, 0, sphereCx - pu20FontWidth(0, num) / 2, cy - 5, num, discTxt);
        } else {
            num[0] = (char) ('0' + showNum);
            num[1] = '\0';
            pu20DrawFont(chain, 0, sphereCx - pu20FontWidth(0, num) / 2, cy - 5, num, discTxt);
        }
    } else {
        if (prata) {
            ppSolid(chain, sphereCx - 3, cy - 3, 6, 6, sk->edgeLo);
        } else {
            /* Esfera pequena da grade = r4 (tamanho anterior). */
            pu20DrawSphereClut(chain, sphereCx, cy, 4, clut);
        }
    }

    /* Track title / ID3 tag (with gentle horizontal marquee on focused row) */
    {
        const char *txt = m->title;
        int len = (int) strlen(txt);
        int fullW = pu20FontWidth(0, txt);
        int availW = titleMaxX - titleX;
        Pu20Rgb titleCol = prata ? (focused ? ppWhite : sk->ink)
                                 : (isCurrent ? (Pu20Rgb){ 255, 244, 160 } : ppWhite);

        /* Quick BIOS-style fade-to-black -> back-to-white click pulse on
         * the song name (10 frames total: 10..6 darkens, 5..1 restores). */
        if (s_pp.trackClickTimer > 0 && s_pp.trackClickIdx == idx) {
            int t = (int) s_pp.trackClickTimer;
            int factor = (t > 5) ? ((t - 5) * 255) / 5
                                 : ((5 - t) * 255) / 5;
            titleCol.r = (uint8_t) (((int) titleCol.r * factor) / 255);
            titleCol.g = (uint8_t) (((int) titleCol.g * factor) / 255);
            titleCol.b = (uint8_t) (((int) titleCol.b * factor) / 255);
        }

        if (focused && fullW > availW && len > 12) {
            int step = (int) ((s_pp.frame / 14u) % (uint32_t) (len + 4));
            if (step > 3 && step < len - 6) {
                txt += (step - 3);
            }
        }
        pu20DrawFontClippedClean(chain, 0, titleX, rowY + 7, titleMaxX,
                                 txt, titleCol);
    }

    /* Compact right-aligned badges:
     *   Video mode: | HH:MM:SS | EXT | (real file extension: STR / FMV / MOV ...)
     *   Music/Browser: | EXT | (MP3 / WAV / CUE / DIR / CDA) */
    if (s_pp.videoMode && idx < s_videoCount) {
        char durStr[10];
        char extTag[6];
        uint32_t durSec = (s_videos[idx].sectors + 75u) / 150u;
        ppFormatHms(durStr, durSec);
        ppExtractExtTag(extTag, sizeof(extTag), s_videos[idx].name, "STR");

        Pu20Rgb durCol = prata ? (focused ? sk->accentHi : sk->trackEmpty)
                               : (isCurrent ? (Pu20Rgb){ 70, 74, 160 }
                                            : (Pu20Rgb){ 38, 42, 104 });
        Pu20Rgb durTxt = prata ? sk->ink : (Pu20Rgb){ 196, 232, 255 };
        ppSolid(chain, durX, rowY + 4, durW, 16, durCol);
        pu20DrawFontClean(chain, 0, durX + (durW - pu20FontWidth(0, durStr)) / 2,
                          rowY + 6, durStr, durTxt);

        ppSolid(chain, badgeX, rowY + 4, badgeW, 16, bdgCol);
        pu20DrawFontClean(chain, 0, badgeX + (badgeW - pu20FontWidth(0, extTag)) / 2,
                          rowY + 6, extTag, bdgTxt);
    } else {
        ppSolid(chain, badgeX, rowY + 4, badgeW, 16, bdgCol);
        pu20DrawFontClean(chain, 0, badgeX + (badgeW - pu20FontWidth(0, tag)) / 2,
                          rowY + 6, tag, bdgTxt);
    }
}


static void ppDrawGrid(DMAChain *chain, const TextureInfo *font) {
    /* Evolved PU-20 right-hand panel: scrollable SD:/PicoPlayer/ song list
     * with 3D Phong spheres ahead of every song name (coloured by format,
     * dynamic full/small sphere size matching PU-20 BIOS semantics) plus
     * compact format badges (MP3/WAV/FLC/OGG/XA/CDA) and the page sphere. */
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata          = ppSkinIsPrata();
    bool hasAudio       = (s_pp.catalogCount > 0);

    (void) font;
    (void) ppDrawTrackBall;

    /* Self-contained dark PU-20 or Studio Prata panel for the 8-track list so
     * scrolling/cursor updates redraw ONLY this 268x224 box (< 0.4 ms, inside VBlank!) */
    if (prata) {
        ppDrawPrataPanel(chain, 360, 102, 268, 224, false, sk);
    } else {
        Pu20Rgb boxBg  = { 10, 14, 52 };
        Pu20Rgb boxBrd = { 65, 65, 139 };
        ppSolid(chain, 360, 102, 268, 224, boxBg);
        ppSolid(chain, 360, 102, 268, 1,   boxBrd);
        ppSolid(chain, 360, 325, 268, 1,   boxBrd);
        ppSolid(chain, 360, 102, 1,   224, boxBrd);
        ppSolid(chain, 627, 102, 1,   224, boxBrd);
    }

    for (int row = 0; row < PP_LIST_VISIBLE; row++) {
        ppDrawGridRow(chain, row, false);
    }

    /* List footer: bottom-right sphere/disc showing current page (e.g. "1/3") */
    if (hasAudio) {
        int totalPages = ((int) s_pp.catalogCount + PP_LIST_VISIBLE - 1) / PP_LIST_VISIBLE;
        int curPage    = ((int) s_pp.listScroll / PP_LIST_VISIBLE) + 1;
        char pgStr[8];
        int p = 0;

        if (curPage > totalPages) curPage = totalPages;
        if (curPage >= 10) pgStr[p++] = (char) ('0' + (curPage / 10) % 10);
        pgStr[p++] = (char) ('0' + (curPage % 10));
        pgStr[p++] = '/';
        if (totalPages >= 10) pgStr[p++] = (char) ('0' + (totalPages / 10) % 10);
        pgStr[p++] = (char) ('0' + (totalPages % 10));
        pgStr[p] = '\0';

        if (prata) {
            ppDrawPrataPanel(chain, 572, 326, 44, 36, false, sk);
            pu20DrawFont(chain, 0, 594 - pu20FontWidth(0, pgStr) / 2, 338, pgStr, sk->ink);
        } else {
            pu20DrawSphereClut(chain, 594, 344, 21, PU20_CLUT_INDIGO);
            ppCenteredFont(chain, 0, 594, 338, pgStr);
        }
    } else {
        if (prata) {
            ppDrawPrataPanel(chain, 572, 326, 44, 36, false, sk);
        } else {
            pu20DrawSphereClut(chain, 594, 344, 21, PU20_CLUT_INDIGO);
        }
    }
}

static void ppDrawKeypad(DMAChain *chain, const TextureInfo *font) {
    static const int layout[PP_KEYPAD_DIGITS] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 0 };
    static const uint8_t keyClut[PP_KEYPAD_DIGITS] = {
        PU20_CLUT_GOLD, PU20_CLUT_GOLD, PU20_CLUT_YELLOW, PU20_CLUT_YELLOW,
        PU20_CLUT_GREEN, PU20_CLUT_GOLD, PU20_CLUT_GOLD, PU20_CLUT_YELLOW,
        PU20_CLUT_GREEN, PU20_CLUT_GREEN
    };
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata = ppSkinIsPrata();

    for (int i = 0; i < PP_KEYPAD_DIGITS; i++) {
        int col = i % 5;
        int row = i / 5;
        int x   = PP_GRID_X0 + col * PP_GRID_DX;
        int y   = PP_GRID_Y0 + row * PP_GRID_DY;
        char num[2];

        num[0] = (char) ('0' + layout[i]);
        num[1] = '\0';

        if (prata) {
            ppDrawPrataPanel(chain, x - 19, y - 19, 38, 38, false, sk);
            pu20DrawFont(chain, 1, x - pu20FontWidth(1, num) / 2, y - 9, num, sk->ink);
        } else {
            pu20DrawSphereClut(chain, x, y, PP_GRID_R, keyClut[i]);
            ppDrawDigits(chain, x, y - 9, num);
        }
    }

    /* Show subtle status indicators for tracks >20 present on disc (up to 99). */
    for (int i = 0; i < 10; i++) {
        int track = 21 + i;
        int x = PP_GRID_X0 + (i % 5) * PP_GRID_DX;
        int y = 230 + (i / 5) * 48;

        if (track > (int) s_pp.lastTrack) break;
        if (prata) {
            ppSolid(chain, x - 5, y - 5, 10, 10, sk->accent);
        } else {
            pu20DrawSphereClut(chain, x, y, 6, ppTrackClut(track));
        }
    }

    /* Active >20 badge */
    if (prata) {
        ppDrawPrataPanel(chain, 570, 312, 48, 40, true, sk);
        ppCenteredFont(chain, 1, 594, 323, ">20");
    } else {
        pu20DrawSphereClut(chain, 594, 332, 24, PU20_CLUT_PURPLE);
        ppCenteredFont(chain, 1, 594, 323, ">20");
    }

    (void) font;
}

static void ppDrawMenu(DMAChain *chain, const TextureInfo *font) {
    (void) font;
    const struct {
        int x, y, w, h;
        const char *label;
    } menu[PP_MENU_COUNT] = {
        { 105, 330, 102, 32, ppText(PP_TXT_RESUME) },
        { 221, 330, 102, 32, ppText(PP_TXT_SHUFFLE) },
        { 337, 330, 102, 32, ppText(PP_TXT_PROGRAM) },
        { 105, 370, 102, 32, ppText(PP_TXT_REPEAT)   },
        { 221, 370, 102, 32, ppText(PP_TXT_TIME)     },
        {   0,   0,  0,  0, NULL        }
    };
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata = ppSkinIsPrata();

    for (int i = 0; i < PP_MENU_COUNT; i++) {
        bool active  = false;

        if (i == PP_MENU_SHUFFLE) active = s_pp.shuffle;
        if (i == PP_MENU_PROGRAM) active = s_pp.program;
        if (i == PP_MENU_REPEAT)  active = (s_pp.repeatMode != PP_REPEAT_OFF);

        if (i == PP_MENU_EXIT) {
            if (prata) {
                ppDrawPrataPanel(chain, 396, 388, 168, 42, true, sk);
            } else {
                pu20DrawSplat(chain, 480, 410, 214, 58, 0);
            }
            pu20DrawFont(chain, 1, 480 - pu20FontWidth(1, ppText(PP_TXT_EXIT)) / 2, 401,
                         ppText(PP_TXT_EXIT), ppWhite);
            continue;
        }

        {
            Pu20Rgb txtCol = (prata && !active) ? sk->ink : ppWhite;
            if (s_pp.menuClickTimer > 0 && s_pp.menuClickIdx == i) {
                int factor = 255 - ((int) s_pp.menuClickTimer * 255) / 10;
                txtCol.r = (uint8_t) (((int) txtCol.r * factor) / 255);
                txtCol.g = (uint8_t) (((int) txtCol.g * factor) / 255);
                txtCol.b = (uint8_t) (((int) txtCol.b * factor) / 255);
            }
            if (prata) {
                /* Mesmo retangulo nos 5 botoes: o estado ativo nao muda
                 * o tamanho/cor nesta fileira (antes REPETIR parecia
                 * maior por estar ativo). */
                ppDrawPrataPanel(chain, menu[i].x, menu[i].y, menu[i].w, menu[i].h,
                                 false, sk);
            } else {
                pu20DrawShellButton(chain, menu[i].x, menu[i].y, menu[i].w, menu[i].h,
                                    false);
            }
            /* Texto centralizado H+V no botao (glifo 13 px em 26 px). */
            pu20DrawFont(chain, 0,
                         menu[i].x + (menu[i].w - pu20FontWidth(0, menu[i].label)) / 2,
                         menu[i].y + (menu[i].h - 13) / 2, menu[i].label, txtCol);
        }
    }
}

static void ppGetCursorPos(int *outX, int *outY, bool *outVisible) {
    static const struct { int x, y, w; } kMenuPos[PP_MENU_COUNT] = {
        { 105, 330, 102 }, { 221, 330, 102 }, { 337, 330, 102 },
        { 105, 370, 102 }, { 221, 370, 102 }, { 479, 396,  0 }
    };
    *outVisible = false;
    if (s_pp.exitFade > 0) return;

    if (s_pp.focus == PP_FOCUS_GRID && !s_pp.keypad && s_pp.catalogCount > 0) {
        int row = (int) s_pp.listCursor - (int) s_pp.listScroll;
        if (row < 0) row = 0;
        if (row >= PP_LIST_VISIBLE) row = PP_LIST_VISIBLE - 1;
        *outX = 386;
        *outY = 106 + row * 28 + 15;
        *outVisible = true;
    } else if (s_pp.focus == PP_FOCUS_KEYPAD) {
        int col = s_pp.keypadIndex % 5;
        int row = s_pp.keypadIndex / 5;
        *outX = PP_GRID_X0 + col * PP_GRID_DX + 4;
        *outY = PP_GRID_Y0 + row * PP_GRID_DY + 6;
        *outVisible = true;
    } else if (s_pp.focus == PP_FOCUS_TRANSPORT) {
        int idx = s_pp.transportIndex % PP_TRANSPORT_COUNT;
        *outX = PP_TRANSPORT_X + 6;
        *outY = kTransportY[idx] + 4;
        *outVisible = true;
    } else if (s_pp.focus == PP_FOCUS_MENU) {
        int idx = s_pp.menuIndex % PP_MENU_COUNT;
        if (idx == PP_MENU_EXIT) {
            *outX = 484;
            *outY = 412;
        } else {
            *outX = kMenuPos[idx].x + kMenuPos[idx].w / 2 + 5;
            *outY = kMenuPos[idx].y + 20;
        }
        *outVisible = true;
    }
}

static void ppFormatSpecs(const PpTrackMeta *m, char *out, size_t size) {
    const char *fmt = ppFormatTag(m->format);
    char kbps[8] = {0};
    int k = (int) m->bitrateKbps;
    int pos = 0;
    size_t i = 0;

    if (size < 24) return;
    while (fmt[i] && pos < 6) out[pos++] = fmt[i++];
    out[pos++] = ' ';

    if (k >= 1000) {
        kbps[0] = (char) ('0' + (k / 1000) % 10);
        kbps[1] = (char) ('0' + (k / 100) % 10);
        kbps[2] = (char) ('0' + (k / 10) % 10);
        kbps[3] = (char) ('0' + k % 10);
        kbps[4] = 'K';
        kbps[5] = '\0';
    } else {
        kbps[0] = (char) ('0' + (k / 100) % 10);
        kbps[1] = (char) ('0' + (k / 10) % 10);
        kbps[2] = (char) ('0' + k % 10);
        kbps[3] = 'K';
        kbps[4] = '\0';
    }
    for (i = 0; kbps[i] && pos + 1 < (int) size; i++) out[pos++] = kbps[i];

    {
        const char *sr;
        switch (m->sampleRateHz) {
            case 48000: sr = "  48.0KHZ"; break;
            case 37800: sr = "  37.8KHZ"; break;
            case 32000: sr = "  32.0KHZ"; break;
            case 24000: sr = "  24.0KHZ"; break;
            case 22050: sr = "  22.0KHZ"; break;
            case 16000: sr = "  16.0KHZ"; break;
            default:    sr = "  44.1KHZ"; break;
        }
        for (i = 0; sr[i] && pos + 1 < (int) size; i++) out[pos++] = sr[i];
    }
    out[pos] = '\0';
}

static void ppDrawMarqueeText(DMAChain *chain, int x, int y, int maxX,
                              const char *text, Pu20Rgb color) {
    int availW = maxX - x;
    int fullW  = pu20FontWidth(0, text);

    if (fullW <= availW || availW <= 8) {
        pu20DrawFontClippedClean(chain, 0, x, y, maxX, text, color);
        return;
    }

    int len = (int) strlen(text);
    int maxOffset = 0;
    while (maxOffset < len - 1 && pu20FontWidth(0, text + maxOffset) > availW) {
        maxOffset++;
    }
    if (maxOffset <= 0) {
        pu20DrawFontClippedClean(chain, 0, x, y, maxX, text, color);
        return;
    }

    /* Smooth horizontal scroll: pause at start -> scroll -> pause at end -> wrap */
    uint32_t pauseStart = 5u;
    uint32_t pauseEnd   = 4u;
    uint32_t cycle      = pauseStart + (uint32_t) maxOffset + pauseEnd;
    uint32_t step       = (s_pp.frame / 14u) % cycle;
    int offset = 0;
    if (step <= pauseStart) {
        offset = 0;
    } else if (step < pauseStart + (uint32_t) maxOffset) {
        offset = (int) (step - pauseStart);
    } else {
        offset = maxOffset;
    }
    pu20DrawFontClippedClean(chain, 0, x, y, maxX, text + offset, color);
}

static void ppDrawAlbumArtQuad(DMAChain *chain, int x, int y, int size) {
    /* Solid black backing + crisp PU-20 indigo or Studio Prata frame */
    Pu20Rgb frm = ppSkinIsPrata() ? ppSkinCurrent()->edgeLo
                                  : (Pu20Rgb){ 108, 120, 210 };
    ppSolid(chain, x - 1, y - 1, size + 2, size + 2, frm);
    ppSolid(chain, x, y, size, size, (Pu20Rgb){ 0, 0, 0 });

    uint32_t *p = allocatePacket(chain, 9);
    uint8_t u0 = s_artTex.u;
    uint8_t v0 = s_artTex.v;
    uint8_t u1 = (uint8_t) (u0 + 127u);
    uint8_t v1 = (uint8_t) (v0 + 127u);

    p[0] = gp0_quad(true, false);
    p[1] = gp0_xy(x, y);
    p[2] = gp0_uv(u0, v0, s_artTex.clut);
    p[3] = gp0_xy(x + size, y);
    p[4] = gp0_uv(u1, v0, s_artTex.page);
    p[5] = gp0_xy(x, y + size);
    p[6] = gp0_uv(u0, v1, 0);
    p[7] = gp0_xy(x + size, y + size);
    p[8] = gp0_uv(u1, v1, 0);
}

static void ppFormatUint(char *out, uint32_t v) {
    char tmp[12];
    int n = 0;
    if (v == 0u) {
        out[0] = '0';
        out[1] = '\0';
        return;
    }
    while (v > 0u && n < 10) {
        tmp[n++] = (char) ('0' + (v % 10u));
        v /= 10u;
    }
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = '\0';
}

static void ppDrawContinuePanel(DMAChain *chain, const TextureInfo *font) {
    (void) font;
    /* Authentic PU-20 info frame: crisp 2px border at (109, 159, 242, 130).
     * Hosts SD Music, Game Video MDEC PiP, or SD Media Browser. */
    const PpSkinPalette *sk = ppSkinCurrent();
    bool prata       = ppSkinIsPrata();
    Pu20Rgb border   = prata ? sk->edgeLo : (Pu20Rgb){ 65, 65, 139 };
    Pu20Rgb colPath  = prata ? sk->inkDim : (Pu20Rgb){ 184, 196, 255 };
    Pu20Rgb colArt   = prata ? sk->ink    : (Pu20Rgb){ 156, 232, 255 };
    Pu20Rgb colAlb   = prata ? sk->inkDim : (Pu20Rgb){ 196, 200, 244 };
    Pu20Rgb colSpec  = prata ? sk->ink    : (Pu20Rgb){ 255, 220,  96 };
    Pu20Rgb txtMain  = prata ? sk->ink    : ppWhite;
    const char *modeLabel = ppText(PP_TXT_RESUME);
    bool hasArt = false;

    /* Mode 0: Unmount image confirmation dialog (triggered by TRIANGLE in Video mode) */
    if (s_pp.unmountConfirm) {
        Pu20Rgb hdrCol = prata ? sk->ink : (Pu20Rgb){ 255, 220, 96 };
        if (prata) {
            ppDrawPrataPanel(chain, 109, 159, 242, 130, false, sk);
        } else {
            ppSolid(chain, 109, 159, 242, 2, hdrCol);
            ppSolid(chain, 109, 287, 242, 2, hdrCol);
            ppSolid(chain, 109, 159, 2, 130, hdrCol);
            ppSolid(chain, 349, 159, 2, 130, hdrCol);
            ppSolid(chain, 111, 161, 238, 126, (Pu20Rgb){ 14, 18, 62 });
        }

        pu20DrawFontClippedClean(chain, 0, 118, 166, 342, ppText(PP_TXT_UNMOUNT), hdrCol);
        ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);
        pu20DrawFontClippedClean(chain, 0, 118, 188, 344, ppText(PP_TXT_ASK), txtMain);
        pu20DrawFontClippedClean(chain, 0, 118, 204, 344, ppText(PP_TXT_CONFIRM), txtMain);

        const char *imgName = s_gameTitle[0] ? s_gameTitle : ppText(PP_TXT_CURRENT);
        ppDrawMarqueeText(chain, 118, 224, 344, imgName, colArt);

        /* Two crisp buttons: [ NAO ] (default) and [ SIM ] */
        for (int b = 0; b < 2; b++) {
            int bx = (b == 0) ? 124 : 242;
            int by = 252;
            int bw = 94;
            int bh = 24;
            bool sel = (s_pp.unmountChoice == (uint8_t) b);
            const char *lbl = (b == 0) ? ppText(PP_TXT_NO) : ppText(PP_TXT_YES);
            if (prata) {
                ppDrawPrataPanel(chain, bx, by, bw, bh, sel, sk);
                pu20DrawFontClean(chain, 0, bx + (bw - pu20FontWidth(0, lbl)) / 2,
                                  by + 6, lbl, sel ? ppWhite : sk->ink);
            } else {
                Pu20Rgb bg  = sel ? (Pu20Rgb){ 76, 98, 214 } : (Pu20Rgb){ 22, 28, 78 };
                Pu20Rgb brd = sel ? hdrCol : border;
                ppSolid(chain, bx, by, bw, bh, bg);
                ppSolid(chain, bx, by, bw, 1, brd);
                ppSolid(chain, bx, by + bh - 1, bw, 1, brd);
                ppSolid(chain, bx, by, 1, bh, brd);
                ppSolid(chain, bx + bw - 1, by, 1, bh, brd);
                pu20DrawFontClean(chain, 0, bx + (bw - pu20FontWidth(0, lbl)) / 2,
                                  by + 6, lbl, sel ? ppWhite : colAlb);
            }
        }
        return;
    }

    /* Always draw outer 2px frame */
    ppSolid(chain, 109, 159, 242, 2, prata ? sk->edgeHi : border);
    ppSolid(chain, 109, 287, 242, 2, border);
    ppSolid(chain, 109, 159, 2, 130, prata ? sk->edgeHi : border);
    ppSolid(chain, 349, 159, 2, 130, border);

    /* Mode 1: Live Game Video PiP — leave interior (111,161,238,126) untouched
     * when video is actively playing/paused so MDEC frames render cleanly inside! */
    if (s_pp.videoMode && ppMdecIsPlaying()) {
        if (s_vis.bgDirty || s_vis.unmountConfirm) {
            ppSolid(chain, 111, 161, 238, 126, (Pu20Rgb){ 0, 0, 0 });
        }
        return;
    }

    if (prata) {
        pu20DrawGradientQuad(chain, 111, 161, 349, 287,
                             sk->panelTop, sk->panelTop, sk->panelBot, sk->panelBot, false);
    } else {
        ppSolid(chain, 111, 161, 238, 126, (Pu20Rgb){ 10, 14, 52 });
    }

    /* Mode 2: SD Game / Media Browser (opened via TRIANGLE) */
    if (s_pp.browserMode) {
        if (s_browserNoSd) {
            pu20DrawFontClippedClean(chain, 0, 118, 166, 342, ppText(PP_TXT_SELECT), colSpec);
            ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);
            pu20DrawFontClippedClean(chain, 0, 118, 190, 344, ppText(PP_TXT_NOSD), txtMain);
            pu20DrawFontClippedClean(chain, 0, 118, 208, 344, ppText(PP_TXT_INSERT), colArt);
            pu20DrawFontClippedClean(chain, 0, 118, 226, 344, ppText(PP_TXT_CLOSE), colAlb);
            return;
        }
        pu20DrawFontClippedClean(chain, 0, 118, 166, 342,
                                 s_browserDepth ? ppText(PP_TXT_FOLDER) : ppText(PP_TXT_SELECT),
                                 colSpec);
        ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);
        pu20DrawFontClippedClean(chain, 0, 118, 190, 344, ppText(PP_TXT_CHOOSE), txtMain);
        pu20DrawFontClippedClean(chain, 0, 118, 208, 344, ppText(PP_TXT_WATCH), colArt);
        pu20DrawFontClippedClean(chain, 0, 118, 226, 344, ppText(PP_TXT_MUSIC), colAlb);
        pu20DrawFontClippedClean(chain, 0, 118, 248, 344, ppText(PP_TXT_OPEN), colSpec);
        pu20DrawFontClippedClean(chain, 0, 118, 266, 344, ppText(PP_TXT_PAGE), colPath);
        return;
    }

    /* Mode 3: Game Video mode (stopped / browsing video list) */
    if (s_pp.videoMode) {
        const char *hdr = s_gameTitle[0] ? s_gameTitle : ppText(PP_TXT_VIDEO);
        ppDrawMarqueeText(chain, 118, 166, 286, hdr, colPath);
        if (s_videoCount > 0) {
            int inspectIdx = (int) s_pp.listCursor;
            if (inspectIdx < 0 || inspectIdx >= s_videoCount) inspectIdx = 0;
            char cnt[8];
            ppFormatDec2(cnt, inspectIdx + 1);
            cnt[2] = '/';
            ppFormatDec2(cnt + 3, s_videoCount);
            pu20DrawFontClean(chain, 0, 342 - pu20FontWidth(0, cnt), 166, cnt, colPath);
            ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);

            const PpVideoEntry *v = &s_videos[inspectIdx];
            char line2[40], line3[40], line4[40], wStr[8], hStr[8], fStr[10], extTag[6];
            ppFormatUint(wStr, v->width);
            ppFormatUint(hStr, v->height);
            ppFormatUint(fStr, v->totalFrames);
            ppExtractExtTag(extTag, sizeof(extTag), v->name, "STR");

            /* Line 1: filename */
            ppDrawMarqueeText(chain, 118, 192, 344, v->name, txtMain);

            /* Line 2: folder + resolution */
            line2[0] = '\0';
            strncat(line2, v->dir, 14);
            strcat(line2, "  ");
            strcat(line2, wStr);
            strcat(line2, "X");
            strcat(line2, hStr);
            pu20DrawFontClippedClean(chain, 0, 118, 214, 344, line2, colArt);

            /* Line 3: exact 2x CD-ROM duration (HH:MM:SS) + frame count */
            {
                uint32_t durSec = (v->sectors + 75u) / 150u;
                char durStr[10];
                ppFormatHms(durStr, durSec);
                line3[0] = '\0';
                strcat(line3, durStr);
                strcat(line3, "  ");
                strcat(line3, fStr);
                strcat(line3, " FRM");
            }
            pu20DrawFontClippedClean(chain, 0, 118, 236, 344, line3, colAlb);

            /* Line 4: container & MDEC bitstream version */
            line4[0] = '\0';
            strcat(line4, extTag);
            strcat(line4, "  MDEC  BS V");
            {
                char vb[2] = { (char) ('0' + (v->bsVersion % 10u)), '\0' };
                strcat(line4, vb);
            }
            pu20DrawFontClippedClean(chain, 0, 118, 258, 344, line4, colSpec);
        } else {
            ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);
            pu20DrawFontClippedClean(chain, 0, 118, 200, 344, ppText(PP_TXT_NOVIDEO), txtMain);
            pu20DrawFontClippedClean(chain, 0, 118, 222, 344, ppText(PP_TXT_ONDISC), colArt);
        }
        return;
    }

    /* Mode 4: SD Music / CD-DA (original PU-20 info panel) */
    /* Top header row: SD:/PICOPLAYER/ + [cur/total] */
    pu20DrawFontClippedClean(chain, 0, 118, 166, 282, "SD:/PICOPLAYER/", colPath);
    if (s_pp.catalogCount > 0) {
        /* Always display the currently playing/loaded track (never change when moving the list cursor). */
        int inspectIdx = ppCatalogIndexForTrack(s_pp.curTrack);
        char cnt[8];
        if (inspectIdx < 0 || inspectIdx >= (int) s_pp.catalogCount) inspectIdx = 0;
        ppFormatDec2(cnt, inspectIdx + 1);
        cnt[2] = '/';
        ppFormatDec2(cnt + 3, (int) s_pp.catalogCount);
        pu20DrawFontClean(chain, 0, 342 - pu20FontWidth(0, cnt), 166, cnt, colPath);

        ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);

        ppEnsureArtUploaded(inspectIdx);
        hasArt = (s_uploadedArtSlot >= 0);

        /* ID3 / RIFF tags of the currently playing track */
        {
            const PpTrackMeta *m = &s_catalog[inspectIdx];
            char specs[28];
            int textX = hasArt ? 217 : 118;
            int textMaxX = 345;

            if (hasArt) {
                /* 96x96 = exact 3:4 scale of 128x128 for minimal nearest-neighbor aliasing */
                ppDrawAlbumArtQuad(chain, 115, 186, 96);
            }

            ppDrawMarqueeText(chain, textX, hasArt ? 188 : 187, textMaxX, m->title, txtMain);
            ppDrawMarqueeText(chain, textX, hasArt ? 206 : 205, textMaxX, m->artist, colArt);
            ppDrawMarqueeText(chain, textX, hasArt ? 224 : 223, textMaxX, m->album, colAlb);

            ppFormatSpecs(m, specs, sizeof(specs));
            ppDrawMarqueeText(chain, textX, hasArt ? 244 : 242, textMaxX, specs, colSpec);
        }
    } else {
        ppSolid(chain, 115, 181, 230, prata ? 2 : 1, border);
        pu20DrawFontClippedClean(chain, 0, 118, 196, 342, ppText(PP_TXT_NOFILES), txtMain);
        pu20DrawFontClippedClean(chain, 0, 118, 216, 342, "MP3 / WAV / FLAC / OGG", colArt);
        pu20DrawFontClippedClean(chain, 0, 118, 234, 342, ppText(PP_TXT_INFOLDER), colAlb);
    }

    if (s_pp.keypad)       modeLabel = ppText(PP_TXT_KEYPAD);
    else if (s_pp.program) modeLabel = ppText(PP_TXT_PROGRAM);
    else if (s_pp.shuffle) modeLabel = ppText(PP_TXT_SHUFFLE);

    if (hasArt) {
        const char *rightTag = NULL;
        if (s_pp.repeatMode != PP_REPEAT_OFF) {
            rightTag = (s_pp.repeatMode == PP_REPEAT_ONE) ? "REP 1" : ppText(PP_TXT_REPALL);
        } else if (s_pp.timeMode != 0) {
            rightTag = (s_pp.timeMode == 1) ? ppText(PP_TXT_TRACKLEFT) : ppText(PP_TXT_DISCLEFT);
        }
        if (rightTag) {
            ppDrawMarqueeText(chain, 217, 264, 345, rightTag, colSpec);
        } else {
            ppDrawMarqueeText(chain, 217, 264, 345, modeLabel, txtMain);
        }
    } else {
        pu20DrawFontClean(chain, 0, 118, 268, modeLabel, txtMain);

        if (s_pp.repeatMode != PP_REPEAT_OFF) {
            const char *rep = (s_pp.repeatMode == PP_REPEAT_ONE)
                                  ? "REP 1" : ppText(PP_TXT_REPALL);
            pu20DrawFontClean(chain, 0, 342 - pu20FontWidth(0, rep), 268, rep, colSpec);
        } else if (s_pp.timeMode != 0) {
            const char *tm = (s_pp.timeMode == 1) ? ppText(PP_TXT_TRACKLEFT) : ppText(PP_TXT_DISCLEFT);
            pu20DrawFontClean(chain, 0, 342 - pu20FontWidth(0, tm), 268, tm, colSpec);
        }
    }
}

static void ppDrawPlayer(DMAChain *chain, const TextureInfo *font) {
    uint32_t curDispSec  = ppDisplayFrames() / PP_CD_FRAMES_PER_SEC;
    uint32_t curMarquee  = s_pp.frame / 14u;
    bool     hasToast    = (s_pp.toastTimer > 0);
    int      curX = 0, curY = 0;
    bool     curVis = false;

    ppGetCursorPos(&curX, &curY, &curVis);

    /* ONLY redraw the full concentric-rings background on initial entry, return
     * from SoundScope, or switching to/from Keypad — NEVER on cursor movement,
     * track switching, play/pause/stop, or exiting! */
    bool needFull = s_vis.bgDirty || (s_pp.keypad != s_vis.keypad);

    if (needFull) {
        const PpSkinPalette *sk = ppSkinCurrent();
        bool prata = ppSkinIsPrata();
        int titleWidth;
        int titleX;

        if (prata) {
            /* Fundo bloqueado da PM-41 (PSone): quadrados de 40 px (mesma
             * proporcao dos tiles de 20 px do PicoMenu a 320) com bisel
             * (claro no sup-esq -> escuro no inf-dir), gradiente horizontal
             * escuro na esquerda ate claro na direita e junta de 2 px. */
            {
                const Pu20Rgb grout = { 74, 76, 72 };
                int tx, ty;
                for (ty = 0; ty < 480; ty += 40) {
                    for (tx = 0; tx < 640; tx += 40) {
                        int col = tx / 40;
                        Pu20Rgb base, hi, lo;
                        base.r = (uint8_t) (104 + (74 * col) / 15);
                        base.g = (uint8_t) (106 + (74 * col) / 15);
                        base.b = (uint8_t) (102 + (72 * col) / 15);
                        hi.r = (uint8_t) (((int) base.r * 118) / 100);
                        hi.g = (uint8_t) (((int) base.g * 118) / 100);
                        hi.b = (uint8_t) (((int) base.b * 118) / 100);
                        lo.r = (uint8_t) (((int) base.r * 78) / 100);
                        lo.g = (uint8_t) (((int) base.g * 78) / 100);
                        lo.b = (uint8_t) (((int) base.b * 78) / 100);
                        ppSolid(chain, tx, ty, 40, 40, base);
                        ppSolid(chain, tx, ty, 40, 2, hi);
                        ppSolid(chain, tx, ty, 2, 40, hi);
                        ppSolid(chain, tx, ty + 38, 40, 2, lo);
                        ppSolid(chain, tx + 38, ty, 2, 40, lo);
                    }
                }
                for (ty = 40; ty < 480; ty += 40) {
                    ppSolid(chain, 0, ty, 640, 2, grout);
                }
                for (tx = 40; tx < 640; tx += 40) {
                    ppSolid(chain, tx, 0, 2, 480, grout);
                }
            }
        } else {
            pu20DrawShellBackground(chain, 640, 480, s_pp.frame);
        }

        /* Snapshot clean background slices into free VRAM (x=960..1023 & y=480..510)
         * so transport buttons, minus sign, hints/toast area and cursor restore in 5 us! */
        ppVramBlit(chain, 26, 36, 960, 36, 64, 408);
        ppVramBlit(chain, 168, 86, 960, 448, 32, 20);
        ppVramBlit(chain, 108, 290, 0, 480, 246, 31);
        /* Faixa do VU limpa (sem segmentos/rotulos) p/ esconder no video:
         * faixa livre y480..511 a partir de x246 (logo apos o snapshot do
         * toast, que ocupa x0..245). */
        ppVramBlit(chain, 92, 405, 246, 480, 260, 32);

        if (prata) {
            ppDrawPrataPanel(chain, PP_PANEL_TITLE_X, PP_PANEL_TITLE_Y,
                             PP_PANEL_TITLE_W, PP_PANEL_TITLE_H, false, sk);
        } else {
            pu20DrawTitlePanelRect(chain, PP_PANEL_TITLE_X, PP_PANEL_TITLE_Y,
                                   PP_PANEL_TITLE_W, PP_PANEL_TITLE_H);
        }
        titleWidth = pu20FontWidth(1, "PICOPLAYER");
        /* +2/+1 medidos nas capturas: o FontWidth conta o avanco final
         * do ultimo glifo e o texto media deslocado p/ esquerda
         * (margens 24x28 janela, 37x44 fullscreen) e 1 px p/ cima. */
        titleX     = PP_PANEL_TITLE_X + (PP_PANEL_TITLE_W - titleWidth) / 2 + 2;
        pu20DrawFont(chain, 1, titleX, PP_PANEL_TITLE_Y + 16, "PICOPLAYER",
                     prata ? sk->ink : ppWhite);

        ppDrawDisplay(chain, font);
        ppDrawProgressBar(chain);
        ppDrawTransportRow(chain);
        ppDrawContinuePanel(chain, font);
        ppDrawVuHorizontal(chain);

        if (s_pp.keypad) {
            ppDrawKeypad(chain, font);
        } else {
            ppDrawGrid(chain, font);
        }

        ppDrawMenu(chain, font);

        if (hasToast) {
            if (prata) {
                ppDrawPrataPanel(chain, 122, 297, 216, 24, false, sk);
            } else {
                ppSolid(chain, 122, 297, 216, 24, (Pu20Rgb){ 18, 22, 62 });
                ppSolid(chain, 122, 297, 216, 1,  (Pu20Rgb){ 96, 108, 216 });
                ppSolid(chain, 122, 320, 216, 1,  (Pu20Rgb){ 96, 108, 216 });
                ppSolid(chain, 122, 297, 1,   24, (Pu20Rgb){ 96, 108, 216 });
                ppSolid(chain, 337, 297, 1,   24, (Pu20Rgb){ 96, 108, 216 });
            }
            pu20DrawFontClean(chain, 0, 230 - pu20FontWidth(0, s_pp.toast) / 2, 304,
                              s_pp.toast, prata ? sk->ink : ppWhite);
        }
        /* Sem toast: dicas (MUDAR FONTE sempre visivel). */
        if (!hasToast) ppDrawVideoHintsBar(chain, font);

        s_vis.cursorSaved = false;
        if (curVis) {
            int sx = (curX > 4) ? (curX - 4) : 0;
            int sy = (curY > 4) ? (curY - 4) : 0;
            ppVramBlit(chain, sx, sy, 960, 0, 36, 36);
            s_vis.cursorSaveX = (int16_t) sx;
            s_vis.cursorSaveY = (int16_t) sy;
            s_vis.cursorSaved = true;
            ppDrawCursor(chain, curX, curY);
        }
        s_vis.bgDirty = false;
    } else {
        /* 100% localized hardware-blit dirty updates (< 0.4 ms, inside VBlank!):
         * ZERO background wipes, ZERO 480i flicker even while moving cursor or
         * switching tracks! */
        bool needDisp  = (curDispSec != s_vis.dispSec ||
                          s_pp.curTrack != s_vis.curTrack ||
                          s_pp.timeMode != s_vis.timeMode ||
                          s_pp.entry != s_vis.entry ||
                          s_pp.entryCount != s_vis.entryCount);
        bool needTrans = (s_pp.playing != s_vis.playing ||
                          s_pp.paused != s_vis.paused);
        /* Menu redesenhado quando o estado dele muda; dentro do bloco ele
         * e desenhado sempre, antes do save do cursor. Forcar todo frame
         * fazia restore/save/draw do cursor todo frame -> flicker do
         * ponteiro no 480i (nos videos nao flicka: videoLive pula o bloco). */
        bool needMenu  = (s_pp.shuffle != s_vis.shuffle ||
                          s_pp.program != s_vis.program ||
                          s_pp.repeatMode != s_vis.repeatMode ||
                          s_pp.menuClickTimer != s_vis.menuClickTimer);
        bool videoLive = (s_pp.videoMode && ppMdecIsPlaying() && !s_pp.unmountConfirm);
        bool needInfo  = (s_pp.unmountConfirm != s_vis.unmountConfirm ||
                          (s_pp.unmountConfirm &&
                           (s_pp.unmountChoice != s_vis.unmountChoice ||
                            curMarquee != s_vis.marqueeStep)) ||
                          (!videoLive &&
                           (s_pp.curTrack != s_vis.curTrack ||
                            s_pp.playing != s_vis.playing ||
                            s_pp.repeatMode != s_vis.repeatMode ||
                            s_pp.timeMode != s_vis.timeMode ||
                            s_pp.shuffle != s_vis.shuffle ||
                            s_pp.program != s_vis.program ||
                            (s_pp.videoMode && s_pp.listCursor != s_vis.listCursor) ||
                            (s_pp.catalogCount > 0 && !s_pp.browserMode && curMarquee != s_vis.marqueeStep))));
        bool listNeedsMarquee = false;
        if (s_pp.focus == PP_FOCUS_GRID && s_pp.catalogCount > 0 &&
            (int) s_pp.listCursor < (int) s_pp.catalogCount &&
            curMarquee != s_vis.marqueeStep) {
            const char *t = s_catalog[s_pp.listCursor].title;
            int availW = s_pp.videoMode ? (504 - 398) : (576 - 398);
            if ((int) strlen(t) > 12 && pu20FontWidth(0, t) > availW) {
                listNeedsMarquee = true;
            }
        }
        bool needList  = (!s_pp.keypad &&
                          (s_pp.listCursor != s_vis.listCursor ||
                           s_pp.listScroll != s_vis.listScroll ||
                           s_pp.curTrack != s_vis.curTrack ||
                           s_pp.playing != s_vis.playing ||
                           s_pp.paused != s_vis.paused ||
                           s_pp.program != s_vis.program ||
                           s_pp.trackClickTimer != s_vis.trackClickTimer ||
                           listNeedsMarquee));
        /* So o passo do marquee mudou: redesenha apenas a fileira focada
         * (cadeia curta p/ caber no VBlank — era o flicker do ponteiro
         * nas faixas de titulo longo, que rolam o marquee). */
        bool marqueeOnly = listNeedsMarquee &&
                           s_pp.listCursor == s_vis.listCursor &&
                           s_pp.listScroll == s_vis.listScroll &&
                           s_pp.curTrack == s_vis.curTrack &&
                           s_pp.playing == s_vis.playing &&
                           s_pp.paused == s_vis.paused &&
                           s_pp.program == s_vis.program &&
                           s_pp.trackClickTimer == s_vis.trackClickTimer;
        bool needToast = (hasToast != s_vis.hadToast) ||
                         (hasToast && s_pp.toastGen != s_vis.toastGen) ||
                         (!s_pp.videoMode && !s_pp.browserMode && (s_pp.playing != s_vis.playing));
        bool needCur   = (s_pp.focus != s_vis.focus ||
                          s_pp.listCursor != s_vis.listCursor ||
                          s_pp.listScroll != s_vis.listScroll ||
                          s_pp.menuIndex != s_vis.menuIndex ||
                          s_pp.transportIndex != s_vis.transportIndex ||
                          s_pp.keypadIndex != s_vis.keypadIndex);
        bool needVu    = (s_pp.videoMode != s_vis.videoMode) ||
                         (!s_pp.videoMode &&
                          (s_pp.levelL != s_vis.vuL || s_pp.levelR != s_vis.vuR));
        /* O restore do cursor (bloco 36x36) sobrescreve a coluna VU-R
         * (x363) e a borda esquerda da playlist (x360) com o fundo salvo
         * ANTES do desenho atual — sem isto o VU "apaga" aos poucos ao
         * mover o cursor na grade e nao volta (clipping visto em HW). */
        bool anyChange = needDisp || needTrans || needMenu || needInfo ||
                         needList || needToast || needCur || needVu;
        /* O cursor so e refeito se algo sob ele mudou: mudanca so de VU
         * (todo frame na reproducao) nao redesenha o ponteiro — era o
         * ciclo restore/save/draw por frame que o fazia flickar. */
        bool cursorCycle = needCur || needList || needMenu || needTrans ||
                           needDisp || needInfo ||
                           (needVu && curVis &&
                            curX + 32 > 96 && curX < 352 &&
                            curY + 32 > 406 && curY < 437);

        if (anyChange) {
            /* Restore pixels under old cursor BEFORE updating any widgets */
            if (cursorCycle && s_vis.cursorSaved) {
                ppVramBlit(chain, 960, 0, s_vis.cursorSaveX, s_vis.cursorSaveY, 36, 36);
                s_vis.cursorSaved = false;
            }

            if (needDisp) {
                ppVramBlit(chain, 960, 448, 168, 86, 32, 20);
                ppDrawDisplay(chain, font);
            }
            if (needDisp || needTrans) {
                ppDrawProgressBar(chain);
            }
            if (needTrans) {
                ppVramBlit(chain, 960, 36, 26, 36, 64, 408);
                ppDrawTransportRow(chain);
            }
            if (needInfo)  ppDrawContinuePanel(chain, font);
            if (needVu)    ppDrawVuHorizontal(chain);
            if (needList) {
                if (marqueeOnly) {
                    int mrow = (int) s_pp.listCursor - (int) s_pp.listScroll;
                    if (mrow < 0) mrow = 0;
                    if (mrow >= PP_LIST_VISIBLE) mrow = PP_LIST_VISIBLE - 1;
                    ppDrawGridRow(chain, mrow, true);
                } else {
                    ppDrawGrid(chain, font);
                }
            }
            /* Menu quando o estado dele muda ou o cursor anda, sempre
             * ANTES do save/desenho do cursor (snapshot fresco). */
            if (needMenu || needCur) ppDrawMenu(chain, font);
            /* O toast e desenhado todo frame (fora do bloco anyChange):
             * o gatilho needToast sozinho nao disparava o bloco quando
             * nada mais mudava — toasts de transporte sumiam ao vivo. */

            /* Save fresh background under new cursor & draw cursor on top */
            if (cursorCycle && curVis) {
                int sx = (curX > 4) ? (curX - 4) : 0;
                int sy = (curY > 4) ? (curY - 4) : 0;
                ppVramBlit(chain, sx, sy, 960, 0, 36, 36);
                s_vis.cursorSaveX = (int16_t) sx;
                s_vis.cursorSaveY = (int16_t) sy;
                s_vis.cursorSaved = true;
                ppDrawCursor(chain, curX, curY);
            }
        }
    }

    /* Toast (e hints quando nao ha toast): desenhado todo frame apos o
     * caminho incremental — o gatilho needToast sozinho nao disparava
     * anyChange quando o resto da tela nao mudava (toasts de transporte
     * sumiam). Restore por snapshot como no original: a faixa e limpa
     * (fundo) e o toast/hints sao redesenhados por cima. */
    {
        const PpSkinPalette *sk = ppSkinCurrent();
        bool prata = ppSkinIsPrata();
        ppVramBlit(chain, 0, 480, 108, 290, 246, 31);
        if (hasToast) {
            if (prata) {
                ppDrawPrataPanel(chain, 122, 297, 216, 24, false, sk);
            } else {
                ppSolid(chain, 122, 297, 216, 24, (Pu20Rgb){ 18, 22, 62 });
                ppSolid(chain, 122, 297, 216, 1,  (Pu20Rgb){ 96, 108, 216 });
                ppSolid(chain, 122, 320, 216, 1,  (Pu20Rgb){ 96, 108, 216 });
                ppSolid(chain, 122, 297, 1,   24, (Pu20Rgb){ 96, 108, 216 });
                ppSolid(chain, 337, 297, 1,   24, (Pu20Rgb){ 96, 108, 216 });
            }
            pu20DrawFontClean(chain, 0, 230 - pu20FontWidth(0, s_pp.toast) / 2, 304,
                              s_pp.toast, prata ? sk->ink : ppWhite);
        } else {
            ppDrawVideoHintsBar(chain, font);
        }
    }

    s_vis.dispSec         = curDispSec;
    s_vis.marqueeStep     = curMarquee;
    s_vis.curTrack        = s_pp.curTrack;
    s_vis.timeMode        = s_pp.timeMode;
    s_vis.repeatMode      = s_pp.repeatMode;
    s_vis.focus           = s_pp.focus;
    s_vis.listCursor      = s_pp.listCursor;
    s_vis.listScroll      = s_pp.listScroll;
    s_vis.menuIndex       = s_pp.menuIndex;
    s_vis.transportIndex  = s_pp.transportIndex;
    s_vis.keypadIndex     = s_pp.keypadIndex;
    s_vis.entry           = s_pp.entry;
    s_vis.entryCount      = s_pp.entryCount;
    s_vis.menuClickTimer  = s_pp.menuClickTimer;
    s_vis.trackClickTimer = s_pp.trackClickTimer;
    s_vis.playing         = s_pp.playing;
    s_vis.paused          = s_pp.paused;
    s_vis.shuffle         = s_pp.shuffle;
    s_vis.program         = s_pp.program;
    s_vis.keypad          = s_pp.keypad;
    s_vis.unmountConfirm  = s_pp.unmountConfirm;
    s_vis.unmountChoice   = s_pp.unmountChoice;
    s_vis.hadToast        = hasToast;
    s_vis.toastGen        = s_pp.toastGen;
    s_vis.vuL             = s_pp.levelL;
    s_vis.vuR             = s_pp.levelR;
    s_vis.videoMode       = s_pp.videoMode;

    (void) ppCentered;
    (void) ppGridTrack;
}

/* SoundScope: engine sgfx da BIOS (v41, 2a copia scph7001), 24 padroes.
 * Geometria reimplementada funcao a funcao a partir do listing em
 * tools/psx-bios-decomp-v0.9.2/src/shell/sgfx/v41.s (somente leitura):
 * usuario -> id permutado [0,1,4,9,2,5,3,6,7,8,15,11,10,16,23,13,12,17,18,19,20,14,21,22]
 * -> func_8004xxxx. Coordenadas calculadas em 640x480 e divididas por 2
 * no envio (buffer 320x240). Centro BIOS (320,CY), CY=240 NTSC / 256 PAL.
 * Cores: pal0/pal1 sao os trios do dispatcher (ppScopeColors); pal2/pal3
 * sao interpolacoes aproximadas dos trios seguintes da paleta BIOS. */

#define PP_SCOPE_PATTERNS 24

static uint32_t ppIsqrt64(uint64_t x) {
    uint64_t r = 0;
    uint64_t bit = 1ull << 62;
    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; }
        else { r >>= 1; }
        bit >>= 2;
    }
    return (uint32_t) r;
}

/* Rotaciona o matiz preservando max/min dos canais (equivale ao
 * AE3C += shift do dispatcher + func_80041BC0, sextantes de 43). */
static Pu20Rgb ppHueRotate(Pu20Rgb c, int shift) {
    static const int kStart[6] = { 0, 43, 86, 129, 171, 214 };
    int r = c.r, g = c.g, b = c.b;
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int d, h, sec, w, f;
    Pu20Rgb o;
    shift &= 255;
    if (shift == 0 || mx == mn) return c;
    d = mx - mn;
    if (mx == r && g >= b)      h = (43 * (g - b)) / d;
    else if (mx == r)           h = 214 + (43 * (r - b)) / d;
    else if (mx == g && b >= r) h = 86 + (43 * (b - r)) / d;
    else if (mx == g)           h = 86 - (43 * (r - b)) / d;
    else if (mx == b && r >= g) h = 171 + (43 * (r - g)) / d;
    else                        h = 171 - (43 * (g - r)) / d;
    h = (h + shift) & 255;
    sec = 0;
    while (sec < 5 && h >= kStart[sec + 1]) sec++;
    w = (sec < 5) ? (kStart[sec + 1] - kStart[sec]) : (256 - kStart[5]);
    f = ((h - kStart[sec]) * d) / w;
    switch (sec) {
    case 0:  o.r = (uint8_t) mx;       o.g = (uint8_t) (mn + f); o.b = (uint8_t) mn;       break;
    case 1:  o.r = (uint8_t) (mx - f); o.g = (uint8_t) mx;       o.b = (uint8_t) mn;       break;
    case 2:  o.r = (uint8_t) mn;       o.g = (uint8_t) mx;       o.b = (uint8_t) (mn + f); break;
    case 3:  o.r = (uint8_t) mn;       o.g = (uint8_t) (mx - f); o.b = (uint8_t) mx;       break;
    case 4:  o.r = (uint8_t) (mn + f); o.g = (uint8_t) mn;       o.b = (uint8_t) mx;       break;
    default: o.r = (uint8_t) mx;       o.g = (uint8_t) mn;       o.b = (uint8_t) (mx - f); break;
    }
    return o;
}

/* Paleta exata do dispatcher func_80047D58 / jtbl_80069230 (BIOS v4.x):
 * slots s_pal[0..6] preenchidos por id permutado, com rotacao de matiz
 * (AE3C += level>>8) e passos de arco-iris/dessaturacao reais. */
static Pu20Rgb s_pal[7];
#define s_pal0 (s_pal[0])
#define s_pal1 (s_pal[1])
#define s_pal2 (s_pal[2])
#define s_pal3 (s_pal[3])

static int ppClamp(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static Pu20Rgb ppScopeLerp(Pu20Rgb a, Pu20Rgb b, int t) {
    Pu20Rgb o;
    o.r = (uint8_t) (a.r + (((b.r - a.r) * t) >> 8));
    o.g = (uint8_t) (a.g + (((b.g - a.g) * t) >> 8));
    o.b = (uint8_t) (a.b + (((b.b - a.b) * t) >> 8));
    return o;
}

static Pu20Rgb ppRgbAdd(Pu20Rgb c, int d) {
    Pu20Rgb o;
    o.r = (uint8_t) ppClamp((int) c.r + d, 0, 255);
    o.g = (uint8_t) ppClamp((int) c.g + d, 0, 255);
    o.b = (uint8_t) ppClamp((int) c.b + d, 0, 255);
    return o;
}

static Pu20Rgb ppDesat(Pu20Rgb c, int ds) {
    int mx = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    Pu20Rgb o;
    o.r = (c.r < mx) ? (uint8_t) ppClamp((int) c.r + ds, 0, mx) : c.r;
    o.g = (c.g < mx) ? (uint8_t) ppClamp((int) c.g + ds, 0, mx) : c.g;
    o.b = (c.b < mx) ? (uint8_t) ppClamp((int) c.b + ds, 0, mx) : c.b;
    return o;
}

static void ppScopeBuildPalette(int pattern) {
    static const uint8_t kPerm[24] = {
        0, 1, 4, 9, 2, 5, 3, 6, 7, 8, 15, 11,
        10, 16, 23, 13, 12, 17, 18, 19, 20, 14, 21, 22
    };
    static const Pu20Rgb kA = { 255, 0, 0 },   kB = { 255, 255, 0 };
    static const Pu20Rgb kC = { 255, 128, 0 }, kD = { 255, 192, 0 };
    static const Pu20Rgb kE = { 160, 0, 0 },   kF = { 128, 0, 0 };
    static const Pu20Rgb kG = { 255, 224, 0 };
    int id = kPerm[pattern % PP_SCOPE_PATTERNS];
    int shift = (int) ((s_pp.scopeLevel >> 8) & 0xFF);
    int b;

    for (b = 0; b < 7; b++) {
        s_pal[b] = ppHueRotate(kA, shift);
    }

    switch (id) {
    case 0: case 10: case 11: case 13:
        s_pal[0] = ppHueRotate(kA, shift);
        s_pal[1] = ppHueRotate(kB, shift);
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[1], 128);
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[1], 64);
        break;
    case 1:
        s_pal[0] = ppHueRotate(kA, shift);
        s_pal[2] = ppHueRotate(kC, shift);
        s_pal[1] = s_pal[2];
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[2], 64);
        break;
    case 2: case 3: case 4: case 5: case 6: case 8: case 9:
        s_pal[0] = ppHueRotate(kA, shift);
        s_pal[3] = ppHueRotate(kD, shift);
        s_pal[1] = s_pal[3];
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[3], 128);
        break;
    case 7:
        s_pal[4] = ppHueRotate(kE, shift);
        s_pal[5] = ppHueRotate(kF, shift);
        s_pal[6] = ppHueRotate(kG, shift);
        s_pal[0] = s_pal[4];
        s_pal[1] = s_pal[6];
        s_pal[2] = ppScopeLerp(s_pal[4], s_pal[6], 128);
        s_pal[3] = s_pal[5];
        break;
    case 12: case 14:
        s_pal[0] = ppRgbAdd(ppHueRotate(kA, shift), 20);
        s_pal[1] = ppRgbAdd(ppHueRotate(kB, shift), 20);
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[1], 128);
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[1], 64);
        break;
    case 15:
        s_pal[0] = ppHueRotate(kA, shift);
        s_pal[1] = ppRgbAdd(ppHueRotate(kB, shift), 20);
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[1], 128);
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[1], 64);
        break;
    case 16: case 17:
        for (b = 0; b < 6; b++) {
            s_pal[b] = ppHueRotate(kA, shift + b * 20);
        }
        s_pal[6] = ppHueRotate(kG, shift);
        break;
    case 18:
        for (b = 0; b < 3; b++) {
            s_pal[b] = ppHueRotate(ppDesat(kA, 20), shift + b * 10);
        }
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[2], 128);
        break;
    case 19: case 22:
        s_pal[0] = ppHueRotate(ppDesat(kA, 30), shift);
        s_pal[1] = ppHueRotate(kB, shift);
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[1], 128);
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[1], 64);
        break;
    case 23:
        s_pal[0] = ppHueRotate(ppDesat(kA, 20), shift);
        s_pal[1] = ppHueRotate(kB, shift);
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[1], 128);
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[1], 64);
        break;
    default: /* 20, 21 */
        s_pal[0] = ppHueRotate(kA, shift);
        s_pal[1] = ppHueRotate(kB, shift);
        s_pal[2] = ppScopeLerp(s_pal[0], s_pal[1], 128);
        s_pal[3] = ppScopeLerp(s_pal[0], s_pal[1], 64);
        break;
    }
}

static void ppScopeSetBlend(DMAChain *chain, GP0BlendMode mode) {
    uint32_t *tp = allocatePacket(chain, 1);
    tp[0] = gp0_texpage(gp0_page(0, 0, mode, GP0_COLOR_4BPP), true, true);
}

/* LUT de seno Q12 exata (1 quadrante, 1025 entradas) para angulos 0..4095. */
static const int16_t kSinQ12[1025] = {
       0,    6,   13,   19,   25,   31,   38,   44,   50,   57,   63,   69,   75,   82,   88,   94,
     101,  107,  113,  119,  126,  132,  138,  144,  151,  157,  163,  170,  176,  182,  188,  195,
     201,  207,  214,  220,  226,  232,  239,  245,  251,  257,  264,  270,  276,  283,  289,  295,
     301,  308,  314,  320,  326,  333,  339,  345,  351,  358,  364,  370,  376,  383,  389,  395,
     401,  408,  414,  420,  426,  433,  439,  445,  451,  458,  464,  470,  476,  483,  489,  495,
     501,  508,  514,  520,  526,  533,  539,  545,  551,  557,  564,  570,  576,  582,  589,  595,
     601,  607,  613,  620,  626,  632,  638,  644,  651,  657,  663,  669,  675,  682,  688,  694,
     700,  706,  713,  719,  725,  731,  737,  744,  750,  756,  762,  768,  774,  781,  787,  793,
     799,  805,  811,  818,  824,  830,  836,  842,  848,  854,  861,  867,  873,  879,  885,  891,
     897,  904,  910,  916,  922,  928,  934,  940,  946,  953,  959,  965,  971,  977,  983,  989,
     995, 1001, 1007, 1014, 1020, 1026, 1032, 1038, 1044, 1050, 1056, 1062, 1068, 1074, 1080, 1086,
    1092, 1099, 1105, 1111, 1117, 1123, 1129, 1135, 1141, 1147, 1153, 1159, 1165, 1171, 1177, 1183,
    1189, 1195, 1201, 1207, 1213, 1219, 1225, 1231, 1237, 1243, 1249, 1255, 1261, 1267, 1273, 1279,
    1285, 1291, 1297, 1303, 1309, 1315, 1321, 1327, 1332, 1338, 1344, 1350, 1356, 1362, 1368, 1374,
    1380, 1386, 1392, 1398, 1404, 1409, 1415, 1421, 1427, 1433, 1439, 1445, 1451, 1457, 1462, 1468,
    1474, 1480, 1486, 1492, 1498, 1503, 1509, 1515, 1521, 1527, 1533, 1538, 1544, 1550, 1556, 1562,
    1567, 1573, 1579, 1585, 1591, 1596, 1602, 1608, 1614, 1620, 1625, 1631, 1637, 1643, 1648, 1654,
    1660, 1666, 1671, 1677, 1683, 1689, 1694, 1700, 1706, 1711, 1717, 1723, 1729, 1734, 1740, 1746,
    1751, 1757, 1763, 1768, 1774, 1780, 1785, 1791, 1797, 1802, 1808, 1813, 1819, 1825, 1830, 1836,
    1842, 1847, 1853, 1858, 1864, 1870, 1875, 1881, 1886, 1892, 1898, 1903, 1909, 1914, 1920, 1925,
    1931, 1936, 1942, 1947, 1953, 1958, 1964, 1970, 1975, 1981, 1986, 1992, 1997, 2002, 2008, 2013,
    2019, 2024, 2030, 2035, 2041, 2046, 2052, 2057, 2062, 2068, 2073, 2079, 2084, 2090, 2095, 2100,
    2106, 2111, 2117, 2122, 2127, 2133, 2138, 2143, 2149, 2154, 2159, 2165, 2170, 2175, 2181, 2186,
    2191, 2197, 2202, 2207, 2213, 2218, 2223, 2228, 2234, 2239, 2244, 2249, 2255, 2260, 2265, 2270,
    2276, 2281, 2286, 2291, 2296, 2302, 2307, 2312, 2317, 2322, 2328, 2333, 2338, 2343, 2348, 2353,
    2359, 2364, 2369, 2374, 2379, 2384, 2389, 2394, 2399, 2405, 2410, 2415, 2420, 2425, 2430, 2435,
    2440, 2445, 2450, 2455, 2460, 2465, 2470, 2475, 2480, 2485, 2490, 2495, 2500, 2505, 2510, 2515,
    2520, 2525, 2530, 2535, 2540, 2545, 2550, 2555, 2559, 2564, 2569, 2574, 2579, 2584, 2589, 2594,
    2598, 2603, 2608, 2613, 2618, 2623, 2628, 2632, 2637, 2642, 2647, 2652, 2656, 2661, 2666, 2671,
    2675, 2680, 2685, 2690, 2694, 2699, 2704, 2709, 2713, 2718, 2723, 2727, 2732, 2737, 2741, 2746,
    2751, 2755, 2760, 2765, 2769, 2774, 2779, 2783, 2788, 2792, 2797, 2802, 2806, 2811, 2815, 2820,
    2824, 2829, 2833, 2838, 2843, 2847, 2852, 2856, 2861, 2865, 2870, 2874, 2878, 2883, 2887, 2892,
    2896, 2901, 2905, 2910, 2914, 2918, 2923, 2927, 2932, 2936, 2940, 2945, 2949, 2953, 2958, 2962,
    2967, 2971, 2975, 2979, 2984, 2988, 2992, 2997, 3001, 3005, 3009, 3014, 3018, 3022, 3026, 3031,
    3035, 3039, 3043, 3048, 3052, 3056, 3060, 3064, 3068, 3073, 3077, 3081, 3085, 3089, 3093, 3097,
    3102, 3106, 3110, 3114, 3118, 3122, 3126, 3130, 3134, 3138, 3142, 3146, 3150, 3154, 3158, 3162,
    3166, 3170, 3174, 3178, 3182, 3186, 3190, 3194, 3198, 3202, 3206, 3210, 3214, 3217, 3221, 3225,
    3229, 3233, 3237, 3241, 3244, 3248, 3252, 3256, 3260, 3264, 3267, 3271, 3275, 3279, 3282, 3286,
    3290, 3294, 3297, 3301, 3305, 3309, 3312, 3316, 3320, 3323, 3327, 3331, 3334, 3338, 3342, 3345,
    3349, 3352, 3356, 3360, 3363, 3367, 3370, 3374, 3378, 3381, 3385, 3388, 3392, 3395, 3399, 3402,
    3406, 3409, 3413, 3416, 3420, 3423, 3426, 3430, 3433, 3437, 3440, 3444, 3447, 3450, 3454, 3457,
    3461, 3464, 3467, 3471, 3474, 3477, 3481, 3484, 3487, 3490, 3494, 3497, 3500, 3504, 3507, 3510,
    3513, 3516, 3520, 3523, 3526, 3529, 3532, 3536, 3539, 3542, 3545, 3548, 3551, 3555, 3558, 3561,
    3564, 3567, 3570, 3573, 3576, 3579, 3582, 3585, 3588, 3591, 3594, 3597, 3600, 3603, 3606, 3609,
    3612, 3615, 3618, 3621, 3624, 3627, 3630, 3633, 3636, 3639, 3642, 3644, 3647, 3650, 3653, 3656,
    3659, 3661, 3664, 3667, 3670, 3673, 3675, 3678, 3681, 3684, 3686, 3689, 3692, 3695, 3697, 3700,
    3703, 3705, 3708, 3711, 3713, 3716, 3719, 3721, 3724, 3727, 3729, 3732, 3734, 3737, 3739, 3742,
    3745, 3747, 3750, 3752, 3755, 3757, 3760, 3762, 3765, 3767, 3770, 3772, 3775, 3777, 3779, 3782,
    3784, 3787, 3789, 3791, 3794, 3796, 3798, 3801, 3803, 3805, 3808, 3810, 3812, 3815, 3817, 3819,
    3822, 3824, 3826, 3828, 3831, 3833, 3835, 3837, 3839, 3842, 3844, 3846, 3848, 3850, 3852, 3854,
    3857, 3859, 3861, 3863, 3865, 3867, 3869, 3871, 3873, 3875, 3877, 3879, 3881, 3883, 3885, 3887,
    3889, 3891, 3893, 3895, 3897, 3899, 3901, 3903, 3905, 3907, 3909, 3910, 3912, 3914, 3916, 3918,
    3920, 3921, 3923, 3925, 3927, 3929, 3930, 3932, 3934, 3936, 3937, 3939, 3941, 3943, 3944, 3946,
    3948, 3949, 3951, 3953, 3954, 3956, 3958, 3959, 3961, 3962, 3964, 3965, 3967, 3969, 3970, 3972,
    3973, 3975, 3976, 3978, 3979, 3981, 3982, 3984, 3985, 3987, 3988, 3989, 3991, 3992, 3994, 3995,
    3996, 3998, 3999, 4001, 4002, 4003, 4005, 4006, 4007, 4008, 4010, 4011, 4012, 4014, 4015, 4016,
    4017, 4019, 4020, 4021, 4022, 4023, 4024, 4026, 4027, 4028, 4029, 4030, 4031, 4032, 4034, 4035,
    4036, 4037, 4038, 4039, 4040, 4041, 4042, 4043, 4044, 4045, 4046, 4047, 4048, 4049, 4050, 4051,
    4052, 4053, 4053, 4054, 4055, 4056, 4057, 4058, 4059, 4060, 4060, 4061, 4062, 4063, 4064, 4064,
    4065, 4066, 4067, 4067, 4068, 4069, 4070, 4070, 4071, 4072, 4072, 4073, 4074, 4074, 4075, 4076,
    4076, 4077, 4077, 4078, 4079, 4079, 4080, 4080, 4081, 4081, 4082, 4082, 4083, 4083, 4084, 4084,
    4085, 4085, 4086, 4086, 4087, 4087, 4088, 4088, 4088, 4089, 4089, 4089, 4090, 4090, 4090, 4091,
    4091, 4091, 4092, 4092, 4092, 4092, 4093, 4093, 4093, 4093, 4094, 4094, 4094, 4094, 4094, 4095,
    4095, 4095, 4095, 4095, 4095, 4095, 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096,
    4096,
};

static inline int ppSin4096(int a) {
    int n = a & 4095;
    int q = n & 1023;
    int v = (n & 1024) ? kSinQ12[1024 - q] : kSinQ12[q];
    return (n & 2048) ? -v : v;
}

static inline int ppCos4096(int a) {
    return ppSin4096(a + 1024);
}

static bool ppScopeIsPal(void) {
    return ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL);
}

/* sgfx_start: N = 480 (NTSC) / 512 (PAL); CY = N/2. */
static int ppScopeN(void)  { return ppScopeIsPal() ? 512 : 480; }
static int ppScopeCY(void) { return ppScopeIsPal() ? 256 : 240; }

static Pu20Rgb ppPal(int k) {
    return s_pal[ppClamp(k, 0, 6)];
}

static Pu20Rgb ppPalBand(int b) {
    return s_pal[ppClamp(b, 0, 5)];
}

static Pu20Rgb ppScaleColor(Pu20Rgb c, int num, int den) {
    Pu20Rgb o;
    if (den <= 0) den = 1;
    o.r = (uint8_t) ppClamp((c.r * num) / den, 0, 255);
    o.g = (uint8_t) ppClamp((c.g * num) / den, 0, 255);
    o.b = (uint8_t) ppClamp((c.b * num) / den, 0, 255);
    return o;
}

/* Coordenadas BIOS 640x480i/512i escaladas para buffer disjunto 320x240p/256p. */
static int ppBX(int x) { return ppClamp(x >> 1, -32, 351); }
static int ppBY(int y) { return ppClamp(y >> 1, -32, 287); }

static void ppLineB(DMAChain *chain, int x0, int y0, Pu20Rgb c0,
                    int x1, int y1, Pu20Rgb c1, bool blend) {
    pu20DrawGradientLine(chain, ppBX(x0), ppBY(y0), c0,
                         ppBX(x1), ppBY(y1), c1, blend);
}

static void ppTriB(DMAChain *chain, int x0, int y0, Pu20Rgb c0,
                   int x1, int y1, Pu20Rgb c1,
                   int x2, int y2, Pu20Rgb c2, bool blend) {
    pu20DrawGradientTriangle(chain, ppBX(x0), ppBY(y0), c0,
                             ppBX(x1), ppBY(y1), c1,
                             ppBX(x2), ppBY(y2), c2, blend);
}

/* Quad sombreado com vertices arbitrarios na ordem do pacote BIOS
 * (um pacote de 8 words, nao dois triangulos). */
static void ppQuad4B(DMAChain *chain, int ax, int ay, Pu20Rgb ca,
                     int bx, int by, Pu20Rgb cb,
                     int cx, int cy, Pu20Rgb cc,
                     int dx, int dy, Pu20Rgb cd, bool blend) {
    uint32_t *p = allocatePacket(chain, 8);
    p[0] = gp0_shadedQuad(true, false, blend) | gp0_rgb(ca.r, ca.g, ca.b);
    p[1] = gp0_xy(ppBX(ax), ppBY(ay));
    p[2] = gp0_rgb(cb.r, cb.g, cb.b);
    p[3] = gp0_xy(ppBX(bx), ppBY(by));
    p[4] = gp0_rgb(cc.r, cc.g, cc.b);
    p[5] = gp0_xy(ppBX(cx), ppBY(cy));
    p[6] = gp0_rgb(cd.r, cd.g, cd.b);
    p[7] = gp0_xy(ppBX(dx), ppBY(dy));
}

static void ppRectB(DMAChain *chain, int x0, int y0, int x1, int y1,
                    Pu20Rgb c, bool blend) {
    /* Quad flat 0x28/0x2A (5 words), como nos pacotes da BIOS. */
    uint32_t *p = allocatePacket(chain, 5);
    p[0] = gp0_quad(false, blend) | gp0_rgb(c.r, c.g, c.b);
    p[1] = gp0_xy(ppBX(x0), ppBY(y0));
    p[2] = gp0_xy(ppBX(x1), ppBY(y0));
    p[3] = gp0_xy(ppBX(x0), ppBY(y1));
    p[4] = gp0_xy(ppBX(x1), ppBY(y1));
}

static uint32_t ppRand16(void) {
    s_pp.rng = s_pp.rng * 1664525u + 1013904223u;
    return s_pp.rng >> 16;
}

/* Estado persistente dos padroes sgfx (globais 0x80075xxx da BIOS). */
static struct {
    int32_t phaseCC;    /* p23 [0x800754CC] */
    int32_t phaseA0;    /* p18 [0x800754A0] */
    int32_t smoothD0;   /* p23 [0x800754D0] */
    int32_t smoothEC;   /* p20 [0x800754EC] */
    int32_t huePos;     /* p20 fase de matiz (AE3C) */
    uint8_t slot;       /* p18 [0x800754BC] ping-pong */
    int16_t magBuf[3][512]; /* p18 buffers circulares */
    /* p19: maquina de segmentos [54D4]/[54DC]/[54E0]/[54E4]/[54E8] */
    uint8_t segType[15];
    int16_t segLen[15];
    int32_t segStartX;
    int32_t segStartY;
    int32_t prevCross;
    int32_t threshCross;
    int32_t exitCnt;
    bool    segGen;
    /* p22: estado angular por banda [0x800756DC] e fase [0x800756F4] */
    int32_t angleState[6];
    int32_t phaseF4;
} s_scopeSt = { .segGen = true };

/* ---- Cadeia espectral: mono256 -> FFT-256 DIF -> 64 bandas ------------- */
/* Sem janela (buffer imaginario zerado na BIOS). Twiddles Q12 construidos
 * uma vez (func_80042C84). Saida com peak-hold 85% e LUT logaritmica
 * (func_80074E60): LUT[i] = round(255*log2(1+i/8)/log2(1+1023/8)),
 * gerada aqui em ponto fixo (confere as ancoras da tabela da BIOS). */
static const int16_t kEdge100[65] = {
    0, 10, 20, 31, 43, 56, 69, 84, 100, 117, 135, 155, 176, 199, 223, 250,
    278, 308, 341, 376, 413, 454, 497, 544, 594, 649, 707, 769, 836, 908,
    986, 1069, 1158, 1255, 1358, 1469, 1588, 1717, 1855, 2003, 2162, 2334,
    2518, 2716, 2928, 3157, 3402, 3666, 3950, 4255, 4583, 4935, 5314, 5720,
    6158, 6628, 7133, 7676, 8259, 8887, 9561, 10285, 11064, 11901, 12800
};
static const int32_t kGains[64] = {
    2, 4, 6, 9, 12, 16, 22, 24, 26, 28, 30, 32, 34, 36, 38, 40,
    42, 44, 48, 50, 52, 54, 56, 58, 60, 62, 64, 66, 68, 70, 72, 74,
    76, 78, 80, 82, 84, 86, 88, 90, 102, 114, 126, 138, 140, 152, 164, 176,
    188, 200, 222, 234, 246, 268, 280, 292, 304, 316, 328, 340, 352, 364,
    180, 100
};

static uint8_t s_logLut[1024];
static int32_t s_cosT[256];
static int32_t s_sinT[256];
static int32_t s_fftRe[256];
static int32_t s_fftIm[256];
static int32_t s_fftMag[129];
static int32_t s_specB[64];
static bool    s_specInit = false;

static uint32_t ppLog2Q16(uint32_t v) {
    uint32_t e = 0, r = 0, m, t = v;
    uint32_t k;
    while (t >>= 1) e++;
    m = (v << 16) >> e;              /* mantissa Q16 em [1,2) */
    for (k = 1; k <= 16; k++) {
        m = (uint32_t) (((uint64_t) m * m) >> 16);
        if (m >= (2u << 16)) { m >>= 1; r |= 1u << (16 - k); }
    }
    return (e << 16) | r;
}

static void ppSpecInit(void) {
    uint32_t den;
    int i;
    if (s_specInit) return;
    s_specInit = true;
    for (i = 0; i < 256; i++) {
        s_sinT[i] = ppSin4096(-16 * i);
        s_cosT[i] = ppCos4096(-16 * i);
    }
    den = ppLog2Q16(1031) - (3u << 16);
    for (i = 0; i < 1024; i++) {
        uint32_t lx = ppLog2Q16((uint32_t) (8 + i)) - (3u << 16);
        s_logLut[i] = (uint8_t) ((255u * lx + den / 2) / den);
    }
}

/* csqrt PsyQ (libgte/cordic.c): retorna sqrt(x) * 64.13 aprox (CORDIC).
 * A aproximacao (r<<6)+(r>>3) = r*64.125 basta: o valor real alimenta
 * shifts >>11 (espectro) ou >>10 (p21), erro <0.01% e invisivel. */
static int32_t ppCsqrtU64(uint64_t sum) {
    uint32_t r = ppIsqrt64(sum);
    return (int32_t) ((r << 6) + (r >> 3));
}

static int ppRev8(int i) {
    int r = 0, k;
    for (k = 0; k < 8; k++) r |= ((i >> k) & 1) << (7 - k);
    return r;
}

static uint32_t ppGainScale(int32_t mag, int32_t gain) {
    uint32_t v = ((uint32_t) (mag >> 11) * (uint32_t) gain) >> 7;
    return v >= 1024u ? 1023u : v;
}

static int32_t ppMagEdge(int e100) {
    int lo = e100 / 100;
    int frac = e100 % 100;
    if (frac == 0) return s_fftMag[lo];
    return s_fftMag[lo] + ((s_fftMag[lo + 1] - s_fftMag[lo]) * frac) / 100;
}

/* trapezoidal!=0: bandas trapezoidais (func_800426B0, padroes 3 e 8);
 * trapezoidal==0: bins diretos 0..63 (func_80042578, padroes 13/17/22).
 * O mono destrutivo em s_scopeProcL[0..255] espelha os wrappers da BIOS;
 * a captura recalcula os buffers a cada frame antes do desenho. */
static void ppSpecCompute(int trapezoidal) {
    int i, s;
    ppSpecInit();
    for (i = 0; i < 256; i++)
        s_scopeProcL[i] = (s_scopeProcL[i] + s_scopeProcR[i]) >> 1;
    for (i = 0; i < 256; i++) { s_fftRe[i] = s_scopeProcL[i]; s_fftIm[i] = 0; }
    for (s = 0; s < 8; s++) {
        int span = 1 << s, half = 128 >> s, base, k;
        for (base = 0; base < 256; base += 2 * half) {
            for (k = 0; k < half; k++) {
                int j = base + k, w = k * span;
                int32_t sr = s_fftRe[j] + s_fftRe[j + half];
                int32_t si = s_fftIm[j] + s_fftIm[j + half];
                int32_t dr = s_fftRe[j] - s_fftRe[j + half];
                int32_t di = s_fftIm[j] - s_fftIm[j + half];
                s_fftRe[j] = sr;
                s_fftIm[j] = si;
                s_fftRe[j + half] = (int32_t) (((int64_t) dr * s_cosT[w] -
                                                (int64_t) di * s_sinT[w]) >> 12);
                s_fftIm[j + half] = (int32_t) (((int64_t) dr * s_sinT[w] +
                                                (int64_t) di * s_cosT[w]) >> 12);
            }
        }
    }
    for (i = 0; i < 256; i++) {
        int j = ppRev8(i);
        if (j > i) {
            int32_t tr = s_fftRe[i], ti = s_fftIm[i];
            s_fftRe[i] = s_fftRe[j]; s_fftIm[i] = s_fftIm[j];
            s_fftRe[j] = tr;         s_fftIm[j] = ti;
        }
    }
    for (i = 0; i < 256; i++) { s_fftRe[i] >>= 7; s_fftIm[i] >>= 7; }

    if (!trapezoidal) {
        for (i = 0; i < 64; i++) {
            uint32_t mag = (uint32_t) ppCsqrtU64(
                (uint64_t) ((int64_t) s_fftRe[i] * s_fftRe[i]) +
                (uint64_t) ((int64_t) s_fftIm[i] * s_fftIm[i]));
            uint32_t inst = ppGainScale((int32_t) mag, kGains[i]);
            int32_t eff = s_logLut[inst];
            int32_t dec = (85 * s_specB[i]) / 100;
            s_specB[i] = eff > dec ? eff : dec;
        }
    } else {
        int b;
        for (i = 0; i < 129; i++)
            s_fftMag[i] = ppCsqrtU64(
                (uint64_t) ((int64_t) s_fftRe[i] * s_fftRe[i]) +
                (uint64_t) ((int64_t) s_fftIm[i] * s_fftIm[i]));
        for (b = 1; b <= 64; b++) {
            int loE = kEdge100[b - 1], hiE = kEdge100[b];
            int acc = 0, prevX = loE, prevF = ppMagEdge(loE), x;
            uint32_t inst;
            int32_t eff, dec;
            for (x = (loE / 100 + 1) * 100; x < hiE; x += 100) {
                int f = s_fftMag[x / 100];
                acc += ((prevF + f) * (x - prevX)) / 2;
                prevX = x; prevF = f;
            }
            acc += ((prevF + ppMagEdge(hiE)) * (hiE - prevX)) / 2;
            inst = ppGainScale(acc / (hiE - loE), kGains[b - 1]);
            eff = s_logLut[inst];
            dec = (85 * s_specB[b - 1]) / 100;
            s_specB[b - 1] = eff > dec ? eff : dec;
        }
    }
}

/* Bandas 6 ponderadas (p13/p17/p22): fronteiras inclusivas [1,3,7,15,31,63],
 * pesos [32,16,8,4,2,1] sobre s_specB (saida da cadeia direta). */
static void ppBandAcc(int32_t acc[6]) {
    static const int kBound[6] = { 1, 3, 7, 15, 31, 63 };
    static const int kWeight[6] = { 32, 16, 8, 4, 2, 1 };
    int b, k, slot = 0;
    int32_t sum = 0;
    for (b = 0; b < 6; b++) acc[b] = 0;
    for (k = 0; k < 64; k++) {
        sum += s_specB[k];
        if (k == kBound[slot]) {
            acc[slot] = sum * kWeight[slot];
            sum = 0;
            slot++;
        }
    }
}

/* p19: gerador de segmentos (func_80047A3C). Tipos alternam de familia:
 * prev -1 -> rand%4; prev 0/1 -> 2+rand%2; prev 2/3 -> rand%2.
 * len = 125 + rand%150. Posicao inicial pela tabela[0]. */
static void ppSegGenerate(void) {
    int prev = -1, k, t0;
    for (k = 0; k < 15; k++) {
        int t;
        uint32_t r = ppRand16();
        if (prev < 0)       t = (int) (r % 4u);
        else if (prev < 2)  t = 2 + (int) (r % 2u);
        else                t = (int) (r % 2u);
        s_scopeSt.segType[k] = (uint8_t) t;
        s_scopeSt.segLen[k] = (int16_t) (125 + (int) (ppRand16() % 150u));
        prev = t;
    }
    t0 = s_scopeSt.segType[0];
    if (t0 == 0) {
        s_scopeSt.segStartX = 295 + (int) (ppRand16() % 50u);
        s_scopeSt.segStartY = 0;
    } else if (t0 == 1) {
        s_scopeSt.segStartX = 295 + (int) (ppRand16() % 50u);
        s_scopeSt.segStartY = ppScopeN();
    } else {
        /* tipo2 anda para a direita a partir de x=0; tipo3 para a
         * esquerda a partir de x=639 (0x27F no asm, delay-slot). */
        s_scopeSt.segStartX = (t0 == 3) ? 639 : 0;
        s_scopeSt.segStartY = (ppScopeN() / 2) + (int) (ppRand16() % 40u) - 20;
    }
}

static void ppDrawScope(DMAChain *chain) {
    /* Disjoint double-buffer 320x240p (NTSC) / 320x256p (PAL):
     *   Buffer 0: (0, 0, 320, scopeH)   — tpage X base 0..4
     *   Buffer 1: (320, 0, 320, scopeH) — tpage X base 5..9
     * Every frame clears the backbuffer with GP0(02h) FillRect, flushes the
     * texture cache GP0(01h), resets GP0(E2h)=0 and GP0(E6h)=0, and only
     * samples the opposite frontbuffer (sliced into 192+128 px <= 256 px
     * horizontal strips and 2 vertical halves to avoid any 8-bit UV wrap). */
    Pu20Rgb blk = { 0, 0, 0 };
    int pat, j;
    int CY = ppScopeCY();
    int NN = ppScopeN();
    int scopeH = ppScopeIsPal() ? 256 : 240;
    int drawX = s_pp.scopeBuf ? 320 : 0;
    int srcX  = s_pp.scopeBuf ? 0 : 320;
    unsigned int srcPageBase = (unsigned int) (srcX / 64);

    {
        uint32_t *clr = allocatePacket(chain, 3);
        clr[0] = gp0_vramFill() | gp0_rgb(0, 0, 0);
        clr[1] = gp0_xy(drawX, 0);
        clr[2] = gp0_xy(320, scopeH);
    }
    {
        uint32_t *setup = allocatePacket(chain, 7);
        setup[0] = gp0_flushCache();
        setup[1] = gp0_texwindow(0, 0, 0, 0);
        setup[2] = gp0_fbMask(false, false);
        setup[3] = gp0_fbOffset1(drawX, 0);
        setup[4] = gp0_fbOffset2(drawX + 319, scopeH - 1);
        setup[5] = gp0_fbOrigin(drawX, 0);
        setup[6] = gp0_texpage(
            gp0_page(0, 0, GP0_BLEND_SEMITRANS, GP0_COLOR_4BPP), true, true
        );
    }

    /* fade/trail var (sgfx set_hold): TRIANGLE held -> 0x0800 (freeze),
     * released -> +0x64/frame until 0xFF00 (cleared).
     * Burst do CIRCLE (sgfx_draw): timer ativo forca fade = 0xFF00. */
    if (s_pp.scopeFadeTimer > 0) {
        s_pp.scopeFade = 0xFF00;
    } else if (s_pp.scopeHold) {
        s_pp.scopeFade = 0x0800;
    } else if (s_pp.scopeFade <= 0x7FFF) {
        s_pp.scopeFade = (uint16_t) (s_pp.scopeFade + 0x64);
    } else {
        s_pp.scopeFade = 0xFF00;
    }

    /* Textured feedback pass strictly from the disjoint frontbuffer (srcX -> drawX).
     * Modulated opaque GP0(64h) with RGB <= 0x74 (< 0x80) guarantees monotonic decay
     * to pure black; transparent 0x0000 texels preserve the FillRect black background. */
    if (s_pp.scopeFrame > 0 && s_pp.scopeFade < 0xFF00) {
        int fb = (int) (s_pp.scopeFade >> 8);
        int mod = (fb <= 8) ? 0x74 : (0x74 - ((fb - 8) * 0x74) / 120);
        if (mod < 0) mod = 0;
        if (mod > 0x74) mod = 0x74;
        if (mod > 0) {
            int halfH = scopeH >> 1;
            int s;
            static const int kDstX[2] = { 0, 192 };
            static const int kTileW[2] = { 192, 128 };
            static const unsigned int kPgOff[2] = { 0, 3 };
            uint32_t cmd = gp0_rectangle(true, false, false) |
                           gp0_rgb((uint8_t) mod, (uint8_t) mod, (uint8_t) mod);
            for (s = 0; s < 2; s++) {
                uint32_t *tp = allocatePacket(chain, 1);
                tp[0] = gp0_texpage(
                    gp0_page(srcPageBase + kPgOff[s], 0,
                             GP0_BLEND_SEMITRANS, GP0_COLOR_16BPP),
                    true, true
                );
                uint32_t *q0 = allocatePacket(chain, 4);
                q0[0] = cmd;
                q0[1] = gp0_xy(kDstX[s], 0);
                q0[2] = gp0_uv(0, 0, 0);
                q0[3] = gp0_xy(kTileW[s], halfH);

                uint32_t *q1 = allocatePacket(chain, 4);
                q1[0] = cmd;
                q1[1] = gp0_xy(kDstX[s], halfH);
                q1[2] = gp0_uv(0, (unsigned int) halfH, 0);
                q1[3] = gp0_xy(kTileW[s], scopeH - halfH);
            }
        }
    }
    /* fade-timer random pattern burst (key_circle, func_8004A620) */
    if (s_pp.scopeFadeTimer > 0) {
        s_pp.scopeFadeTimer--;
        if ((s_pp.frame & 1u) != 0) {
            uint32_t r = (s_pp.rng = s_pp.rng * 1664525u + 1013904223u) >> 16;
            int a1 = (int) (r % 23u);
            s_pp.scopeMode = (uint8_t) (a1 < (int) s_pp.scopeMode ? a1 + 1 : a1);
            if (s_pp.scopeMode > 23) s_pp.scopeMode = 23;
        }
    }

    /* func_80045050 apenas decrementa o timer do auto e desenha o
     * indicador; o param_a so muda enquanto CROSS+UP/DOWN esta segurado
     * (sgfx_key_*_cross por frame no handler, como na BIOS). */
    if (s_pp.scopeAutoTimer > 0) {
        s_pp.scopeAutoTimer--;
    }

    pat = s_pp.scopeMode % PP_SCOPE_PATTERNS;
    switch (pat) {
    case 10: case 11: case 16: case 17:
    case 18: case 19: case 20: case 21:
        ppScopeSetBlend(chain, GP0_BLEND_ADD);
        break;
    case 14:
        ppScopeSetBlend(chain, GP0_BLEND_DIV4_ADD);
        break;
    case 22: case 23:
        ppScopeSetBlend(chain, (s_pp.scopeFade < 0x2000)
                                   ? GP0_BLEND_DIV4_ADD : GP0_BLEND_ADD);
        break;
    default:
        ppScopeSetBlend(chain, GP0_BLEND_SEMITRANS);
        break;
    }
    ppScopeBuildPalette(pat);

    if (pat == 3 || pat == 8)       ppSpecCompute(1);
    else if (pat == 13 || pat == 17 || pat == 22) ppSpecCompute(0);

    switch (pat) {
    case 0: { /* func_8004860C: barras verticais do centro, mono clamp */
        for (j = 0; j < 512; j++) {
            int amp = ppClamp((s_scopeProcL[j] + s_scopeProcR[j]) >> 7, -255, 255);
            ppLineB(chain, 64 + j, CY, s_pal0, 64 + j, CY + amp, s_pal1, false);
        }
        break;
    }
    case 1: { /* func_8004875C: linhas verticais simetricas, cor por amostra */
        int raio = ppScopeIsPal() ? 47 : 39;
        for (j = 0; j < 512; j++) {
            int cinza = ppClamp(((s_scopeProcL[j] + s_scopeProcR[j]) >> 7) + 128, 0, 255);
            Pu20Rgb vc0 = { s_pal0.r, (uint8_t) cinza, s_pal0.b };
            Pu20Rgb vc1 = { (uint8_t) cinza, s_pal2.g, s_pal2.b };
            ppLineB(chain, 64 + j, CY - raio, vc0, 64 + j, CY + raio, vc1, false);
        }
        break;
    }
    case 2: { /* func_80048E74: segmento A<->B por coluna */
        for (j = 0; j < 512; j++) {
            ppLineB(chain, 64 + j, CY + (s_scopeProcL[j] >> 7), s_pal0,
                    64 + j, CY + (s_scopeProcR[j] >> 7), s_pal3, false);
        }
        break;
    }
    case 3: { /* func_80049430: 63 barras de espectro (trapezoidal) */
        int baseY = CY + (ppScopeIsPal() ? 71 : 60);
        int i;
        for (i = 0; i < 63; i++) {
            int h0 = s_specB[i] * 2;     if (h0 > baseY) h0 = baseY;
            int h1 = s_specB[i + 1] * 2; if (h1 > baseY) h1 = baseY;
            ppQuad4B(chain, 68 + 8 * i, baseY, s_pal0,
                     68 + 8 * i, baseY - h0, s_pal3,
                     68 + 8 * (i + 1), baseY, s_pal0,
                     68 + 8 * (i + 1), baseY - h1, s_pal3, false);
        }
        pu20DrawGradientQuad(chain, ppBX(64), ppBY(baseY), ppBX(576), ppBY(baseY) + 1,
                             s_pal0, s_pal0, s_pal0, s_pal0, false);
        break;
    }
    case 4: { /* func_80048914: nuvem centro -> (B>>6, A>>6) */
        for (j = 0; j < 512; j++) {
            ppLineB(chain, 320, CY, s_pal0,
                    320 + (s_scopeProcR[j] >> 6), CY + (s_scopeProcL[j] >> 6),
                    s_pal3, false);
        }
        break;
    }
    case 5: { /* func_80048F98: ticks diagonais mono */
        for (j = 0; j < 512; j++) {
            int amp = (s_scopeProcL[j] + s_scopeProcR[j]) >> 7;
            ppLineB(chain, 60 + j, CY + amp, s_pal3,
                    68 + j, CY + amp + 8, s_pal0, false);
        }
        break;
    }
    case 6: { /* func_80048A38: leque de triangulos (511 + fechamento) */
        int px = 0, py = 0, p0x = 0, p0y = 0, k;
        for (k = 0; k < 512; k++) {
            int R = ((s_scopeProcL[k] + s_scopeProcR[k]) >> 9) + 50;
            int th = -1024 + 8 * k;
            int x = 320 + ((R * ppCos4096(th)) >> 11);
            int y = CY + ((R * ppSin4096(th)) >> 11);
            if (k == 0) { p0x = x; p0y = y; }
            if (k > 0) {
                ppTriB(chain, 320, CY, s_pal0, px, py, s_pal3, x, y, s_pal3, false);
            }
            px = x; py = y;
        }
        ppTriB(chain, 320, CY, s_pal0, px, py, s_pal3, p0x, p0y, s_pal3, false);
        break;
    }
    case 7: { /* func_800490CC: segmentos verticais conectando mono[k]->mono[k+1] */
        for (j = 0; j < 511; j++) {
            int y0 = CY + ((s_scopeProcL[j] + s_scopeProcR[j]) >> 7);
            int y1 = CY + ((s_scopeProcL[j + 1] + s_scopeProcR[j + 1]) >> 7);
            ppLineB(chain, 64 + j, y0, s_pal3, 64 + j, y1, s_pal3, false);
        }
        break;
    }
    case 8: { /* func_80049220: losangos de espectro (trapezoidal) */
        int i;
        for (i = 0; i < 64; i++) {
            int h = s_specB[i] * 2;
            int xc;
            if (h >= 256) h = 255;
            xc = 64 + 8 * (i + 1);
            ppQuad4B(chain, xc, CY + h, ppPal(5),
                     xc - 18, CY, ppPal(6),
                     xc + 18, CY, ppPal(6),
                     xc, CY - h, ppPal(4), false);
        }
        break;
    }
    case 9: { /* func_80044DAC: Lissajous X=A>>6, Y=(-B)>>6, verde por magnitude */
        int px = 0, py = 0;
        Pu20Rgb pc = { 0, 0, 0 };
        int k;
        for (k = 0; k < 512; k++) {
            int dx = s_scopeProcL[k] >> 6;
            int dy = (-s_scopeProcR[k]) >> 6;
            int mag = (int) ppIsqrt64((uint64_t) (dx * dx) + (uint64_t) (dy * dy));
            int br;
            Pu20Rgb cc;
            int x = 320 + dx, y = CY + dy;
            if (k == 0) br = ppClamp(((150 - mag) * 192) / 150, 0, 192);
            else        br = ppClamp(((256 - mag) * 3) >> 2, 0, 192);
            cc.r = s_pal3.r; cc.g = (uint8_t) br; cc.b = s_pal3.b;
            if (k > 0) ppLineB(chain, px, py, pc, x, y, cc, false);
            px = x; py = y; pc = cc;
        }
        break;
    }
    case 10: { /* func_80046DE0: histograma de amplitude + quadrados mono */
        int hist[15];
        int t8 = (NN + 14) / 15;
        int x = 64, d, i, jj;
        for (jj = 0; jj < 15; jj++) hist[jj] = 0;
        for (d = 0; d < 16; d++) {
            for (i = 0; i < 32; i++) {
                int ss = -(s_scopeProcL[d * 32 + i] + s_scopeProcR[d * 32 + i]);
                int b = (ss >= 0) ? (ss >> 12) : -(((-ss) + 4095) >> 12);
                if (b >= -7 && b <= 6) hist[b + 7]++;
            }
            for (jj = 0; jj < 15; jj++) {
                if (hist[jj] > 0) {
                    int h = hist[jj] * 4;
                    int yc;
                    Pu20Rgb cc;
                    if (h > 32) h = 32;
                    cc = ppScaleColor(s_pal0, h, 32);
                    yc = CY - (jj - 7) * t8;
                    ppRectB(chain, x, yc - t8 / 2, x + 32, yc + t8 / 2, cc, false);
                    hist[jj] = 0;
                }
            }
            x += 32;
        }
        for (i = 0; i < 512; i++) {
            int ym = CY + ((s_scopeProcL[i] + s_scopeProcR[i]) >> 7);
            ppRectB(chain, i + 56, ym - 8, i + 72, ym + 8, s_pal1, true);
        }
        break;
    }
    case 11: { /* func_800466CC: barras horizontais por linha (fade preto) */
        int i;
        for (i = 0; i < NN; i += 2) {
            int s = s_scopeProcL[i] + s_scopeProcR[i];
            int dx = s >> 7;
            ppLineB(chain, dx + 220, i, blk, dx + 320, i, s_pal1, true);
            ppLineB(chain, dx + 320, i, s_pal1, dx + 420, i, blk, true);
        }
        break;
    }
    case 12: { /* func_8004627C: leque centro->(clamp A>>6, clamp B>>6), 85 tris */
        int limY = CY - 30;
        int px = 320 + ppClamp(s_scopeProcL[0] >> 6, -290, 290);
        int py = CY + ppClamp(s_scopeProcR[0] >> 6, -limY, limY);
        int i;
        for (i = 1; i <= 85; i++) {
            int x = 320 + ppClamp(s_scopeProcL[i] >> 6, -290, 290);
            int y = CY + ppClamp(s_scopeProcR[i] >> 6, -limY, limY);
            ppTriB(chain, 320, CY, s_pal0, px, py, s_pal1, x, y, s_pal1, true);
            px = x; py = y;
        }
        break;
    }
    case 13: { /* func_800497DC: 6 barras trapezoidais ponderadas */
        int32_t acc[6];
        int32_t total = 0;
        int R, x = 64, b;
        ppBandAcc(acc);
        for (b = 0; b < 6; b++) total += acc[b];
        if (total == 0) {
            for (b = 0; b < 6; b++) acc[b] = 1;
            total = 6;
        }
        R = total >> 5;
        if (R > 240) R = 240;
        for (b = 0; b < 6; b++) {
            int div = (int) (((int64_t) acc[b] * 512) / total);
            int half = x + (div + 1) / 2;
            Pu20Rgb pc = ppPalBand(b);
            ppTriB(chain, x, CY - R, blk, half, CY + R, pc, x, CY + R, blk, false);
            ppTriB(chain, half, CY - R, pc, x + div, CY + R, blk, half, CY + R, pc, false);
            x += div;
        }
        break;
    }
    case 14: { /* func_800482B0: waterfall de histograma (blocos de 16) */
        int hist[30];
        int s3 = (NN + 29) / 30;
        int t4 = s3 / 2;
        int xc = 64, i, b;
        for (b = 0; b < 30; b++) hist[b] = 0;
        for (i = 0; i < 512; i++) {
            int ss = -(s_scopeProcL[i] + s_scopeProcR[i]);
            int idx = (ss >= 0) ? (ss >> 11) : -(((-ss) + 2047) >> 11);
            if (idx >= -15 && idx <= 14) hist[idx + 15]++;
            if ((i & 15) == 15) {
                for (b = 0; b < 30; b++) {
                    if (hist[b] > 0) {
                        int Yc = CY - (b - 15) * s3;
                        ppRectB(chain, xc - 10, Yc - 10 - t4,
                                xc + 26, Yc + 10 + t4, s_pal0, true);
                        hist[b] = 0;
                    }
                }
                xc += 16;
            }
        }
        break;
    }
    case 15: { /* func_80046990: duas barras horizontais por linha (A e B) */
        int i;
        int64_t sum = 0;
        int m;
        for (i = 0; i < NN; i++) {
            int a = s_scopeProcL[i], b = s_scopeProcR[i];
            sum += (a < 0 ? -a : a) + (b < 0 ? -b : b);
        }
        m = (int) (sum >> 14);
        for (i = 0; i < NN; i += 2) {
            int la = s_scopeProcL[i] >> 6;
            int rb = s_scopeProcR[i] >> 6;
            ppLineB(chain, 220 + (la - m), i, blk, 320 + (la - m), i, s_pal1, false);
            ppLineB(chain, 320 + (la - m), i, s_pal1, 420 + (la - m), i, blk, false);
            ppLineB(chain, 220 + (rb + m), i, blk, 320 + (rb + m), i, s_pal1, false);
            ppLineB(chain, 320 + (rb + m), i, s_pal1, 420 + (rb + m), i, blk, false);
        }
        break;
    }
    case 16: { /* func_80047250: fita centro->externo (escala cruzada /30) */
        int i;
        int p0x, p0y, q0x, q0y;
        /* SC(v) = (30*v + (v<0?255:0))>>8 */
        p0x = 320 + ((((-s_scopeProcR[0]) >> 6) * 30 +
                      (((-s_scopeProcR[0]) >> 6) < 0 ? 255 : 0)) >> 8);
        p0y = CY + (((s_scopeProcL[0] >> 6) * 30 +
                     ((s_scopeProcL[0] >> 6) < 0 ? 255 : 0)) >> 8);
        q0x = 320 + (s_scopeProcL[0] >> 6);
        q0y = CY + ((-s_scopeProcR[0]) >> 6);
        for (i = 1; i < 256; i++) {
            int a3 = s_scopeProcL[i] >> 6;
            int t0 = (-s_scopeProcR[i]) >> 6;
            int p1x = 320 + ((t0 * 30 + (t0 < 0 ? 255 : 0)) >> 8);
            int p1y = CY + ((a3 * 30 + (a3 < 0 ? 255 : 0)) >> 8);
            int q1x = 320 + a3;
            int q1y = CY + t0;
            ppQuad4B(chain, p0x, p0y, blk, q0x, q0y, s_pal0,
                     p1x, p1y, blk, q1x, q1y, s_pal0, true);
            p0x = p1x; p0y = p1y; q0x = q1x; q0y = q1y;
        }
        break;
    }
    case 17: { /* func_80049B0C: triangulos de espectro espelhados */
        static const int kDivs[6]  = { 32, 50, 100, 200, 300, 400 };
        static const int kPasso[6] = { 20, 40, 60, 80, 100, 120 };
        int32_t acc[6];
        int k;
        ppBandAcc(acc);
        for (k = 0; k < 6; k++) {
            int b = 5 - k;
            int h = ppClamp((int) (acc[b] >> 3), 1, 240);
            int x0 = (int) ((acc[b] >> 4) % kDivs[k]);
            int cnt = (kDivs[k] + 511) / kDivs[k];
            int jj;
            Pu20Rgb pc = ppPalBand(b);
            for (jj = 0; jj < cnt; jj++) {
                ppTriB(chain, x0, CY, blk, x0 + kPasso[k], CY, blk,
                       x0 + kPasso[k] / 2, CY - h, pc, true);
                ppTriB(chain, 640 - x0, CY, blk, 640 - (x0 + kPasso[k]), CY, blk,
                       640 - (x0 + kPasso[k] / 2), CY + h, pc, true);
                x0 += kDivs[k];
            }
        }
        break;
    }
    case 18: { /* func_80043C90: 3 passadas de quadrados polares (frames anteriores) */
        static const int kOff[3]  = { 70, 45, 20 };
        static const int kFase[3] = { 0, -256, -512 };
        static const int kH[3]    = { 10, 5, 2 };
        static const uint16_t kDivS[9] = { 1, 2, 4, 6, 12, 15, 20, 30, 60 };
        int slot = s_scopeSt.slot;
        int pass, i;
        for (i = 0; i < 512; i++)
            s_scopeSt.magBuf[slot][i] =
                (int16_t) ((s_scopeProcL[i] + s_scopeProcR[i]) >> 9);
        for (pass = 2; pass >= 0; pass--) {
            int src = (slot + pass) % 3;
            for (i = 0; i < 512; i++) {
                int r = (int) s_scopeSt.magBuf[src][i] + kOff[pass];
                int th = s_scopeSt.phaseA0 + kFase[pass] + 8 * i;
                int cx = 320 + ((r * ppCos4096(th)) >> 11);
                int cy = CY + ((r * ppSin4096(th)) >> 11);
                int h = kH[pass];
                ppRectB(chain, cx - h, cy - h, cx + h, cy + h, ppPal(pass), true);
            }
        }
        s_scopeSt.phaseA0 += 8;
        if ((s_pp.scopeCapCnt % kDivS[s_pp.scopeParamB <= 8u ? s_pp.scopeParamB : 8u]) == 0)
            s_scopeSt.slot = (uint8_t) ((slot + 2) % 3);
        break;
    }
    case 19: { /* func_800474FC: trilha de quadrados por segmentos aleatorios */
        int seg, x, y, t3 = 0, crossings = 0, prevSign = -1;
        if (s_scopeSt.segGen) {
            ppSegGenerate();
            s_scopeSt.segGen = false;
        }
        x = s_scopeSt.segStartX;
        y = s_scopeSt.segStartY;
        for (seg = 0; seg < 15; seg++) {
            int type = s_scopeSt.segType[seg];
            int len = s_scopeSt.segLen[seg];
            int dist = 0;
            while (dist < len) {
                int rawSum = (int) s_scopeRawL[t3] + (int) s_scopeRawR[t3];
                int sign = (rawSum >= 0) ? 1 : -1;
                int mag, cx, cy, lastCx, lastCy;
                if (sign != prevSign) { crossings++; prevSign = sign; }
                mag = (s_scopeProcL[t3] + s_scopeProcR[t3]) >> 10;
                cx = (type < 2) ? x + mag : x;
                cy = (type < 2) ? y : y + mag;
                if (x >= -11 && x < 651 && y >= -11 && y < NN + 11) {
                    ppRectB(chain, cx - 11, cy - 11, cx + 11, cy + 11, s_pal0, true);
                }
                lastCx = cx; lastCy = cy;
                if (type == 0) y += 4;
                else if (type == 2) x += 4;
                else if (type == 3) x -= 4;
                dist += (type < 2) ? 3 : 4;
                t3 = (t3 + 1) & 511;
                if (dist >= len && seg < 14) {
                    if (type < 2) { x = lastCx - mag; y = lastCy; }
                    else          { x = lastCx; y = lastCy - mag; }
                    break;
                }
            }
        }
        /* Predicado de regeneracao do asm (15755-15793): regen se
         * contador%240==0, ou (crossings<30 && prevCross>=thresh &&
         * thresh>=61 && crossings<thresh/2). Saias: thresh recebe o
         * prevCross anterior a cada saida. */
        s_scopeSt.exitCnt++;
        if ((s_scopeSt.exitCnt % 240) == 0 ||
            (crossings < 30 &&
             s_scopeSt.prevCross >= s_scopeSt.threshCross &&
             s_scopeSt.threshCross >= 61 &&
             crossings < (s_scopeSt.threshCross >> 1))) {
            s_scopeSt.exitCnt = 0;
            s_scopeSt.segGen = true;
        }
        s_scopeSt.threshCross = s_scopeSt.prevCross;
        s_scopeSt.prevCross = crossings;
        break;
    }
    case 20: { /* func_8004A5F0: linha central + laterais com fade (mag a cada 16) */
        int32_t soma = 0;
        int32_t sel;
        int Rr, x;
        int t1, s6, t2 = 1;
        int hue = 0;
        int i;
        for (i = 0; i < NN / 2; i++) {
            int v = (int) s_scopeRawL[i] + (int) s_scopeRawR[i];
            soma += (v < 0) ? -v : v;
        }
        if (soma < s_scopeSt.smoothEC) sel = (s_scopeSt.smoothEC * 250) >> 8;
        else                            sel = soma;
        s_scopeSt.smoothEC = sel;
        Rr = sel >> 14;
        if (Rr > 200) Rr = 200;
        t1 = (s_scopeProcL[0] + s_scopeProcR[0]) >> 8;
        if (t1 < 0) t1 = -t1;
        s6 = t1;
        for (x = 0; x < NN + 8; x += 2) {
            int y = x - 8;
            int diff, frac, interp;
            Pu20Rgb cc;
            uint32_t *dotL, *dotR;
            if ((x & 15) == 0) {
                s6 = t1;
                t1 = (s_scopeProcL[t2] + s_scopeProcR[t2]) >> 8;
                if (t1 < 0) t1 = -t1;
                t2++;
            }
            if ((x & 7) == 0) hue--;
            diff = t1 - s6;
            frac = x - (((x + 15) >> 4) << 4);
            interp = s6 + (diff * frac) / 16;
            dotL = allocatePacket(chain, 3);
            dotL[0] = gp0_line(false, false) | gp0_rgb(255, 255, 255);
            dotL[1] = gp0_xy(ppBX(320 - interp), ppBY(x));
            dotL[2] = gp0_xy(ppBX(320 - interp), ppBY(x));
            dotR = allocatePacket(chain, 3);
            dotR[0] = gp0_line(false, false) | gp0_rgb(255, 255, 255);
            dotR[1] = gp0_xy(ppBX(320 + interp), ppBY(x));
            dotR[2] = gp0_xy(ppBX(320 + interp), ppBY(x));
            cc = ppHueRotate(s_pal0, hue);
            ppLineB(chain, 321 - s6, y, cc, 319 + s6, y, cc, true);
            ppLineB(chain, 320 - Rr - s6, y, blk, 320 - s6, y, cc, true);
            ppLineB(chain, 320 + s6, y, cc, 320 + s6 + Rr, y, blk, true);
        }
        break;
    }
    case 21: { /* func_80045FC4: quadrados sombreados em (A>>6, B>>6) */
        int i;
        for (i = 0; i < 512; i++) {
            int sL = s_scopeProcL[i] >> 6;
            int sR = s_scopeProcR[i] >> 6;
            int h = (int) (ppCsqrtU64((uint64_t) ((int64_t) sL * sL) +
                                      (uint64_t) ((int64_t) sR * sR)) >> 10);
            int cx, cy;
            if (h < 1) h = 1;
            cx = 320 + sL;
            cy = CY + sR;
            int x0 = ppBX(cx - h), y0 = ppBY(cy - h);
            int x1 = ppBX(cx + h), y1 = ppBY(cy + h);
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            pu20DrawGradientQuad(chain, x0, y0, x1, y1,
                                 s_pal0, s_pal1, s_pal0, s_pal1, true);
        }
        break;
    }
    case 22: { /* func_80049F94: 6 aneis de triangulos sobre espectro direto */
        int32_t acc[6], prod[6];
        int32_t soma = 0;
        int escala, dist50, dir = 1, b;
        ppBandAcc(acc);
        for (b = 0; b < 6; b++) { prod[b] = acc[b]; soma += prod[b]; }
        if (soma == 0) {
            for (b = 0; b < 6; b++) prod[b] = 1;
            soma = 6;
        }
        escala = (int) (soma >> 3);
        if (escala > 1280) escala = 1280;
        dist50 = (640 - escala) >> 1;
        for (b = 0; b < 6; b++) {
            int Rb = (int) ((((int64_t) escala * prod[b]) / soma) >> 1);
            int th1, cx, cy, dxp, dyp, jj;
            Pu20Rgb bandCol, cold;
            if (Rb == 0) continue;
            s_scopeSt.angleState[b] += (2000 * dir) / Rb;
            dir = -dir;
            th1 = s_scopeSt.angleState[b] + s_scopeSt.phaseF4;
            dist50 += Rb;
            cx = 320 + (((dist50 - 320) * ppCos4096(s_scopeSt.phaseF4)) >> 12);
            cy = CY + (((dist50 - 320) * ppSin4096(s_scopeSt.phaseF4)) >> 12);
            dxp = (Rb * ppCos4096(th1)) >> 12;
            dyp = (Rb * ppSin4096(th1)) >> 12;
            /* BIOS: AE3C += 20 por banda ([90sp] += 0x14) — matiz gira. */
            bandCol = ppHueRotate(s_pal0, b * 20);
            cold = bandCol;
            for (jj = 1; jj <= 32; jj++) {
                int th = th1 + 128 * jj;
                int dx = (Rb * ppCos4096(th)) >> 12;
                int dy = (Rb * ppSin4096(th)) >> 12;
                int a16 = 16 - jj;
                Pu20Rgb cnew;
                if (a16 < 0) a16 = -a16;
                cnew = ppScaleColor(bandCol, a16, 16);
                ppTriB(chain, cx, cy, cnew,
                       cx + dxp, cy + dyp, cold,
                       cx + dx, cy + dy, cnew, true);
                cold = cnew;
                dxp = dx; dyp = dy;
            }
            dist50 += Rb;
        }
        s_scopeSt.phaseF4 += 8;
        break;
    }
    case 23: { /* func_8004467C: nuvem polar normalizada + anel radial */
        int mn = 0, mx = 0, off, cand, Rr, i;
        int phase = s_scopeSt.phaseCC;
        for (i = 0; i < 512; i++) {
            int mi = (s_scopeProcL[i] + s_scopeProcR[i]) >> 9;
            if (i == 0) { mn = mi; mx = mi; }
            else {
                if (mi < mn) mn = mi;
                if (mi > mx) mx = mi;
            }
        }
        off = 20 - mn;
        cand = 20 + (mx - mn);
        if (cand < s_scopeSt.smoothD0) cand = (s_scopeSt.smoothD0 * 252) >> 8;
        s_scopeSt.smoothD0 = cand;
        Rr = cand + 4;
        if (Rr > 200) Rr = 200;
        {
            int baseShift = (200 * (phase & 4095)) >> 12;
            for (i = 0; i < 512; i++) {
                int mi = (s_scopeProcL[i] + s_scopeProcR[i]) >> 9;
                int r = mi + off;
                int th = 8 * i;
                int cx = 320 + ((r * ppCos4096(th)) >> 11);
                int cy = CY + ((r * ppSin4096(th)) >> 11);
                int tt = ((200 * i) >> 9) - baseShift;
                int t256;
                Pu20Rgb cc;
                if (tt < 0) tt += 200;
                t256 = (tt * 328) >> 8;
                if (t256 > 256) t256 = 256;
                cc = ppScopeLerp(s_pal0, s_pal1, t256);
                ppRectB(chain, cx - 4, cy - 4, cx + 4, cy + 4, cc, true);
            }
        }
        {
            int passo = (s_pp.scopeFade >= 0x2000) ? 128 : 64;
            int inPx = 320 + ((16 * ppCos4096(phase)) >> 11);
            int inPy = CY + ((16 * ppSin4096(phase)) >> 11);
            int outPx = 320 + ((Rr * ppCos4096(phase)) >> 11);
            int outPy = CY + ((Rr * ppSin4096(phase)) >> 11);
            Pu20Rgb cold = blk;
            int jj;
            for (jj = 1; jj <= 32; jj++) {
                int th = phase + 128 * jj;
                int inCx = 320 + ((16 * ppCos4096(th)) >> 11);
                int inCy = CY + ((16 * ppSin4096(th)) >> 11);
                int outCx = 320 + ((Rr * ppCos4096(th)) >> 11);
                int outCy = CY + ((Rr * ppSin4096(th)) >> 11);
                int ae = (passo * jj) >> 5;
                if (ae > 256) ae = 256;
                {
                    Pu20Rgb cnew = {
                        (uint8_t) ((s_pal0.r * ae) >> 8),
                        (uint8_t) ((s_pal0.g * ae) >> 8),
                        (uint8_t) ((s_pal0.b * ae) >> 8)
                    };
                    ppQuad4B(chain, inPx, inPy, cold, outPx, outPy, cold,
                             inCx, inCy, cnew, outCx, outCy, cnew, true);
                    cold = cnew;
                }
                inPx = inCx; inPy = inCy; outPx = outCx; outPy = outCy;
            }
        }
        s_scopeSt.phaseCC += 50;
        break;
    }
    default:
        break;
    }

    s_pp.pendingDispX   = (int16_t) drawX;
    s_pp.hasPendingDisp = true;
    s_pp.scopeBuf      ^= 1u;
    s_pp.scopeFrame++;
}


static bool s_scopeStarted = false;

static void ppOpenKeypad(void) {
    if (!ppHasAudioTracks()) {
        ppToast(ppText(PP_TXT_NOCD));
        return;
    }
    s_pp.keypad      = true;
    s_pp.entry       = 0;
    s_pp.entryCount  = 0;
    s_pp.keypadIndex = 0;
    s_pp.focus       = PP_FOCUS_KEYPAD;
}

static void ppL1Back(void);

static void ppActivateTransport(int idx) {
    if (s_pp.browserMode) return;
    if (s_pp.videoMode) {
        switch (idx) {
            case 0: ppVideoStep(1); break;  /* NEXT */
            case 2:                         /* PLAY */
                if (s_pp.paused) ppVideoResume();
                else ppVideoPlay((int) s_pp.listCursor);
                break;
            case 3: ppVideoStop(); break;   /* STOP */
            case 4:                         /* PAUSE */
                if (s_pp.playing && !s_pp.paused) ppVideoPause();
                else if (s_pp.paused) ppVideoResume();
                break;
            case 6: ppVideoStep(-1); break; /* PREV */
            default: break;
        }
        return;
    }

    switch (idx) {
        case 0: /* NEXT */
            ppManualNext(1);
            ppSetSelection(s_pp.curTrack);
            break;
        case 1: /* FF */
            ppSeekRelative(5);
            break;
        case 2: /* PLAY */
            if (s_pp.paused) {
                ppResume();
            } else {
                uint8_t t = ppAudioReady() ? s_pp.curTrack : s_pp.selTrack;
                if (s_pp.program && s_pp.programCount > 0 && !s_pp.programmed[t]) {
                    t = s_pp.programOrder[0];
                } else if (s_pp.dataTrack[t]) {
                    t = ppNextAudio(t, 1);
                }
                ppPlayTrack(t);
            }
            break;
        case 3: /* STOP */
            ppStop();
            break;
        case 4: /* PAUSE */
            if (s_pp.playing && !s_pp.paused) ppPause();
            else if (s_pp.paused) ppResume();
            break;
        case 5: /* REW */
            ppSeekRelative(-5);
            break;
        default: /* PREV: same semantics as L1 (restart, tap again = prev) */
            ppL1Back();
            break;
    }
}

static void ppActivateMenu(void) {
    switch (s_pp.menuIndex) {
        case PP_MENU_CONTINUE:
            s_pp.shuffle = false;
            s_pp.program = false;
            ppSetTrack(s_pp.selTrack);
            break;

        case PP_MENU_SHUFFLE:
            s_pp.shuffle = !s_pp.shuffle;
            if (s_pp.shuffle) {
                s_pp.program = false;
                ppShuffleBuildDeck(ppAudioReady() ? s_pp.curTrack : s_pp.selTrack,
                                   s_pp.playing || s_pp.paused);
            }
            ppToast(s_pp.shuffle ? ppText(PP_TXT_SHUFFLEON) : ppText(PP_TXT_SHUFFLEOFF));
            break;

        case PP_MENU_PROGRAM:
            s_pp.program = !s_pp.program;
            if (s_pp.program) {
                s_pp.shuffle = false;
                ppProgramEnable();
            }
            ppToast(s_pp.program ? ppText(PP_TXT_PROGRAMON) : ppText(PP_TXT_PROGRAMOFF));
            break;

        case PP_MENU_REPEAT:
            s_pp.repeatMode = (uint8_t) ((s_pp.repeatMode + 1) % 3);
            ppToast(s_pp.repeatMode == PP_REPEAT_OFF ? ppText(PP_TXT_REPEATOFF) :
                    s_pp.repeatMode == PP_REPEAT_ONE ? ppText(PP_TXT_REPEATONE) :
                                                       ppText(PP_TXT_REPEATALL));
            break;

        case PP_MENU_TIME:
            s_pp.timeMode = (uint8_t) ((s_pp.timeMode + 1) % 3);
            ppToast(s_pp.timeMode == 0 ? ppText(PP_TXT_TIME) :
                    s_pp.timeMode == 1 ? ppText(PP_TXT_TRACKLEFT) : ppText(PP_TXT_DISCLEFT));
            break;

        case PP_MENU_EXIT:
            s_pp.exitFade = 14;
            return;
    }
    s_pp.menuClickIdx   = (int8_t) s_pp.menuIndex;
    s_pp.menuClickTimer = 10;
}

static void ppL1Back(void);

static void ppHandleKeypad(uint16_t pressed) {
    if (pressed & BUTTON_MASK_L1) {
        ppL1Back();
        s_pp.keypad = false;
        s_pp.focus  = PP_FOCUS_GRID;
        return;
    }

    if (pressed & (BUTTON_MASK_CIRCLE | BUTTON_MASK_TRIANGLE)) {
        s_pp.keypad = false;
        s_pp.focus  = PP_FOCUS_GRID;
        return;
    }

    if (pressed & BUTTON_MASK_LEFT) {
        if ((s_pp.keypadIndex % 5) == 0) {
            s_pp.keypad = false;
            s_pp.focus  = PP_FOCUS_GRID;
            return;
        }
        s_pp.keypadIndex--;
    }
    if (pressed & BUTTON_MASK_RIGHT) {
        if ((s_pp.keypadIndex % 5) == 4) {
            s_pp.keypad = false;
            s_pp.focus  = PP_FOCUS_GRID;
            return;
        }
        s_pp.keypadIndex++;
    }
    if (pressed & BUTTON_MASK_UP) {
        if (s_pp.keypadIndex >= 5) s_pp.keypadIndex -= 5;
    }
    if (pressed & BUTTON_MASK_DOWN) {
        if (s_pp.keypadIndex < 5) s_pp.keypadIndex += 5;
    }

    if (pressed & BUTTON_MASK_X) {
        static const int layout[PP_KEYPAD_DIGITS] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 0 };
        int digit = layout[s_pp.keypadIndex];

        if (s_pp.entryCount == 0 && digit == 0) return;

        s_pp.entry = (uint8_t) (s_pp.entry * 10 + digit);
        s_pp.entryCount++;

        if (s_pp.entryCount >= 2 || s_pp.entry * 10 > s_pp.lastTrack) {
            int track = s_pp.entry;

            if (track >= (int) s_pp.firstTrack &&
                track <= (int) s_pp.lastTrack && !s_pp.dataTrack[track]) {
                ppPlayTrack((uint8_t) track);
                ppSetSelection((uint8_t) track);
            } else {
                ppToast(ppText(PP_TXT_INVALID));
            }
            s_pp.keypad = false;
            s_pp.focus  = PP_FOCUS_GRID;
        }
    }
}

static void ppHandleUnmountConfirm(uint16_t pressed) {
    if (pressed & BUTTON_MASK_LEFT) {
        s_pp.unmountChoice = 0u; /* LEFT = NAO */
        return;
    }
    if (pressed & BUTTON_MASK_RIGHT) {
        s_pp.unmountChoice = 1u; /* RIGHT = SIM */
        return;
    }
    if (pressed & (BUTTON_MASK_CIRCLE | BUTTON_MASK_TRIANGLE)) {
        s_pp.unmountConfirm = false;
        if (s_pp.unmountWasPlaying) {
            ppVideoResume();
        }
        return;
    }
    if (pressed & (BUTTON_MASK_X | BUTTON_MASK_START)) {
        bool confirm = (s_pp.unmountChoice == 1u);
        s_pp.unmountConfirm = false;
        if (confirm) {
            ppOpenMediaBrowser();
        } else if (s_pp.unmountWasPlaying) {
            ppVideoResume();
        }
        return;
    }
}

static uint32_t s_lastL1Vb = 0;

/* L1 "voltar" estilo player real/BIOS na musica: com >1 s de faixa (e
 * ultimo restart por L1 ha >=1 s) volta ao inicio da faixa atual;
 * apertado de novo dentro de 1 s, a posicao ja esta <=1 s apos o
 * restart e vai para a anterior. */
static void ppL1Back(void) {
    if (ppAudioReady() && s_pp.curTrack != 0 &&
        (int32_t) s_pp.posFrame > 75 &&
        (g_vblankCounter - s_lastL1Vb) >=
            (uint32_t) (ppScopeCY() == 256 ? 50u : 60u)) {
        s_lastL1Vb = g_vblankCounter;
        ppSeekRelative(-(int) (s_pp.posFrame / 75u) - 1);
    } else {
        ppManualNext(-1);
        ppSetSelection(s_pp.curTrack);
    }
}

static void ppHandlePlayerInput(uint16_t pressed, uint16_t buttons) {
    static uint8_t holdL2 = 0;
    static uint8_t holdR2 = 0;

    if (s_pp.unmountConfirm) {
        ppHandleUnmountConfirm(pressed);
        return;
    }

    if (s_pp.keypad) {
        ppHandleKeypad(pressed);
        return;
    }

    if (pressed & BUTTON_MASK_SELECT) {
        if (s_pp.browserMode) return;
        if (s_pp.videoMode) {
            if (s_videoCount > 0) {
                if (!ppMdecIsPlaying()) {
                    ppVideoPlay((int) s_pp.listCursor);
                }
                ppVideoToggleFullscreen();
            }
            return;
        }
        s_pp.scope          = true;
        s_pp.scopeFrame     = 0;
        s_pp.scopeBuf       = 0;
        s_pp.scopeFade      = 0xFF00;
        s_pp.scopeFadeTimer = 0;
        s_pp.hasPendingDisp = false;
        memset(&s_scopeSt, 0, sizeof(s_scopeSt));
        s_scopeSt.segGen = true;
        if (!s_scopeStarted) {
            /* BIOS scope_enable(): first start picks a random pattern */
            s_scopeStarted = true;
            s_pp.rng = s_pp.rng * 1664525u + 1013904223u;
            s_pp.scopeMode = (uint8_t) ((s_pp.rng >> 16) % PP_SCOPE_PATTERNS);
        }
        ppSetScopeVideoMode();
        return;
    }

    if (pressed & BUTTON_MASK_START) {
        if (s_pp.browserMode) return;
        if (s_pp.videoMode) {
            if (s_pp.playing && !s_pp.paused) ppVideoPause();
            else if (s_pp.paused) ppVideoResume();
            else if (s_videoCount > 0) ppVideoPlay((int) s_pp.listCursor);
            return;
        }
        if (s_pp.playing && !s_pp.paused) {
            ppPause();
        } else if (s_pp.paused) {
            ppResume();
        } else {
            uint8_t t = s_pp.selTrack;
            if (s_pp.dataTrack[t]) t = ppNextAudio(t, 1);
            ppPlayTrack(t);
        }
        return;
    }

    if (pressed & BUTTON_MASK_CIRCLE) {
        if (s_pp.browserMode) {
            ppBrowserBack();
            return;
        }
        s_pp.exitFade = 14;
        return;
    }

    if (pressed & BUTTON_MASK_TRIANGLE) {
        if (s_pp.browserMode) {
            ppBrowserBack();
        } else if (s_pp.videoMode) {
            s_pp.unmountConfirm    = true;
            s_pp.unmountChoice     = 0u; /* Default to NAO */
            s_pp.unmountWasPlaying = (s_pp.playing && !s_pp.paused);
            if (s_pp.unmountWasPlaying) {
                ppVideoPause();
            }
        } else {
            ppOpenMediaBrowser();
        }
        return;
    }

    if (pressed & BUTTON_MASK_SQUARE) {
        if (!s_pp.browserMode && !s_pp.videoMode) {
            ppOpenKeypad();
        }
        return;
    }

    if (s_pp.focus == PP_FOCUS_GRID && s_pp.catalogCount > 0) {
        if (pressed & BUTTON_MASK_L1) {
            /* Grade = navegador da playlist: L1 pagina (o restart->anterior
             * do L1 vale em todo o resto, nao aqui). */
            if (s_pp.listScroll >= PP_LIST_VISIBLE) {
                s_pp.listScroll = (uint8_t) (s_pp.listScroll - PP_LIST_VISIBLE);
            } else {
                s_pp.listScroll = 0;
            }
            s_pp.listCursor = s_pp.listScroll;
            s_pp.selTrack   = s_catalog[s_pp.listCursor].trackNum;
            return;
        }
        if (pressed & BUTTON_MASK_R1) {
            if ((int) s_pp.listScroll + PP_LIST_VISIBLE < (int) s_pp.catalogCount) {
                s_pp.listScroll = (uint8_t) (s_pp.listScroll + PP_LIST_VISIBLE);
            } else {
                s_pp.listScroll = 0;
            }
            s_pp.listCursor = s_pp.listScroll;
            s_pp.selTrack   = s_catalog[s_pp.listCursor].trackNum;
            return;
        }
    } else if (!s_pp.browserMode) {
        if (pressed & BUTTON_MASK_L1) {
            if (s_pp.videoMode) {
                ppVideoStep(-1);
            } else {
                ppL1Back();
            }
        }
        if (pressed & BUTTON_MASK_R1) {
            if (s_pp.videoMode) {
                ppVideoStep(1);
            } else {
                ppManualNext(1);
                ppSetSelection(s_pp.curTrack);
            }
        }
    }

    if (s_pp.videoMode || s_pp.browserMode) {
        holdL2 = 0;
        holdR2 = 0;
    } else {
        if (pressed & BUTTON_MASK_L2) {
            ppSeekRelative(-5);
            holdL2 = 20;
        } else if ((buttons & BUTTON_MASK_L2) && holdL2 > 0) {
            if (--holdL2 == 0) {
                ppSeekRelative(-5);
                holdL2 = 12;
            }
        } else {
            holdL2 = 0;
        }

        if (pressed & BUTTON_MASK_R2) {
            ppSeekRelative(5);
            holdR2 = 20;
        } else if ((buttons & BUTTON_MASK_R2) && holdR2 > 0) {
            if (--holdR2 == 0) {
                ppSeekRelative(5);
                holdR2 = 12;
            }
        } else {
            holdR2 = 0;
        }
    }

    if (s_pp.focus == PP_FOCUS_TRANSPORT) {
        if (pressed & BUTTON_MASK_UP) {
            s_pp.transportIndex = (uint8_t) ((s_pp.transportIndex + PP_TRANSPORT_COUNT - 1)
                                             % PP_TRANSPORT_COUNT);
        }
        if (pressed & BUTTON_MASK_DOWN) {
            s_pp.transportIndex = (uint8_t) ((s_pp.transportIndex + 1) % PP_TRANSPORT_COUNT);
        }
        if (pressed & BUTTON_MASK_RIGHT) {
            if (s_pp.transportIndex >= 4 || !ppHasAudioTracks()) {
                s_pp.focus     = PP_FOCUS_MENU;
                s_pp.menuIndex = (s_pp.transportIndex >= 5) ? PP_MENU_REPEAT
                                                            : PP_MENU_CONTINUE;
            } else {
                s_pp.focus     = PP_FOCUS_GRID;
                s_pp.gridIndex = (uint8_t) ((s_pp.transportIndex % PP_GRID_ROWS) * PP_GRID_COLS);
            }
            return;
        }
        if (pressed & BUTTON_MASK_X) {
            ppActivateTransport(s_pp.transportIndex);
        }
    } else if (s_pp.focus == PP_FOCUS_GRID) {
        if (s_pp.catalogCount == 0) {
            s_pp.focus     = PP_FOCUS_MENU;
            s_pp.menuIndex = PP_MENU_CONTINUE;
            return;
        }

        if (pressed & BUTTON_MASK_UP) {
            if (s_pp.listCursor > 0) {
                s_pp.listCursor--;
                if (s_pp.listCursor < s_pp.listScroll) {
                    s_pp.listScroll = s_pp.listCursor;
                }
            } else {
                s_pp.listCursor = (uint8_t) (s_pp.catalogCount - 1);
                s_pp.listScroll = (s_pp.catalogCount > PP_LIST_VISIBLE)
                                      ? (uint8_t) (s_pp.catalogCount - PP_LIST_VISIBLE)
                                      : 0;
            }
        }
        if (pressed & BUTTON_MASK_DOWN) {
            if ((int) s_pp.listCursor + 1 < (int) s_pp.catalogCount) {
                s_pp.listCursor++;
                if ((int) s_pp.listCursor >= (int) s_pp.listScroll + PP_LIST_VISIBLE) {
                    s_pp.listScroll = (uint8_t) (s_pp.listCursor - PP_LIST_VISIBLE + 1);
                }
            } else {
                s_pp.focus     = PP_FOCUS_MENU;
                s_pp.menuIndex = PP_MENU_PROGRAM;
                return;
            }
        }
        if (pressed & BUTTON_MASK_LEFT) {
            if (s_pp.listScroll > 0) {
                /* Page back inside SD:/PicoPlayer/ list; only jump to menu
                 * buttons when already on page 1 (listScroll == 0). */
                int relRow = (int) s_pp.listCursor - (int) s_pp.listScroll;
                if (s_pp.listScroll >= PP_LIST_VISIBLE) {
                    s_pp.listScroll = (uint8_t) (s_pp.listScroll - PP_LIST_VISIBLE);
                } else {
                    s_pp.listScroll = 0;
                }
                s_pp.listCursor = (uint8_t) (s_pp.listScroll + relRow);
                if (s_pp.listCursor >= s_pp.catalogCount) {
                    s_pp.listCursor = (uint8_t) (s_pp.catalogCount - 1);
                }
            } else {
                s_pp.focus     = PP_FOCUS_MENU;
                s_pp.menuIndex = PP_MENU_PROGRAM;
                return;
            }
        }
        if (pressed & BUTTON_MASK_RIGHT) {
            /* Advance to next page of SD:/PicoPlayer/ list */
            int relRow = (int) s_pp.listCursor - (int) s_pp.listScroll;
            if ((int) s_pp.listScroll + PP_LIST_VISIBLE < (int) s_pp.catalogCount) {
                s_pp.listScroll = (uint8_t) (s_pp.listScroll + PP_LIST_VISIBLE);
            } else {
                s_pp.listScroll = 0;
            }
            s_pp.listCursor = (uint8_t) (s_pp.listScroll + relRow);
            if (s_pp.listCursor >= s_pp.catalogCount) {
                s_pp.listCursor = (uint8_t) (s_pp.catalogCount - 1);
            }
        }

        if (s_pp.listCursor < s_pp.catalogCount) {
            uint8_t track = s_catalog[s_pp.listCursor].trackNum;
            s_pp.selTrack = track;

            if (pressed & BUTTON_MASK_X) {
                s_pp.trackClickIdx   = (int8_t) s_pp.listCursor;
                s_pp.trackClickTimer = 10;
                if (s_pp.browserMode) {
                    ppBrowserActivate((int) s_pp.listCursor);
                    return;
                } else if (s_pp.videoMode) {
                    ppVideoPlay((int) s_pp.listCursor);
                } else if (s_pp.program) {
                    ppToggleProgramTrack(track);
                } else {
                    ppShuffleSyncTrack(track);
                    ppPlayTrack(track);
                }
            }
        }
    } else if (s_pp.focus == PP_FOCUS_MENU) {
        int row = (s_pp.menuIndex >= PP_MENU_REPEAT) ? 1 : 0;
        int col = s_pp.menuIndex - (row ? PP_MENU_REPEAT : PP_MENU_CONTINUE);

        if (pressed & BUTTON_MASK_LEFT) {
            if (col == 0) {
                s_pp.focus          = PP_FOCUS_TRANSPORT;
                s_pp.transportIndex = row ? 6 : 5;
                return;
            }
            col--;
        }
        if (pressed & BUTTON_MASK_RIGHT) {
            if (col < 2) {
                col++;
            } else if (s_pp.catalogCount > 0) {
                s_pp.focus = PP_FOCUS_GRID;
                return;
            }
        }

        if (pressed & BUTTON_MASK_UP) {
            if (row) {
                row = 0;
            } else if (s_pp.catalogCount > 0) {
                s_pp.focus = PP_FOCUS_GRID;
                return;
            }
        }
        if (pressed & BUTTON_MASK_DOWN) {
            if (!row) row = 1;
        }

        s_pp.menuIndex = (uint8_t) ((row ? PP_MENU_REPEAT : PP_MENU_CONTINUE) + col);

        if (pressed & BUTTON_MASK_X) {
            ppActivateMenu();
        }
    }
}

static void ppHandleScopeInput(uint16_t pressed, uint16_t buttons) {
    static uint8_t s_scopeHoldL2 = 0;
    static uint8_t s_scopeHoldR2 = 0;

    /* BIOS scope controls (shell/scope.c scope_update/scope_poll_pad;
     * ptr_poll_input pad bits: LEFT 0x8000 RIGHT 0x2000 UP 0x1000
     * DOWN 0x4000 CIRCLE 0x20 CROSS 0x40 SQUARE 0x80 TRIANGLE 0x10,
     * SELECT press = 0x100 exit, START = 0x800 play/pause,
     * shoulders = prev/next/FF/REW):
     *   SELECT      : exit scope
     *   TRIANGLE(held): sgfx_set_hold(1) freeze trails
     *   LEFT/RIGHT  : sgfx_key_left/right (pattern -/+ mod 24)
     *   UP/DOWN     : sgfx_key_up/down (param_b -/+ , 0..8)
     *   CROSS+UP/DN : segurados, param_a += (pa>>5)+1 por frame (timer 60)
     *   SQUARE      : sgfx_key_square (level += 0x400)
     *   CIRCLE      : sgfx_key_circle (fade timer 0x23, random pattern)
     *   START       : play/pause   L1: restart track, again <1s = prev track; R1: next track
     *   L2/R2       : rewind / fast-forward scan (hold to scrub) */
    s_pp.scopeHold = (buttons & BUTTON_MASK_TRIANGLE) ? 1u : 0u;

    if (pressed & BUTTON_MASK_SELECT) {
        s_scopeHoldL2 = 0;
        s_scopeHoldR2 = 0;
        s_pp.scope = false;
        s_pp.hasPendingDisp = false;
        ppSetVideoMode(true, true);
        s_vis.bgDirty = true;
        s_vis.cursorSaved = false;
        return;
    }

    /* Cadeia else-if do scope_update da BIOS (prioridade entre teclas
     * pressionadas no mesmo frame): LEFT > RIGHT > UP > DOWN > CIRCLE. */
    if (pressed & BUTTON_MASK_LEFT) {
        s_pp.scopeMode = (uint8_t) ((s_pp.scopeMode + PP_SCOPE_PATTERNS - 1) % PP_SCOPE_PATTERNS);
    } else if (pressed & BUTTON_MASK_RIGHT) {
        s_pp.scopeMode = (uint8_t) ((s_pp.scopeMode + 1) % PP_SCOPE_PATTERNS);
    } else if ((pressed & BUTTON_MASK_UP) && !(buttons & BUTTON_MASK_X)) {
        if (s_pp.scopeParamB > 0) s_pp.scopeParamB--;
    } else if ((pressed & BUTTON_MASK_DOWN) && !(buttons & BUTTON_MASK_X)) {
        if (s_pp.scopeParamB < 8) s_pp.scopeParamB++;
    } else if (pressed & BUTTON_MASK_CIRCLE) {
        s_pp.scopeFadeTimer = 0x23;
    }

    /* Level-triggered (todo frame enquanto segurado), como na BIOS:
     * SQUARE soma 0x400 ao level por frame (matiz gira rapido segurando). */
    if (buttons & BUTTON_MASK_SQUARE) {
        s_pp.scopeLevel += 0x400u;
    }

    /* CROSS+DOWN / CROSS+UP segurados: set_auto(1) + key_*_cross por frame
     * (DOWN tem prioridade, else-if da BIOS). param_a += (pa>>5)+1 por frame. */
    if ((buttons & BUTTON_MASK_X) && (buttons & BUTTON_MASK_DOWN)) {
        int pa;
        s_pp.scopeAutoDir = -1;
        s_pp.scopeAutoTimer = 60;
        s_pp.scopeAuto = 1;
        pa = (int) s_pp.scopeParamA - (((int) s_pp.scopeParamA >> 5) + 1);
        s_pp.scopeParamA = (uint16_t) (pa < 0x10 ? 0x10 : pa);
    } else if ((buttons & BUTTON_MASK_X) && (buttons & BUTTON_MASK_UP)) {
        int pa;
        s_pp.scopeAutoDir = 1;
        s_pp.scopeAutoTimer = 60;
        s_pp.scopeAuto = 1;
        pa = (int) s_pp.scopeParamA + ((int) s_pp.scopeParamA >> 5) + 1;
        s_pp.scopeParamA = (uint16_t) (pa > 0x300 ? 0x300 : pa);
    }

    if (pressed & BUTTON_MASK_L1) {
        ppL1Back();
    }
    if (pressed & BUTTON_MASK_R1) {
        ppManualNext(1);
        ppSetSelection(s_pp.curTrack);
    }

    if (pressed & BUTTON_MASK_L2) {
        ppSeekRelative(-5);
        s_scopeHoldL2 = 20;
    } else if ((buttons & BUTTON_MASK_L2) && s_scopeHoldL2 > 0) {
        if (--s_scopeHoldL2 == 0) {
            ppSeekRelative(-5);
            s_scopeHoldL2 = 12;
        }
    } else {
        s_scopeHoldL2 = 0;
    }

    if (pressed & BUTTON_MASK_R2) {
        ppSeekRelative(5);
        s_scopeHoldR2 = 20;
    } else if ((buttons & BUTTON_MASK_R2) && s_scopeHoldR2 > 0) {
        if (--s_scopeHoldR2 == 0) {
            ppSeekRelative(5);
            s_scopeHoldR2 = 12;
        }
    } else {
        s_scopeHoldR2 = 0;
    }

    if (pressed & BUTTON_MASK_START) {
        if (s_pp.playing && !s_pp.paused) ppPause();
        else if (s_pp.paused) ppResume();
        else ppPlayTrack(s_pp.selTrack);
    }
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

/* Wire format matching include/pico_audio.h (110 bytes packed) */
typedef struct __attribute__((packed)) {
    char     title[36];
    char     artist[32];
    char     album[32];
    uint8_t  format;
    uint8_t  trackNum;
    uint16_t bitrateKbps;
    uint16_t sampleRateHz;
    uint32_t lengthSectors;
} PpWireTrack;

static uint8_t s_ppMetaSecBuf[2352] __attribute__((aligned(4)));
static uint32_t s_sdTrackLen[PP_MAX_TRACKS];

static bool ppLoadTrackArt(uint16_t trackIdx, uint8_t *dstBuf) {
    picoSendCommand(PICO_CMD_PICOPLAYER, (uint16_t)(PICO_PP_GET_ART_MASK | (trackIdx & 0x00FFu)));
    /* Mirror the game-cover loader (main.c): settle ~1 VBlank so the HC05
     * clocks the command and Core1 opens the .cov before the first read,
     * retry instead of aborting on the first INT5 timeout, and re-send
     * GET_ART on retries 12/24 in case the first command collided. */
    delayMicroseconds(20000);
    for (uint32_t part = 0; part < PP_ART_PARTS; part++) {
        bool ok = false;
        for (int retry = 0; retry < 36; retry++) {
            if (part == 0 && (retry == 12 || retry == 24)) {
                picoSendCommand(PICO_CMD_PICOPLAYER,
                                (uint16_t)(PICO_PP_GET_ART_MASK | (trackIdx & 0x00FFu)));
                delayMicroseconds(20000);
            }
            (void)getButtons(0, 0);
            memset(s_ppMetaSecBuf, 0, 32);
            startCDROMRead(PICO_LBA_PP_ART_BASE + part, s_ppMetaSecBuf, 1, 2340, true, true);
            if (waitingForInt5) {
                const uint8_t *hdr = s_ppMetaSecBuf + 12;
                if (memcmp(hdr, "PART", 4) == 0) {
                    uint16_t gotPart = (uint16_t)(hdr[4] | ((uint16_t)hdr[5] << 8));
                    if (gotPart == (uint16_t)part) {
                        memcpy(dstBuf + part * PP_ART_PART_BYTES, hdr + 6, PP_ART_PART_BYTES);
                        ok = true;
                        break;
                    }
                }
                /* DEAD (art not open yet) and stale sectors just retry. */
            }
            delayMicroseconds(4000);
        }
        if (!ok) return false;
    }
    return true;
}

static uint16_t ppLoadSdCatalog(void) {
    uint8_t trackArtGroup[PP_MAX_TRACKS];
    memset(trackArtGroup, 0, sizeof(trackArtGroup));
    ppArtFree();

    s_ppSdMounted = false;
    s_pp.catalogCount = 0;

    picoSendCommand(PICO_CMD_PICOPLAYER, PICO_PP_SCAN_SD);

    uint16_t totalTracks = 0;
    bool gotHeader = false;
    int int5Errors = 0;
    int nonPicoReads = 0;

    for (int retry = 0; retry < 200; retry++) {
        memset(s_ppMetaSecBuf, 0, sizeof(s_ppMetaSecBuf));
        startCDROMRead(PICO_LBA_PP_META_BASE, s_ppMetaSecBuf, 1, 2340, true, true);
        if (!waitingForInt5) {
            if (++int5Errors >= 3) {
                picoSendCommand(PICO_CMD_NONE, 0);
                return 0;
            }
            continue;
        }
        const uint8_t *hdr = s_ppMetaSecBuf + 12;
        if (memcmp(hdr, "PPA1", 4) == 0) {
            totalTracks = (uint16_t)(hdr[4] | ((uint16_t)hdr[5] << 8));
            if (totalTracks > PP_MAX_TRACKS) totalTracks = PP_MAX_TRACKS;
            gotHeader = true;
            break;
        }
        /* While scanning, PicoStation returns all-zero padding at LBA 350.
         * Non-zero, non-"PPA1" data means a real game/emulator disc without
         * PicoStation firmware — bail out immediately instead of polling 200x. */
        if ((hdr[0] | hdr[1] | hdr[2] | hdr[3]) != 0u) {
            if (++nonPicoReads >= 3) {
                picoSendCommand(PICO_CMD_NONE, 0);
                return 0;
            }
        }
        delayMicroseconds(20000);
        (void)getButtons(0, 0); /* Keep BlueRetro SPI bus alive during SD scan */
    }

    if (!gotHeader || totalTracks == 0) {
        picoSendCommand(PICO_CMD_NONE, 0);
        return 0;
    }

    bool anyArt = false;
    uint16_t pages = (uint16_t)((totalTracks + 15u) / 16u);
    for (uint16_t p = 0; p < pages; p++) {
        if (p > 0) {
            bool ok = false;
            for (int r = 0; r < 15; r++) {
                memset(s_ppMetaSecBuf, 0, sizeof(s_ppMetaSecBuf));
                startCDROMRead(PICO_LBA_PP_META_BASE + p, s_ppMetaSecBuf, 1, 2340, true, true);
                if (waitingForInt5 && memcmp(s_ppMetaSecBuf + 12, "PPA1", 4) == 0) {
                    ok = true;
                    break;
                }
                delayMicroseconds(5000);
            }
            if (!ok) break;
        }

        const uint8_t *hdr = s_ppMetaSecBuf + 12;
        uint16_t count = (uint16_t)(hdr[8] | ((uint16_t)hdr[9] << 8));
        if (count > 16u) count = 16u;
        const PpWireTrack *wt = (const PpWireTrack *)(hdr + 12);
        for (uint16_t i = 0; i < count && s_pp.catalogCount < PP_MAX_TRACKS; i++) {
            uint16_t catIdx = s_pp.catalogCount++;
            PpTrackMeta *m = &s_catalog[catIdx];
            memset(m, 0, sizeof(*m));
            ppCopyStr(m->title,  sizeof(m->title),  wt[i].title);
            ppCopyStr(m->artist, sizeof(m->artist), wt[i].artist);
            ppCopyStr(m->album,  sizeof(m->album),  wt[i].album);
            uint8_t grp = (uint8_t)wt[i].artist[31];
            if (grp == 0 && (wt[i].format & 0x80u) != 0) grp = 1;
            trackArtGroup[catIdx] = grp;
            if (grp != 0) anyArt = true;
            m->format       = (uint8_t)(wt[i].format & 0x7Fu);
            m->bitrateKbps  = wt[i].bitrateKbps;
            m->sampleRateHz = wt[i].sampleRateHz;
            m->trackNum     = wt[i].trackNum;
            s_sdTrackLen[catIdx] = wt[i].lengthSectors;
        }
    }

    /* Preload unique .cov album art into PS1 RAM BEFORE mounting the virtual
     * Audio CD. Tracks sharing an artGroup (2..254 from index.pp or cover.cov)
     * transfer the cover ONCE — making album startup up to 6x faster! */
    if (anyArt && s_pp.catalogCount > 0) {
        int8_t groupSlot[256];
        memset(groupSlot, -1, sizeof(groupSlot));
        for (uint16_t i = 0; i < s_pp.catalogCount; i++) {
            (void)getButtons(0, 0); /* Prevent BlueRetro 3s idle reset during cover preload */
            uint8_t grp = trackArtGroup[i];
            if (grp == 0) continue;
            if (grp >= 2u && groupSlot[grp] >= 0) {
                s_trackArtSlot[i] = groupSlot[grp];
                continue;
            }
            if (!ppLoadTrackArt(i, s_artTmp)) continue;

            int8_t matched = -1;
            for (uint8_t s = 0; s < s_artSlotCount; s++) {
                if (memcmp(s_artSlots[s], s_artTmp, 16896u) == 0) {
                    matched = (int8_t)s;
                    break;
                }
            }
            if (matched >= 0) {
                s_trackArtSlot[i] = matched;
            } else if (s_artSlotCount < PP_ART_MAX_SLOTS) {
                /* Per-slot 17 KB alloc: a single 406 KB cache malloc fails
                 * because fileDataBuffer (~1,06 MB) dominates the PS1 heap. */
                uint8_t *slotBuf = (uint8_t *)malloc(PP_ART_RAW_BYTES);
                if (slotBuf) {
                    memcpy(slotBuf, s_artTmp, PP_ART_RAW_BYTES);
                    s_artSlots[s_artSlotCount] = slotBuf;
                    s_trackArtSlot[i] = (int8_t)s_artSlotCount++;
                }
            }
            if (grp >= 2u && s_trackArtSlot[i] >= 0) {
                groupSlot[grp] = s_trackArtSlot[i];
            }
        }
        if (s_artSlotCount == 0) {
            ppArtFree();
        }
    }

    if (s_pp.catalogCount > 0) {
        picoSendCommand(PICO_CMD_PICOPLAYER, PICO_PP_MOUNT_SD);
        delayMicroseconds(120000);
        updateCDROM_TOC();
        s_ppSdMounted = true;
    } else {
        picoSendCommand(PICO_CMD_NONE, 0);
    }
    return s_pp.catalogCount;
}

/* ========================================================================= */
/* Game Video (STR/MDEC) & SD Media/Game Browser                             */
/* ========================================================================= */

static void ppStripExtensionCopy(char *dst, size_t dstSize, const char *src) {
    if (!dst || dstSize == 0u) return;
    size_t n = 0;
    while (src && src[n] && n + 1u < dstSize) {
        char c = src[n];
        if (c >= 'a' && c <= 'z') c = (char) (c - ('a' - 'A'));
        dst[n++] = c;
    }
    dst[n] = '\0';
    if (n >= 4u && strcmp(dst + n - 4u, ".CUE") == 0) {
        dst[n - 4u] = '\0';
    }
}

/* Devolve o ID do memory card ao proprio PicoMenu ("PICO-00001", o mesmo
 * do startup em main.c) quando a imagem de jogo montada p/ videos sai. */
static void ppRestorePicoCardId(void) {
    if (s_ppGameMounted) {
        sendGameID("PICO-00001", 0x03u);
    }
}

static void ppUnmountToMenuMode(void) {
    ppMdecStop();
    if (!s_pp.videoMode) {
        if (ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
            ppWaitInt2(250);
        }
    }
    ppAudioEnable(false);
    cdromBusy = false;
    initCDROM();

    if (s_ppSdMounted || s_ppGameMounted) {
        uint8_t session = 1;
        picoSendCommand(PICO_CMD_PICOPLAYER, PICO_PP_EXIT);
        delayMicroseconds(80000);
        if (ppCommand(CDROM_CMD_INIT, NULL, 0)) {
            ppWaitInt2(1000);
        }
        if (ppCommand(CDROM_CMD_SETSESSION, &session, sizeof(session))) {
            ppWaitInt2(2000);
        }
        ppCommand(CDROM_CMD_NOP, NULL, 0);
        delayMicroseconds(50000);
        ppRestorePicoCardId();
        s_ppSdMounted   = false;
        s_ppGameMounted = false;
    }
    cdromBusy = false;
    vblank = false;
}

static void ppVideoPlay(int videoIdx) {
    if (!s_pp.videoMode || s_videoCount <= 0) return;
    if (videoIdx < 0) videoIdx = s_videoCount - 1;
    if (videoIdx >= s_videoCount) videoIdx = 0;

    const PpVideoEntry *v = &s_videos[videoIdx];
    s_pp.curTrack   = (uint8_t) (videoIdx + 1);
    s_pp.selTrack   = s_pp.curTrack;
    s_pp.listCursor = (uint8_t) videoIdx;
    if (s_pp.listCursor < s_pp.listScroll) {
        s_pp.listScroll = s_pp.listCursor;
    } else if ((int) s_pp.listCursor >= (int) s_pp.listScroll + PP_LIST_VISIBLE) {
        s_pp.listScroll = (uint8_t) (s_pp.listCursor - PP_LIST_VISIBLE + 1);
    }

    s_pp.posFrame = 0;
    s_pp.tickAcc  = 0;
    s_pp.paused   = false;
    ppMdecSetCurrentLabel(v->name);
    if (ppMdecPlay(v->lba, v->sectors, v->width, v->height, v->totalFrames)) {
        s_pp.playing  = true;
        s_videoLastVb = g_vblankCounter;
        if (ppMdecIsFullscreen()) {
            /* Show filename badge in top-left corner for 3 seconds when
             * switching videos while already in Fullscreen mode */
            ppMdecShowFsOsd(v->name, (int) s_pp.fps * 3);
        }
    } else {
        s_pp.playing = false;
        {
            /* Manual format: this bare-metal TU has no snprintf. */
            char err[36];
            const char *pre = ppText(PP_TXT_READERR);
            size_t ei = 0;
            while (pre[ei] && ei < sizeof(err) - 2) { err[ei] = pre[ei]; ei++; }
            {
                int code = ppMdecLastError();
                err[ei++] = (char) ('0' + (code >= 0 && code <= 9 ? code : 9));
            }
            err[ei] = '\0';
            ppToast(err);
        }
    }
}

static void ppVideoStop(void) {
    if (!s_pp.videoMode) return;
    if (ppMdecIsFullscreen()) {
        ppMdecSetFullscreen(false);
        s_vis.bgDirty = true;
    }
    ppMdecStop();
    s_pp.playing  = false;
    s_pp.paused   = false;
    s_pp.posFrame = 0;
}

static void ppVideoPause(void) {
    if (!s_pp.videoMode || !s_pp.playing || s_pp.paused) return;
    ppMdecPause();
    s_pp.paused  = ppMdecIsPaused();
    s_pp.playing = ppMdecIsPlaying();
#if PP_MDEC_DEBUG_OSD
    /* PiP has no FS OSD box: surface the same instrumentation via toast. */
    if (!ppMdecIsFullscreen()) {
        char dbg[36];
        if (ppMdecDbgStatsPip(dbg, sizeof(dbg))) {
            ppToast(dbg);
        }
    }
#endif
}

static void ppVideoResume(void) {
    if (!s_pp.videoMode || !s_pp.playing || !s_pp.paused) return;
    ppMdecResume();
    s_pp.paused   = ppMdecIsPaused();
    s_pp.playing  = ppMdecIsPlaying();
    s_videoLastVb = g_vblankCounter;
    if (s_pp.playing && !s_pp.paused && ppMdecIsFullscreen() &&
        s_pp.curTrack >= 1 && (int) s_pp.curTrack <= s_videoCount) {
        ppMdecShowFsOsd(s_videos[s_pp.curTrack - 1].name, (int) s_pp.fps * 3);
    }
}

static void ppVideoStep(int delta) {
    if (!s_pp.videoMode || s_videoCount <= 0) return;
    int cur = (int) s_pp.curTrack - 1;
    if (cur < 0 || cur >= s_videoCount) cur = 0;
    int next = (cur + delta + s_videoCount) % s_videoCount;
    ppVideoPlay(next);
}

static void ppVideoToggleFullscreen(void) {
    if (!s_pp.videoMode) return;
    bool nextFs = !ppMdecIsFullscreen();
    if (ppMdecSetFullscreen(nextFs)) {
        if (!nextFs) {
            /* Returned to 640x480i shell: redraw background cleanly */
            s_vis.bgDirty = true;
        }
    }
}

static void ppHandleVideoFullscreenInput(uint16_t pressed) {
    if (pressed & (BUTTON_MASK_SELECT | BUTTON_MASK_CIRCLE)) {
        ppVideoToggleFullscreen();
        return;
    }
    if (pressed & (BUTTON_MASK_START | BUTTON_MASK_X)) {
        if (s_pp.playing && !s_pp.paused) ppVideoPause();
        else if (s_pp.paused) ppVideoResume();
        else ppVideoPlay((int) s_pp.curTrack - 1);
        return;
    }
    if (pressed & BUTTON_MASK_L1) {
        ppVideoStep(-1);
        return;
    }
    if (pressed & BUTTON_MASK_R1) {
        ppVideoStep(1);
        return;
    }
}

static void ppPopulateVideoCatalog(void) {
    s_pp.catalogCount = (uint8_t) s_videoCount;
    s_pp.firstTrack   = 1;
    s_pp.lastTrack    = (uint8_t) s_videoCount;
    s_pp.tocValid     = (s_videoCount > 0);
    s_pp.dataDisc     = false;

    uint32_t total = 0;
    for (int i = 0; i < s_videoCount; i++) {
        PpTrackMeta *m = &s_catalog[i];
        memset(m, 0, sizeof(*m));
        strncpy(m->title, s_videos[i].name, sizeof(m->title) - 1u);
        strncpy(m->artist, s_videos[i].dir, sizeof(m->artist) - 1u);
        strncpy(m->album, s_gameTitle, sizeof(m->album) - 1u);
        m->format       = PP_FMT_STR;
        m->trackNum     = (uint8_t) (i + 1);
        m->bitrateKbps  = s_videos[i].width;
        m->sampleRateHz = s_videos[i].height;

        /* Exact 2x CD-ROM duration in 75Hz CD frames: 150 sectors/s == 2 sectors/frame */
        uint32_t lenF = s_videos[i].sectors / 2u;
        if (lenF == 0u) lenF = (uint32_t) s_videos[i].totalFrames * 5u;
        if (lenF == 0u) lenF = 75u;
        s_pp.startFrame[i + 1]  = 150u;
        s_pp.lengthFrame[i + 1] = lenF;
        s_pp.dataTrack[i + 1]   = false;
        total += lenF;
    }
    s_pp.discEndFrame = total;
    s_pp.curTrack     = (s_videoCount > 0) ? 1 : 0;
    s_pp.selTrack     = s_pp.curTrack;
    s_pp.listCursor   = 0;
    s_pp.listScroll   = 0;
    s_pp.posFrame     = 0;
    s_pp.playing      = false;
    s_pp.paused       = false;
    s_pp.focus        = (s_videoCount > 0) ? PP_FOCUS_GRID : PP_FOCUS_MENU;
}

extern void pmDrawLoadingProgress(const char *title, int current, int total, int found);
extern DMAChain *pmGetScratchChain(void);
extern void pmModalAnimStop(void);

static void ppScanProgressMenuCb(int probed, int total, int found) {
    pmDrawLoadingProgress("PicoPlayer", probed, total, found);
}

static void ppScanProgressPlayerCb(int probed, int total, int found) {
    /* Render a live PU-20 progress bar directly inside the 640x480i info panel
     * (111,161,238,126) with unlockFB=true using main's scratch DMAChain.
     * Only draw the outer panel once (probed==0 || total==0); subsequent ticks
     * update ONLY the bar fill + counter row on VBlank -> ZERO flicker! */
    DMAChain *ch = pmGetScratchChain();
    if (!ch) return;
    waitForDMADone();
    waitForGP0Ready();
    ch->nextPacket = ch->data;

    uint32_t *setup = allocatePacket(ch, 4);
    setup[0] = gp0_texpage(0, false, true);
    setup[1] = gp0_fbOffset1(0, 0);
    setup[2] = gp0_fbOffset2(639, 479);
    setup[3] = gp0_fbOrigin(0, 0);

    /* Cores seguem a skin ativa: no Prata o modal e claro e plano (cinza
     * sem quadrados p/ ler o texto); no PU-20 mantem o escuro clasico. */
    const PpSkinPalette *sk = ppSkinCurrent();
    Pu20Rgb panelBg, border, colSpec, colArt, barBg, barFill;
    if (ppSkinIsPrata()) {
        panelBg = sk->panelTop;
        border  = sk->edgeLo;
        colSpec = sk->ink;
        colArt  = sk->inkDim;
        barBg   = sk->trackEmpty;
        barFill = sk->accent;
    } else {
        panelBg = (Pu20Rgb){  10,  14,  52 };
        border  = (Pu20Rgb){  96, 108, 216 };
        colSpec = (Pu20Rgb){ 255, 240,  96 };
        colArt  = (Pu20Rgb){ 184, 224, 255 };
        barBg   = (Pu20Rgb){  14,  18,  56 };
        barFill = (Pu20Rgb){  64, 210, 255 };
    }

    int bx = 123, by = 206, bw = 214, bh = 16;
    if (probed == 0 || total == 0) {
        ppSolid(ch, 109, 159, 242, 2, border);
        ppSolid(ch, 109, 287, 242, 2, border);
        ppSolid(ch, 109, 159, 2, 130, border);
        ppSolid(ch, 349, 159, 2, 130, border);
        ppSolid(ch, 111, 161, 238, 126, panelBg);
        pu20DrawFontClippedClean(ch, 0, 118, 168, 342, ppText(PP_TXT_SCAN), colSpec);
        ppSolid(ch, 115, 184, 230, 1, border);
        ppSolid(ch, bx, by, bw, bh, border);
        ppSolid(ch, bx + 1, by + 1, bw - 2, bh - 2, barBg);
    }

    int fillW = 0;
    if (total > 0 && probed > 0) {
        int clamped = (probed > total) ? total : probed;
        fillW = ((bw - 4) * clamped) / total;
    }
    if (fillW > 0) {
        ppSolid(ch, bx + 2, by + 2, fillW, bh - 4, barFill);
    }
    if (fillW < bw - 4) {
        ppSolid(ch, bx + 2 + fillW, by + 2, (bw - 4) - fillW, bh - 4, barBg);
    }

    /* Update only the narrow counter text strip (no full-panel wipe!) */
    ppSolid(ch, 116, 234, 228, 22, panelBg);
    char line[40];
    if (total > 0) {
        char a[8], b[8], c[8];
        ppFormatUint(a, (uint32_t) probed);
        ppFormatUint(b, (uint32_t) total);
        ppFormatUint(c, (uint32_t) found);
        line[0] = '\0';
        strcat(line, a);
        strcat(line, "/");
        strcat(line, b);
        strcat(line, "   ");
        strcat(line, c);
        strcat(line, ppText(PP_TXT_VIDEOS));
    } else {
        strcpy(line, ppText(PP_TXT_TABLE));
    }
    pu20DrawFontClean(ch, 0, 230 - pu20FontWidth(0, line) / 2, 238, line, colArt);

    *(ch->nextPacket) = gp0_endTag(0);
    vblank = false;
    while (!vblank) {
        __asm__ volatile("");
    }
    vblank = false;
    sendLinkedList(ch->data);
    waitForDMADone();
    waitForGP0Ready();
}

static void ppMountGameAndScan(uint16_t rawFileIdx, const char *displayName,
                               PpIsoScanProgressCb progressCb) {
    ppMdecStop();
    ppArtFree();
    if (progressCb) progressCb(0, 0, 0);

    /* Send MOUNT_FILE to RP2040 while in menu_active==true; bit 15 tells firmware
       NOT to overwrite lastgame.txt since this is just inspecting FMVs in PicoPlayer. */
    picoSendCommand(PICO_CMD_MOUNT_FILE, (uint16_t)(rawFileIdx | 0x8000u));
    delayMicroseconds(180000);

    cdromBusy = false;
    initCDROM();
    if (ppCommand(CDROM_CMD_INIT, NULL, 0)) {
        ppWaitInt2(1200);
    }
    uint8_t session = 1;
    if (ppCommand(CDROM_CMD_SETSESSION, &session, sizeof(session))) {
        ppWaitInt2(2000);
    }
    ppCommand(CDROM_CMD_NOP, NULL, 0);
    delayMicroseconds(60000);

    s_ppGameMounted = true;
    s_ppSdMounted   = false;
    vblank = false;

    /* Memory card pelo ID do jogo montado: reset no meio do video boota
     * o jogo com o card dele; SAIR/unmount devolve "PICO-00001". */
    {
        char bootId[32];
        char canonId[64];
        if (ppIsoReadBootId(bootId, sizeof(bootId))) {
            if (pmFormatCanonicalGameId(bootId, canonId, sizeof(canonId))) {
                sendGameID(canonId, 0x03u);
            } else {
                sendGameID(bootId, 0x03u);
            }
        }
    }

    char volId[40];
    volId[0] = '\0';
    int found = ppIsoScanVideos(s_videos, PP_MAX_VIDEOS, volId, sizeof(volId), progressCb);
    s_videoCount = (found > 0) ? found : 0;

    if (displayName && displayName[0]) {
        ppStripExtensionCopy(s_gameTitle, sizeof(s_gameTitle), displayName);
    } else if (volId[0]) {
        strncpy(s_gameTitle, volId, sizeof(s_gameTitle) - 1u);
        s_gameTitle[sizeof(s_gameTitle) - 1u] = '\0';
    } else {
        strcpy(s_gameTitle, ppText(PP_TXT_GAMEDISC));
    }

    s_pp.videoMode   = true;
    s_pp.browserMode = false;
    s_pp.scope       = false;
    s_pp.keypad      = false;
    ppPopulateVideoCatalog();

    if (s_videoCount > 0) {
        ppMdecInit();
        char msg[24];
        char nStr[8];
        ppFormatUint(nStr, (uint32_t) s_videoCount);
        msg[0] = '\0';
        strcat(msg, nStr);
        strcat(msg, ppText(PP_TXT_STRVIDEOS));
        ppToast(msg);
    } else {
        ppToast(ppText(PP_TXT_NOSTR));
    }
    s_vis.bgDirty = true;
}

static void ppPopulateBrowserFromFileManager(uint16_t rawCount) {
    int out = 0;

    bool noSd = !pmSysInfoIsSdPresent();
    if (!noSd && s_browserDepth == 0 && rawCount == 1) {
        fileData *fd0 = file_manager_get_file_data(0);
        if (fd0 && strcmp(fd0->filename, "No SD Card") == 0) {
            noSd = true;
        }
    }
    s_browserNoSd = noSd;
    if (noSd) {
        s_pp.catalogCount = 0;
        s_pp.firstTrack   = 0;
        s_pp.lastTrack    = 0;
        s_pp.tocValid     = false;
        s_pp.curTrack     = 0;
        s_pp.selTrack     = 0;
        s_pp.listCursor   = 0;
        s_pp.listScroll   = 0;
        s_pp.focus        = PP_FOCUS_MENU;
        s_pp.menuIndex    = PP_MENU_CONTINUE;
        return;
    }

    if (s_browserDepth == 0) {
        /* Slot 0 on root: jump straight back to SD:/PicoPlayer/ Music */
        PpTrackMeta *m = &s_catalog[out];
        memset(m, 0, sizeof(*m));
        strcpy(m->title, ppText(PP_TXT_MUSICDIR));
        m->format   = PP_FMT_MP3;
        m->trackNum = (uint8_t) (out + 1);
        s_browserRawIdx[out] = 0xFFFFu;
        s_browserType[out]   = 2u; /* SD Music shortcut */
        out++;
    } else {
        PpTrackMeta *m = &s_catalog[out];
        memset(m, 0, sizeof(*m));
        strcpy(m->title, ppText(PP_TXT_UP));
        m->format   = PP_FMT_DIR;
        m->trackNum = (uint8_t) (out + 1);
        s_browserRawIdx[out] = 0xFFFFu;
        s_browserType[out]   = 3u; /* Parent directory */
        out++;
    }

    for (uint16_t i = 0; i < rawCount && out < PP_MAX_TRACKS; i++) {
        fileData *fd = file_manager_get_file_data(i);
        uint16_t raw = file_manager_get_file_index(i);
        if (!fd) continue;
        if (strcmp(fd->filename, "No SD Card") == 0) continue;

        /* Skip PicoPlayer audio folder in game browser (already at slot 0) */
        if (s_browserDepth == 0 && fd->flag == 1 &&
            (strcmp(fd->filename, "PicoPlayer") == 0 ||
             strcmp(fd->filename, "PICOPLAYER") == 0)) {
            continue;
        }

        PpTrackMeta *m = &s_catalog[out];
        memset(m, 0, sizeof(*m));
        ppStripExtensionCopy(m->title, sizeof(m->title), fd->filename);
        m->format   = (fd->flag == 1) ? PP_FMT_DIR : PP_FMT_CUE;
        m->trackNum = (uint8_t) (out + 1);
        s_browserRawIdx[out] = raw;
        s_browserType[out]   = (fd->flag == 1) ? 1u : 0u;
        out++;
    }

    s_pp.catalogCount = (uint8_t) out;
    s_pp.firstTrack   = 1;
    s_pp.lastTrack    = (uint8_t) out;
    s_pp.tocValid     = false;
    s_pp.curTrack     = 0;
    s_pp.selTrack     = 1;
    s_pp.listCursor   = 0;
    s_pp.listScroll   = 0;
    s_pp.focus        = (out > 0) ? PP_FOCUS_GRID : PP_FOCUS_MENU;
}

static void ppSwitchToSdMusic(void) {
    ppMdecShutdown();
    s_browserNoSd    = false;
    s_pp.videoMode   = false;
    s_pp.browserMode = false;
    s_pp.playing     = false;
    s_pp.paused      = false;
    s_videoCount     = 0;

    uint16_t sdCount = ppLoadSdCatalog();
    if (sdCount > 0) {
        uint32_t total = 150u;
        s_pp.firstTrack = 1;
        s_pp.lastTrack  = (uint8_t) sdCount;
        for (uint16_t i = 0; i < sdCount; i++) {
            uint8_t t = (uint8_t) (i + 1);
            uint32_t len = s_sdTrackLen[i] ? s_sdTrackLen[i] : (75u * 180u);
            s_pp.startFrame[t]  = 150u;
            s_pp.lengthFrame[t] = len;
            s_pp.dataTrack[t]   = false;
            total += len;
        }
        s_pp.discEndFrame = total;
        s_pp.tocValid     = true;
        s_pp.dataDisc     = false;
        s_pp.selTrack     = 1;
        s_pp.curTrack     = 1;
        s_pp.listCursor   = 0;
        s_pp.listScroll   = 0;
        s_pp.focus        = PP_FOCUS_GRID;
        for (int t = 1; t <= (int) sdCount; t++) s_pp.programmed[t] = true;
        ppProgramRebuild();
    } else {
        s_pp.catalogCount = 0;
        s_pp.tocValid     = false;
        s_pp.curTrack     = 0;
        s_pp.selTrack     = 0;
        s_pp.focus        = PP_FOCUS_MENU;
        s_pp.menuIndex    = PP_MENU_CONTINUE;
    }
    ppAudioEnable(false);
    s_vis.bgDirty = true;
}

static void ppOpenMediaBrowser(void) {
    s_prevWasVideoMode = s_pp.videoMode;
    ppMdecShutdown();
    ppArtFree();
    ppUnmountToMenuMode();

    s_browserDepth = 0;
    uint16_t cnt = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
    s_pp.videoMode   = false;
    s_pp.browserMode = true;
    s_pp.playing     = false;
    s_pp.paused      = false;
    s_pp.keypad      = false;
    ppPopulateBrowserFromFileManager(cnt);
    if (s_browserNoSd) {
        ppToast(ppText(PP_TXT_NOSD));
    } else {
        ppToast(ppText(PP_TXT_PICK));
    }
    s_vis.bgDirty = true;
}

static void ppBrowserActivate(int itemIdx) {
    if (!s_pp.browserMode || itemIdx < 0 || itemIdx >= (int) s_pp.catalogCount) return;
    uint8_t  type = s_browserType[itemIdx];
    uint16_t raw  = s_browserRawIdx[itemIdx];

    if (type == 2u) {
        /* Switch back to SD:/PicoPlayer/ Music */
        ppSwitchToSdMusic();
    } else if (type == 3u) {
        /* Parent folder */
        ppBrowserBack();
    } else if (type == 1u) {
        /* Enter subdirectory */
        if (s_browserDepth < 16u) s_browserDepth++;
        uint16_t cnt = pmLoadDirectoryListing(PICO_CMD_GOTO_DIRECTORY, raw);
        ppPopulateBrowserFromFileManager(cnt);
        s_vis.bgDirty = true;
    } else {
        /* Mount .cue game image and scan STR movies! */
        char labelCopy[40];
        strncpy(labelCopy, s_catalog[itemIdx].title, sizeof(labelCopy) - 1u);
        labelCopy[sizeof(labelCopy) - 1u] = '\0';
        ppMountGameAndScan(raw, labelCopy, ppScanProgressPlayerCb);
    }
}

static void ppBrowserBack(void) {
    if (!s_pp.browserMode) return;
    if (s_browserDepth > 0u) {
        s_browserDepth--;
        uint16_t cnt = pmLoadDirectoryListing(PICO_CMD_GOTO_PARENT, 0);
        ppPopulateBrowserFromFileManager(cnt);
        s_vis.bgDirty = true;
    } else {
        /* Already at root: return cleanly to SD Music mode */
        (void) s_prevWasVideoMode;
        ppSwitchToSdMusic();
    }
}

void picoplayer_enter_game_video(uint16_t rawFileIndex, const char *gameLabel) {
    if (s_pp.active) return;

    memset(&s_pp, 0, sizeof(s_pp));
    memset(&s_vis, 0, sizeof(s_vis));
    s_vis.bgDirty = true;

    s_pp.active         = true;
    s_pp.lidOpened      = false;
    s_browserNoSd       = false;
    s_pp.fps            = ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) ==
                           GP1_STAT_FB_MODE_PAL) ? 50 : 60;
    s_pp.focus          = PP_FOCUS_GRID;
    s_pp.transportIndex = 2;
    s_pp.repeatMode     = PP_REPEAT_OFF;
    s_pp.rng            = 0x13579BDFu;
    s_pp.discAngle      = 300;
    s_ppSdMounted       = false;
    s_ppGameMounted     = false;
    s_videoCount        = 0;

    /* Keep PicoMenu loading modal visible with live progress bar while mounting & scanning */
    ppMountGameAndScan(rawFileIndex, gameLabel, ppScanProgressMenuCb);

    /* Stop the 320x240 modal engine BEFORE switching to 640x480i so cdrom.c
     * waits cannot draw the modal over the 640x480 VRAM/fbOffset! */
    pmModalAnimStop();

    /* Switch cleanly to 640x480i and upload PU-20 textures (~10 ms blanked) */
    waitForDMADone();
    waitForGP0Ready();
    GPU_GP1 = gp1_dispBlank(true);
    ppVramClear(0, 0, 640, 480, 0, 0, 32);

    pu20SkinInit();
    pu20SkinUploadAssets();

    ppSetVideoMode(true, false);
    GPU_GP1 = gp1_dispBlank(false);
}

void picoplayer_enter(void) {
    if (s_pp.active) return;

    memset(&s_pp, 0, sizeof(s_pp));
    memset(&s_vis, 0, sizeof(s_vis));
    s_vis.bgDirty = true;

    s_pp.active         = true;
    s_pp.lidOpened      = false;
    s_browserNoSd       = false;
    s_pp.fps            = ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) ==
                           GP1_STAT_FB_MODE_PAL) ? 50 : 60;
    s_pp.focus          = PP_FOCUS_MENU;
    s_pp.gridIndex      = 0;
    s_pp.menuIndex      = PP_MENU_TIME;
    s_pp.transportIndex = 2; /* PLAY */
    s_pp.keypad         = false;
    s_pp.entry          = 0;
    s_pp.entryCount     = 0;
    s_pp.selTrack       = 1;
    s_pp.curTrack       = 1;
    s_pp.repeatMode     = PP_REPEAT_OFF;
    s_pp.timeMode       = 0;
    s_pp.scope           = false;
    s_pp.scopeMode       = 0;
    s_pp.scopeParamA     = 0x100;  /* sgfx .data default param_a */
    s_pp.scopeParamB     = 0;
    s_pp.scopeLevel      = 0;
    s_pp.scopeFade       = 0xFF00; /* cleared (set_hold idle state) */
    s_pp.scopeAutoDir    = 1;
    s_pp.scopeTrails     = true;
    s_pp.scopeFrame      = 0;
    s_pp.scopePhase      = 0;
    s_pp.rng            = 0x13579BDFu;
    s_pp.discAngle      = 300;

    /* Keep the PicoMenu "Aguarde, carregando..." screen visible on TV while
     * scanning SD:/PicoPlayer/, preloading album art and reading the virtual TOC! */
    uint16_t sdCount = ppLoadSdCatalog();

    if (sdCount == 0) {
        for (int attempt = 0; attempt < 8 && !s_pp.tocValid; attempt++) {
            if (ppReadToc()) {
                s_pp.tocValid = true;
            } else {
                delayMicroseconds(50000);
            }
        }
    }

    /* Stop the 320x240 modal engine BEFORE switching to 640x480i so
     * ppProbeDataTrack1()/ppIsoScanVideos() cdrom waits cannot draw the
     * modal over the 640x480 VRAM/fbOffset! */
    pmModalAnimStop();

    /* Now switch cleanly to 640x480i and upload PU-20 textures (~10 ms blanked) */
    waitForDMADone();
    waitForGP0Ready();
    GPU_GP1 = gp1_dispBlank(true);
    ppVramClear(0, 0, 640, 480, 0, 0, 32);

    pu20SkinInit();
    pu20SkinUploadAssets();

    ppSetVideoMode(true, false);

    /* For SD:/PicoPlayer/, every track streams from 00:02:00 (frame 150) via
     * PICO_PP_SELECT_TRACK_MASK on a single 73:00 virtual Red Book track —
     * unlimited total playlist length, zero >79:59 HC05 errors, instant seek! */
    if (sdCount > 0) {
        uint32_t total = 150u;
        s_pp.firstTrack = 1;
        s_pp.lastTrack  = (uint8_t) sdCount;
        for (uint16_t i = 0; i < sdCount; i++) {
            uint8_t t = (uint8_t)(i + 1);
            uint32_t len = s_sdTrackLen[i] ? s_sdTrackLen[i] : (75u * 180u);
            s_pp.startFrame[t]  = 150u;
            s_pp.lengthFrame[t] = len;
            s_pp.dataTrack[t]   = false;
            total += len;
        }
        s_pp.discEndFrame = total;
        s_pp.tocValid = true;
    }

    if (s_pp.tocValid) {
        if (sdCount == 0) {
            s_pp.dataDisc = ppProbeDataTrack1();
            if (s_pp.dataDisc) {
                s_pp.dataTrack[s_pp.firstTrack] = true;
            }
        } else {
            s_pp.dataDisc = false;
        }

        if (ppHasAudioTracks()) {
            uint8_t firstAudio = s_pp.firstTrack;
            if (s_pp.dataTrack[firstAudio]) {
                firstAudio = ppNextAudio(firstAudio, 1);
            }

            if (sdCount == 0) {
                ppBuildCatalog();
            }
            s_pp.selTrack = firstAudio;
            s_pp.curTrack = firstAudio;
            s_pp.focus    = PP_FOCUS_GRID;
            ppSetSelection(firstAudio);

            for (int t = s_pp.firstTrack; t <= s_pp.lastTrack; t++) {
                s_pp.programmed[t] = !s_pp.dataTrack[t];
            }
            ppProgramRebuild();
        } else {
            /* Data-only disc with no SD:/PicoPlayer/ tracks: check for STR/FMV movies! */
            char volId[36];
            volId[0] = '\0';
            int discVids = s_pp.dataDisc
                               ? ppIsoScanVideos(s_videos, PP_MAX_VIDEOS, volId, sizeof(volId), NULL)
                               : 0;
            if (discVids > 0) {
                s_videoCount     = discVids;
                s_pp.videoMode   = true;
                s_pp.browserMode = false;
                if (volId[0]) {
                    strncpy(s_gameTitle, volId, sizeof(s_gameTitle) - 1u);
                    s_gameTitle[sizeof(s_gameTitle) - 1u] = '\0';
                } else {
                    strcpy(s_gameTitle, ppText(PP_TXT_DISCVIDEO));
                }
                ppPopulateVideoCatalog();
                ppMdecInit();
            } else {
                s_pp.catalogCount = 0;
                s_pp.selTrack = 0;
                s_pp.curTrack = 0;
                s_pp.focus    = PP_FOCUS_MENU;
                s_pp.menuIndex = PP_MENU_CONTINUE;
            }
        }
    } else {
        s_pp.catalogCount = 0;
        s_pp.selTrack = 0;
        s_pp.curTrack = 0;
        s_pp.focus    = PP_FOCUS_MENU;
        s_pp.menuIndex = PP_MENU_CONTINUE;
    }

    ppAudioEnable(false);
    GPU_GP1 = gp1_dispBlank(false);
}

void picoplayer_present_vblank(void) {
    if (!s_pp.active) return;
    if (s_pp.videoMode && ppMdecIsFullscreen()) {
        ppMdecPresentVblank();
        return;
    }
    if (s_pp.scope && s_pp.hasPendingDisp) {
        GPU_GP1 = gp1_fbOffset(s_pp.pendingDispX, 0);
        s_pp.hasPendingDisp = false;
    }
}

bool picoplayer_needs_fresh_vblank(void) {
    if (!s_pp.active) return false;
    if (s_pp.videoMode && !ppMdecIsFullscreen()) {
        return ppMdecHasPendingPip();
    }
    return false;
}

bool picoplayer_is_video_fullscreen(void) {
    return s_pp.active && s_pp.videoMode && ppMdecIsFullscreen();
}

bool picoplayer_is_scope(void) {
    return s_pp.active && s_pp.scope;
}

bool picoplayer_is_playing(void) {
    return s_pp.active && s_pp.playing && !s_pp.paused;
}

bool picoplayer_in_video_mode(void) {
    return s_pp.active && s_pp.videoMode && ppMdecIsPlaying();
}

void picoplayer_restore_display(void) {
    ppSetVideoMode(true, true);
    s_vis.bgDirty = true;
    s_vis.cursorSaved = false;
}

void picoplayer_prepare_screensaver(void) {
    if (s_pp.scope) {
        s_pp.scope = false;
        s_pp.hasPendingDisp = false;
        s_vis.bgDirty = true;
    }
    if (s_pp.videoMode && ppMdecIsFullscreen()) {
        ppMdecSetFullscreen(false);
        s_vis.bgDirty = true;
    }
    /* The menu screensaver drawing assumes the native 320x240p mode
     * (320-space coordinates, double-buffer halves); drawing it into the
     * 640x480i player shell left stale UI around a small black rect. */
    ppSetVideoMode(false, true);
}

void picoplayer_post_present(void) {
    if (!s_pp.active) return;
    if (s_pp.videoMode && !ppMdecIsFullscreen()) {
        ppMdecPresentPip();
    }
}

bool ppCheckLidOpen(void) {
    if (cdromShellOpenSeen) {
        s_pp.lidOpened = true;
        s_pp.requestExit = true;
        return true;
    }
    static uint32_t s_lidPollCounter = 0;
    static uint32_t s_stallPollCounter = 0;
    if (s_pp.videoMode && ppMdecIsPlaying() && !ppMdecIsPaused()) {
        if (!ppMdecIsStalled()) {
            s_stallPollCounter = 0;
            return false;
        }
        if (++s_stallPollCounter < 15u) return false;
        s_stallPollCounter = 0;
    } else {
        if (++s_lidPollCounter < 15u) return false;
        s_lidPollCounter = 0;
        if (cdromBusy) return false;
    }
    issueCDROMCommand(CDROM_CMD_NOP, NULL, 0);
    waitForINT3();
    if ((cdromStatus & 0x10u) || cdromShellOpenSeen) {
        s_pp.lidOpened = true;
        s_pp.requestExit = true;
        return true;
    }
    return false;
}

void picoplayer_abort_for_lid(void) {
    ppMdecShutdown();
    ppAudioEnable(false);
    ppArtFree();
    ppRestorePicoCardId();
    s_pp.scope = false;
    s_pp.hasPendingDisp = false;
    ppSetVideoMode(false, true);
    s_ppSdMounted = false;
    s_ppGameMounted = false;
    s_videoCount = 0;
    s_pp.playing = false;
    s_pp.paused = false;
    s_pp.scope = false;
    s_pp.videoMode = false;
    s_pp.active = false;
    cdromBusy = false;
}

bool picoplayer_exited_by_lid(void) {
    return s_pp.lidOpened;
}

void picoplayer_begin_exit(void) {
    if (!s_pp.active) return;

    /* Shut down MDEC/STR video cleanly first (unhooks INT1, restores 16bpp) */
    ppMdecShutdown();

    /* Pause (not STOP) so the HC05 spindle stays responsive for TOC reload,
     * mute audio, free album art and switch cleanly to 320x240p so PicoMenu
     * can display its "PicoMenu / Aguarde, carregando..." screen immediately. */
    if (!s_pp.videoMode && ppCommand(CDROM_CMD_PAUSE, NULL, 0)) {
        ppWaitInt2(250);
    }
    ppAudioEnable(false);
    ppArtFree();
    ppSetVideoMode(false, true);
}

void picoplayer_finish_exit(void) {
    if (!s_pp.active) return;

    cdromBusy = false;
    initCDROM();
    if (s_ppSdMounted || s_ppGameMounted) {
        uint8_t session = 1;
        picoSendCommand(PICO_CMD_PICOPLAYER, PICO_PP_EXIT);
        delayMicroseconds(80000);
        if (ppCommand(CDROM_CMD_INIT, NULL, 0)) {
            ppWaitInt2(1000);
        }
        /* Re-read Lead-In TOC (bounded!) so the PS1 HC05 switches cleanly from
         * the mounted game / virtual Audio CD TOC back to the 1-track Data Menu
         * CD TOC before PicoMenu issues Mode-2 READ_N for the directory listing! */
        if (ppCommand(CDROM_CMD_SETSESSION, &session, sizeof(session))) {
            ppWaitInt2(2000);
        }
        ppCommand(CDROM_CMD_NOP, NULL, 0);
        delayMicroseconds(50000);
        ppRestorePicoCardId();
        s_ppSdMounted   = false;
        s_ppGameMounted = false;
    }
    s_videoCount = 0;
    cdromBusy = false;
    s_pp.active = false;
}

void picoplayer_exit(void) {
    picoplayer_begin_exit();
    picoplayer_finish_exit();
}

bool picoplayer_update_and_draw(DMAChain *chain, const TextureInfo *font,
                                uint16_t buttons, uint16_t prevButtons) {
    if (!s_pp.active) return true;
    if (ppCheckLidOpen()) return true;

    bool inVideoFs = (s_pp.videoMode && ppMdecIsFullscreen());

    /* Issue GP1 SetDisplayStartAddress once per frame in 640x480i mode
     * (mirrors Sony BIOS PutDispEnv) so emulators/DuckStation track the
     * true 60 FPS internal game frame rate instead of 0 FPS.
     * In SoundScope or Fullscreen 24bpp Video, picoplayer_present_vblank() flips. */
    if (!s_pp.scope && !inVideoFs) {
        GPU_GP1 = gp1_fbOffset(0, 0);
    }

    if (s_pp.exitFade > 0) {
        /* Smoothly fade ONLY the word "SAIR" from white -> black over the
         * rainbow splat (~0.23 s), keeping the rest of the screen intact! */
        s_pp.exitFade--;
        if (s_pp.exitFade == 0) {
            s_pp.requestExit = true;
            return true;
        }
        if (s_vis.cursorSaved) {
            ppVramBlit(chain, 960, 0, s_vis.cursorSaveX, s_vis.cursorSaveY, 36, 36);
            s_vis.cursorSaved = false;
        }
        {
            uint8_t v = (s_pp.exitFade > 2)
                            ? (uint8_t) (((int) (s_pp.exitFade - 2) * 255) / 12)
                            : 0u;
            Pu20Rgb exitCol = { v, v, v };
            if (ppSkinIsPrata()) {
                ppDrawPrataPanel(chain, 396, 388, 168, 42, true, ppSkinCurrent());
            } else {
                pu20DrawSplat(chain, 480, 410, 214, 58, 0);
            }
            pu20DrawFont(chain, 1, 480 - pu20FontWidth(1, ppText(PP_TXT_EXIT)) / 2, 401,
                         ppText(PP_TXT_EXIT), exitCol);
        }
        return false;
    }

    uint16_t pressed = (uint16_t)(~prevButtons & buttons);

    /* Handle user input BEFORE ppTick() so manual track skipping never races
     * with a periodic GETLOC_P poll in the same frame. */
    if (inVideoFs) {
        ppHandleVideoFullscreenInput(pressed);
    } else if (s_pp.scope) {
        ppHandleScopeInput(pressed, buttons);
    } else {
        ppHandlePlayerInput(pressed, buttons);
    }

    inVideoFs = (s_pp.videoMode && ppMdecIsFullscreen());

    ppTick();
    if (s_pp.scope) {
        ppScopeCaptureStep();
    } else if (!inVideoFs && !s_pp.videoMode) {
        ppScopeCaptureStep();
    }

    if (s_pp.toastTimer > 0) s_pp.toastTimer--;
    if (s_pp.menuClickTimer > 0) s_pp.menuClickTimer--;
    if (s_pp.trackClickTimer > 0) s_pp.trackClickTimer--;

    if (s_pp.playing && !s_pp.paused) {
        s_pp.discAngle = (s_pp.discAngle + 6) % 360;
    }

    if (inVideoFs) {
        /* Fullscreen 24bpp: decode next ready frame into hidden vertical buffer;
         * page flip happens tear-free inside picoplayer_present_vblank(). */
        ppMdecTick();
    } else if (s_pp.scope) {
        ppDrawScope(chain);
    } else {
        bool wasBgDirty = s_vis.bgDirty;
        ppDrawPlayer(chain, font);
        /* In PiP mode, render next ready MDEC frame directly into (111,161,238,126)
         * once the 640x480i shell background has already been committed. */
        if (s_pp.videoMode && !wasBgDirty && !s_pp.unmountConfirm) {
            ppMdecTick();
        }
    }

    return s_pp.requestExit;
}
