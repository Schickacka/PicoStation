#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps1/cdrom.h"
#include "ps1/gpucmd.h"
#include "ps1/registers.h"
#include "psxproject/cdrom.h"
#include "psxproject/delay.h"
#include "psxproject/filesystem.h"
#include "psxproject/irq.h"
#include "psxproject/spu.h"
#include "psxproject/system.h"

#include "controller.h"
#include "counters.h"
#include "file_manager.h"
#include "gpu.h"
#include "logging.h"

#include "pm_boot.h"
#include "pm_cheats.h"
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_proto.h"
#include "pm_pslogo.h"
#include "pm_sysinfo.h"
#include "pm_settings.h"
#include "pm_padtest.h"
#include "pm_mcman.h"
#include "pm_vidtest.h"
#include "pm_sputest.h"
#include "pm_cdbench.h"
#include "pm_biosdump.h"
#include "pm_ui.h"
#include "picoplayer.h"
#include "pu20_skin.h"

#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define LISTING_SIZE  2324
#define MAX_FILES     4096
#define SFX_VOL       10922

#define PICOSTATION_RELEASE_STR "Release 2.9"
#define PICOMENU_RELEASE_STR    "Release 2.8"
#define PICOPLAYER_RELEASE_STR  "Release 2.4"

#define COVER_PART_BYTES 2114
#define COVER_PARTS      8

extern const uint8_t pmFontTexture[], pmFontPalette[];
extern const uint8_t pmLogoTexture[], pmLogoPalette[];
extern const uint8_t click_sfx[], slide_sfx[];

typedef enum {
    MENU_ACTION_NONE = 0,
    MENU_ACTION_GOTO_ROOT = 1,
    MENU_ACTION_GOTO_PARENT = 2,
    MENU_ACTION_GOTO_DIRECTORY = 3,
    MENU_ACTION_MOUNT_FAST = 4,
    MENU_ACTION_MOUNT_REGULAR = 5,
    MENU_ACTION_BOOTLOADER = 6,
    MENU_ACTION_OPEN_OPTIONS = 7,
    MENU_ACTION_MOUNT_CHEATS = 8,
    MENU_ACTION_OPEN_PLAYER = 9,
    MENU_ACTION_OPEN_PLAYER_GAME = 10,
    MENU_ACTION_OPEN_SYSINFO = 11,
    MENU_ACTION_OPEN_SETTINGS = 12,
    MENU_ACTION_OPEN_TOOLS = 13,
    MENU_ACTION_OPEN_PADTEST = 14,
    MENU_ACTION_OPEN_MCMAN = 15,
    MENU_ACTION_OPEN_VIDTEST = 16,
    MENU_ACTION_OPEN_SPUTEST = 17,
    MENU_ACTION_OPEN_CDBENCH = 18,
    MENU_ACTION_OPEN_BIOSDUMP = 19
} MenuAction;

typedef enum {
    OVERLAY_NONE = 0,
    OVERLAY_OPTIONS,
    OVERLAY_CHEATS,
    OVERLAY_BOOTING,
    OVERLAY_SETTINGS,
    OVERLAY_TOOLS,
    OVERLAY_PADTEST,
    OVERLAY_MCMAN,
    OVERLAY_VIDTEST,
    OVERLAY_SPUTEST,
    OVERLAY_CDBENCH,
    OVERLAY_BIOSDUMP
} OverlayMode;

// Heap-allocated large buffers (keeps .psexe < 100 KB and ISO well under LBA 100!)
static DMAChain *s_dmaChains = NULL;
static uint8_t  *s_coverRaw  = NULL;
static uint8_t   s_listSecBuf[2352] __attribute__((aligned(4)));
static uint8_t   s_coverSecBuf[2352] __attribute__((aligned(4)));

static TextureInfo s_fontTex;
static TextureInfo s_logoTex;
static TextureInfo s_psLogoTex;
static TextureInfo s_coverTex;
static Sound       s_sfxClick;
static Sound       s_sfxSlide;

// Navigation & UI state
static uint16_t    s_dirStack[16];
static uint8_t     s_dirDepth = 0;
static bool        s_creditsOpen = false;
static bool        s_sysInfoOpen = false;
static uint32_t    s_sysInfoRefreshTick = 0;
static OverlayMode s_overlay = OVERLAY_NONE;
static int         s_optSelected = 0;
static int         s_toolsSelected = 0;
static const char *s_toolsStatus = NULL;
static bool        s_playerOpen = false;
static uint16_t    s_playerPrev = 0;
/* Bordas de botao latcheadas entre polls (tick pesado do PiP estica a
 * iteracao e um tap curto se perderia entre amostras — docs PS1 §9). */
static uint16_t    s_playerLatchedPressed = 0;
static uint32_t    s_frame = 0;
static uint32_t    s_lidPollTick = 0;

// Anti-Burn-in PlayStation Logo DVD Screensaver state (8.8 fixed-point)
static uint32_t    s_idleFrames = 0;
static bool        s_screensaverActive = false;
static bool        s_ssWakeLatch = false;
static int32_t     s_ssX = 0;
static int32_t     s_ssY = 0;
static int32_t     s_ssVx = 256;
static int32_t     s_ssVy = 212;
static uint32_t    s_ssRng = 0x19941203u;

static bool        s_launchOptOc = true;
static bool        s_launchOptEdc = true;
static bool        s_launchOptBs = true;

static bool        s_autostartActive = false;
static uint32_t    s_autostartFrames = 0;
static uint8_t     s_autostartMode = 0;
static uint8_t     s_autostartCheatMask[16];
static char        s_autostartName[128];

static void playSfxClick(void) {
    sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
}

static void playSfxSlide(void) {
    sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
}

static uint32_t ssRand(void);

static void drawSantaHat(DMAChain *chain, int logoX, int logoY) {
    /* Pixel-art Santa hat perched cleanly over the 'P' of PicoStation logo */
    static const RgbColor kRedDark = {0xA4, 0x0C, 0x16};
    static const RgbColor kRed     = {0xDE, 0x18, 0x24};
    static const RgbColor kRedHi   = {0xF6, 0x3C, 0x44};
    static const RgbColor kWhite   = {0xFA, 0xFA, 0xFC};
    static const RgbColor kShade   = {0xD4, 0xDC, 0xE6};

    int hx = logoX - 2;
    int hy = logoY - 6;
    if (hy < 0) hy = 0;

    /* Pom-pom dangling to the left of the cap */
    pmDrawSolidRect(chain, hx - 3, hy + 2, 3, 3, kShade);
    pmDrawSolidRect(chain, hx - 3, hy + 2, 2, 2, kWhite);

    /* Red body curving up & drooping left */
    pmDrawSolidRect(chain, hx - 1, hy + 2, 3, 2, kRedDark);
    pmDrawSolidRect(chain, hx + 1, hy + 1, 8, 2, kRed);
    pmDrawSolidRect(chain, hx + 3, hy,     5, 2, kRedHi);
    pmDrawSolidRect(chain, hx + 1, hy + 3, 9, 2, kRedDark);
    pmDrawSolidRect(chain, hx + 2, hy + 3, 7, 2, kRed);

    /* Fluffy white brim resting on the top-left corner of the 'P' */
    pmDrawSolidRect(chain, hx,     hy + 5, 11, 3, kShade);
    pmDrawSolidRect(chain, hx,     hy + 5, 11, 2, kWhite);
}

static void drawMenuBackground(DMAChain *chain, bool allowWallpaper) {
    if (allowWallpaper && g_cfg.wallpaper && g_cfg.hasWallpaperTex) {
        pmDrawSolidRect(chain, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, (RgbColor){0x00, 0x00, 0x00});
        pmDrawTextureOpaque(chain, &g_cfg.bgTexLeft, 0, 0);
        pmDrawTextureOpaque(chain, &g_cfg.bgTexRight, 256, 0);
    } else {
        switch (g_cfg.theme) {
            case PM_THEME_PSONE_SLIM:
                pu20DrawSlimBackground(chain, SCREEN_WIDTH, SCREEN_HEIGHT, s_frame);
                break;
            case PM_THEME_MIDNIGHT_OLED:
                pmDrawSolidRect(chain, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, (RgbColor){0x00, 0x00, 0x00});
                break;
            case PM_THEME_CUSTOM:
                pmDrawSolidRect(chain, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, g_cfg.bg);
                break;
            default:
                pu20DrawShellBackground(chain, SCREEN_WIDTH, SCREEN_HEIGHT, s_frame);
                break;
        }
    }
    if (g_cfg.snow != PM_SEASON_OFF) {
        pmDrawSeasonalBg(chain, s_frame);
    }
}

/* -------------------------------------------------------------------------
 * Animated loading/notice modal engine (falling snow, no disc icon)
 * ------------------------------------------------------------------------- */
static bool s_loadModalBuf = false;
static bool        s_modalActive = false;
static bool        s_modalProgress = false;
static bool        s_modalUseWallpaper = false;
static const char *s_modalLine1 = NULL;
static const char *s_modalLine2 = NULL;
static const char *s_modalTitle = NULL;
static int         s_modalProgCur = 0;
static int         s_modalProgTotal = -1;
static int         s_modalProgFound = 0;
static uint32_t    s_modalLastRenderVb = 0;

static bool pmModalIsPal(void) {
    return ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL);
}

static void pmModalRenderCurrent(void) {
    if (!s_modalActive) return;

    if (g_vblankCounter != s_modalLastRenderVb) {
        s_frame++;
        s_modalLastRenderVb = g_vblankCounter;
    }

    waitForDMADone();
    waitForGP0Ready();

    /* True double-buffering (0 <-> 320) so snow/progress never flicker. */
    int drawX = s_loadModalBuf ? SCREEN_WIDTH : 0;
    DMAChain *lchain = &s_dmaChains[s_loadModalBuf ? 1 : 0];
    s_loadModalBuf = !s_loadModalBuf;

    lchain->nextPacket = lchain->data;
    uint32_t *lp = allocatePacket(lchain, 4);
    lp[0] = gp0_texpage(0, true, false);
    lp[1] = gp0_fbOffset1(drawX, 0);
    lp[2] = gp0_fbOffset2(drawX + SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
    lp[3] = gp0_fbOrigin(drawX, 0);
    drawMenuBackground(lchain, s_modalUseWallpaper);

    if (s_modalProgress) {
        const char *title = s_modalTitle ? s_modalTitle : "PicoPlayer";
        pmDrawBox(lchain, 44, 78, 232, 82, true, g_cfg.filelist, false);
        int tw = pmMeasureString(title);
        int lw = pmMeasureString(g_lang->loading);
        pmPrintString(lchain, &s_fontTex, 160 - tw / 2, 85, title, 272);
        pmPrintString(lchain, &s_fontTex, 160 - lw / 2, 102, g_lang->loading, 272);

        static const RgbColor kBarBg   = {  12,  16,  44 };
        static const RgbColor kBarBrd  = { 120, 140, 230 };
        static const RgbColor kBarFill = {  64, 210, 255 };
        int bx = 62, by = 121, bw = 196, bh = 12;
        pmDrawSolidRect(lchain, bx, by, bw, bh, kBarBrd);
        pmDrawSolidRect(lchain, bx + 1, by + 1, bw - 2, bh - 2, kBarBg);
        int fillW = 0;
        if (s_modalProgTotal > 0 && s_modalProgCur > 0) {
            int clamped = (s_modalProgCur > s_modalProgTotal) ? s_modalProgTotal : s_modalProgCur;
            fillW = ((bw - 4) * clamped) / s_modalProgTotal;
        }
        if (fillW > 0) {
            pmDrawSolidRect(lchain, bx + 2, by + 2, fillW, bh - 4, kBarFill);
        }

        char status[48];
        if (s_modalProgTotal > 0) {
            snprintf(status, sizeof(status), g_lang->videosCountFmt,
                     s_modalProgCur, s_modalProgTotal, s_modalProgFound);
        } else {
            snprintf(status, sizeof(status), "%s", g_lang->readingDisc);
        }
        int sw = pmMeasureString(status);
        pmPrintString(lchain, &s_fontTex, 160 - sw / 2, 139, status, 272);
    } else {
        int w1 = pmMeasureString(s_modalLine1);
        int w2 = pmMeasureString(s_modalLine2);
        int maxW = (w1 > w2) ? w1 : w2;
        int boxW = (maxW + 16 > 224) ? (maxW + 16) : 224;
        if (boxW > SCREEN_WIDTH - 8) boxW = SCREEN_WIDTH - 8;
        int boxX = (SCREEN_WIDTH - boxW) / 2;
        pmDrawBox(lchain, boxX, 92, boxW, 54, true, g_cfg.filelist, false);
        pmPrintString(lchain, &s_fontTex, 160 - w1 / 2, 102, s_modalLine1, SCREEN_WIDTH - 2);
        pmPrintString(lchain, &s_fontTex, 160 - w2 / 2, 122, s_modalLine2, SCREEN_WIDTH - 2);
    }

    *(lchain->nextPacket) = gp0_endTag(0);
    sendLinkedList(lchain->data);
    waitForDMADone();
    waitForGP0Ready();
    vblank = false;
    while (!vblank) {
        __asm__ volatile("");
    }
    vblank = false;
    GPU_GP1 = gp1_fbOffset(drawX, 0);
}

static void drawNoticeModal(const char *line1, const char *line2, bool useWallpaper) {
    s_modalActive = true;
    s_modalProgress = false;
    s_modalUseWallpaper = useWallpaper;
    s_modalLine1 = line1;
    s_modalLine2 = line2;
    s_modalLastRenderVb = g_vblankCounter;
    pmModalRenderCurrent();
}

static void drawLoadingModalEx(const char *title, bool useWallpaper,
                               int progCur, int progTotal, int progFound) {
    if (progTotal < 0) {
        drawNoticeModal(title, g_lang->loading, useWallpaper);
        return;
    }
    bool wasProgress = (s_modalActive && s_modalProgress);
    s_modalActive = true;
    s_modalProgress = true;
    s_modalUseWallpaper = useWallpaper;
    s_modalTitle = title;
    s_modalProgCur = progCur;
    s_modalProgTotal = progTotal;
    s_modalProgFound = progFound;
    if (!wasProgress) {
        s_modalLastRenderVb = g_vblankCounter;
    }
    pmModalRenderCurrent();
}

static void drawLoadingModal(const char *title, bool useWallpaper) {
    drawLoadingModalEx(title, useWallpaper, -1, -1, 0);
}

void pmDrawLoadingProgress(const char *title, int current, int total, int found) {
    drawLoadingModalEx(title ? title : "PicoPlayer", true, current, total, found);
}

bool pmModalAnimActive(void) {
    return s_modalActive;
}

bool pmModalAnimAutoPumpActive(void) {
    return s_modalActive && !s_modalProgress;
}

bool pmModalAnimPumpIfActive(void) {
    if (!s_modalActive) return false;
    pmModalRenderCurrent();
    return true;
}

void pmModalAnimStop(void) {
    s_modalActive = false;
}

static void pmModalPumpForMs(uint32_t ms) {
    if (!s_modalActive) {
        delayMicroseconds((int)(ms * 1000u));
        return;
    }
    uint32_t fps = pmModalIsPal() ? 50u : 60u;
    uint32_t frames = (ms * fps + 999u) / 1000u;
    if (frames == 0u && ms > 0u) frames = 1u;
    for (uint32_t i = 0; i < frames; i++) {
        pmModalAnimPumpIfActive();
    }
}

static void pmModalWaitInt2Ms(uint32_t timeoutMs) {
    if (!s_modalActive) {
        int loops = (int)(timeoutMs * 10u);
        for (int w = 0; w < loops && waitingForInt2 && waitingForInt5; w++) {
            delayMicroseconds(100);
        }
        return;
    }
    uint32_t fps = pmModalIsPal() ? 50u : 60u;
    uint32_t maxFrames = (timeoutMs * fps + 999u) / 1000u;
    uint32_t startVb = g_vblankCounter;
    uint32_t lastVb = startVb;
    while (waitingForInt2 && waitingForInt5) {
        if (g_vblankCounter != lastVb) {
            if (!pmModalAnimPumpIfActive()) break;
            lastVb = g_vblankCounter;
            if ((uint32_t)(g_vblankCounter - startVb) >= maxFrames) break;
        } else {
            delayMicroseconds(100);
        }
    }
}

static uint32_t ssRand(void) {
    uint32_t x = s_ssRng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_ssRng = x ? x : 0x19941203u;
    return s_ssRng;
}

#define SS_MIN_Y 5

static void screensaverStart(void) {
    s_ssRng ^= (s_frame * 2654435761u) ^ ((uint32_t)TIMER_VALUE(1) << 16);
    int maxX = SCREEN_WIDTH  - PM_PSLOGO_W;
    int maxY = SCREEN_HEIGHT - PM_PSLOGO_H;
    int startX = 24 + (int)(ssRand() % (uint32_t)(maxX - 48));
    int startY = (SS_MIN_Y + 12) + (int)(ssRand() % (uint32_t)(maxY - SS_MIN_Y - 24));
    s_ssX = startX << 8;
    s_ssY = startY << 8;

    int32_t magX = 210 + (int32_t)(ssRand() % 130u); /* 0.82..1.33 px/frame */
    int32_t magY = 175 + (int32_t)(ssRand() % 120u); /* 0.68..1.15 px/frame */
    s_ssVx = (ssRand() & 1u) ? magX : -magX;
    s_ssVy = (ssRand() & 1u) ? magY : -magY;
    s_screensaverActive = true;
}

static void screensaverStepAndDraw(DMAChain *chain) {
    const int32_t minY = SS_MIN_Y << 8;
    const int32_t maxX = (SCREEN_WIDTH  - PM_PSLOGO_W) << 8;
    const int32_t maxY = (SCREEN_HEIGHT - PM_PSLOGO_H) << 8;

    s_ssX += s_ssVx;
    s_ssY += s_ssVy;

    bool hitX = false;
    bool hitY = false;

    if (s_ssX <= 0) {
        s_ssX = 0;
        hitX = true;
    } else if (s_ssX >= maxX) {
        s_ssX = maxX;
        hitX = true;
    }

    if (s_ssY <= minY) {
        s_ssY = minY;
        hitY = true;
    } else if (s_ssY >= maxY) {
        s_ssY = maxY;
        hitY = true;
    }

    if (hitX) {
        int32_t signX = (s_ssVx < 0) ? 1 : -1;
        int32_t signY = (s_ssVy < 0) ? -1 : 1;
        int32_t magX  = 200 + (int32_t)(ssRand() % 140u);
        int32_t magY  = 165 + (int32_t)(ssRand() % 135u);
        s_ssVx = signX * magX;
        s_ssVy = signY * magY;
    }
    if (hitY) {
        int32_t signX = (s_ssVx < 0) ? -1 : 1;
        int32_t signY = (s_ssVy < 0) ? 1 : -1;
        int32_t magX  = 200 + (int32_t)(ssRand() % 140u);
        int32_t magY  = 165 + (int32_t)(ssRand() % 135u);
        s_ssVx = signX * magX;
        s_ssVy = signY * magY;
    }

    static const RgbColor kPureBlack = { 0, 0, 0 };
    pmDrawSolidRect(chain, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, kPureBlack);
    pmDrawTexture(chain, &s_psLogoTex, (int)(s_ssX >> 8), (int)(s_ssY >> 8));
}

// Smooth text scroll & async cover loader state (matching PM FUN_8001295c)
static uint8_t s_coverDelay = 10;
static uint8_t s_scrollDelay = 50;
static int     s_scrollOffset = 0;
static int8_t  s_scrollDir = 1;
static int     s_coverState = 0; // 0=send cmd, 1=read part, 2=wait part, 3=none/dead, 4=ready, 5=settle 1 frame
static int     s_coverPart = 0;
static int     s_coverRetries = 0;
static uint8_t s_coverBusyFrames = 0;
static uint8_t s_holdRepeat = 0;
static uint8_t s_alphaToastFrames = 0;
static char    s_alphaToastChar = '#';
static bool    s_alphaToastIsDir = false;

static void resetSelectionEffects(void) {
    s_coverDelay       = 10;
    s_scrollDelay      = 50;
    s_scrollOffset     = 0;
    s_scrollDir        = 1;
    s_coverState       = 0;
    s_coverPart        = 0;
    s_coverRetries     = 0;
    if (!cdromBusy) {
        s_coverBusyFrames = 0;
    }
}

static char alphaBucket(const char *name) {
    if (!name || !name[0]) return '#';
    unsigned char c = (unsigned char)name[0];
    if (c >= 'a' && c <= 'z') return (char)(c - ('a' - 'A'));
    if (c >= 'A' && c <= 'Z') return (char)c;
    return '#';
}

static uint16_t jumpAlphaIndex(uint16_t fileCount, uint16_t cur, int dir) {
    if (fileCount <= 1) return cur;
    fileData *curFd = file_manager_get_file_data(cur);
    if (!curFd) return cur;
    uint8_t curFlag = curFd->flag;
    char    curB    = alphaBucket(curFd->filename);

    if (dir > 0) {
        /* Avanca para o inicio do proximo grupo (flag, bucket); wrap para 0 */
        for (uint16_t i = (uint16_t)(cur + 1); i < fileCount; i++) {
            fileData *fd = file_manager_get_file_data(i);
            if (!fd) continue;
            if (fd->flag != curFlag || alphaBucket(fd->filename) != curB) {
                return i;
            }
        }
        return 0;
    }

    /* dir < 0: se nao esta no inicio do grupo atual, volta para o inicio dele */
    uint16_t groupStart = cur;
    while (groupStart > 0) {
        fileData *prevFd = file_manager_get_file_data((uint16_t)(groupStart - 1));
        if (!prevFd || prevFd->flag != curFlag || alphaBucket(prevFd->filename) != curB) {
            break;
        }
        groupStart--;
    }
    if (groupStart < cur) {
        return groupStart;
    }

    /* Ja esta no inicio do grupo atual: recua para o inicio do grupo anterior (com wrap) */
    uint16_t target = (groupStart > 0) ? (uint16_t)(groupStart - 1) : (uint16_t)(fileCount - 1);
    fileData *tFd = file_manager_get_file_data(target);
    if (!tFd) return target;
    uint8_t tFlag = tFd->flag;
    char    tB    = alphaBucket(tFd->filename);
    while (target > 0) {
        fileData *prevFd = file_manager_get_file_data((uint16_t)(target - 1));
        if (!prevFd || prevFd->flag != tFlag || alphaBucket(prevFd->filename) != tB) {
            break;
        }
        target--;
    }
    return target;
}

/* Reload the selected item's cover after returning from screens/overlays that
 * paused the async loader or issued commands disarming MenuDataKind::COVER
 * (System Info, Credits, Settings). Keeps the list scroll untouched. */
static void resetCoverIfNeeded(void) {
    if (s_coverState == 4) return;
    s_coverState      = 0;
    s_coverPart       = 0;
    s_coverRetries    = 0;
    s_coverBusyFrames = 0;
    s_coverDelay      = 2;
}

static void cancelInFlightCover(void) {
    if (cdromBusy) {
        abortAsyncCDROMRead();
    }
    if (s_coverState == 1 || s_coverState == 2 || s_coverState == 5) {
        s_coverState      = 0;
        s_coverPart       = 0;
        s_coverRetries    = 0;
        s_coverBusyFrames = 0;
    }
}

// Peek the first filename from a "LST1" page payload (after the 4-byte "LST1" tag)
static bool peekListingFirstName(const uint8_t *payload, char *outName, size_t outCap) {
    uint8_t len = payload[0];
    if (len == 0 || (uint32_t)len + 2u > LISTING_SIZE || outCap == 0) {
        if (outCap > 0) outName[0] = '\0';
        return false;
    }
    size_t n = (len < outCap - 1u) ? (size_t)len : (outCap - 1u);
    memcpy(outName, payload + 2, n);
    outName[n] = '\0';
    return true;
}

// Parse one sector of "LST1" directory listing (exact PM FUN_80012580 protocol)
static bool parseListingPage(uint16_t *itemCount, const uint8_t *payload) {
    uint16_t offset = 0;
    while (offset + 2 <= LISTING_SIZE && *itemCount < MAX_FILES) {
        uint8_t len = payload[offset];
        if (len == 0) {
            if (offset + 4 > LISTING_SIZE) return false;
            // Terminator: [0, hasNext, countHi, countLo]; 0xFE,0xFE = hard end
            if (payload[offset + 2] == 0xFE && payload[offset + 3] == 0xFE) {
                return false;
            }
            return (payload[offset + 1] == 1) ||
                   (payload[offset + 2] == 0 && payload[offset + 3] == 0);
        }
        if ((uint32_t)offset + 2u + (uint32_t)len > LISTING_SIZE) {
            return false;
        }
        file_manager_init_file_data(*itemCount, payload[offset + 1],
                                    (char *)&payload[offset + 2], len);
        offset = (uint16_t)(offset + len + 2);
        (*itemCount)++;
    }
    return false;
}

// Exact PM directory loader (FUN_800127dc): waits for "LST1" header before accepting page.
// Sends each command ONCE, waits briefly for HC05 -> RP2040 DSP delivery, and guards against
// re-reading a stale cached page from the previous GET_NEXT_CONTENTS (eliminates duplicates!).
uint16_t pmLoadDirectoryListing(uint8_t cmd, uint16_t arg) {
    abortAsyncCDROMRead();
    uint16_t count = 0;
    bool hasNext = true;
    bool needSend = true;
    bool isIdempotent = (cmd == PICO_CMD_GOTO_ROOT || cmd == PICO_CMD_GET_NEXT_CONTENTS);
    int missRetries = 0;
    int int5Errors = 0;
    char prevFirstName[256];
    bool hasPrevPage = false;
    prevFirstName[0] = '\0';

    while (hasNext && missRetries < 60) {
        if (needSend) {
            picoSendCommand(cmd, arg);
            // Allow HC05 -> RP2040 MECHACON command latch & Core 1 cache invalidation
            // before reading PICO_LBA_LISTING (prevents reading the previous page twice!).
            pmModalPumpForMs(isIdempotent ? 15 : 20);
            needSend = false;
        }
        memset(s_listSecBuf, 0, sizeof(s_listSecBuf));
        startCDROMRead(PICO_LBA_LISTING, s_listSecBuf, 1, 2340, true, true);

        if (!waitingForInt5) {
            // INT5 (lead-out / read error): never happens on real PicoStation virtual disc;
            // bail quickly on emulators without ODE hardware so UI opens immediately.
            if (++int5Errors >= 2) {
                break;
            }
            continue;
        }
        int5Errors = 0;

        // PM sector layout: 12-byte CD subheader + [len=4, flags=1, 'L','S','T','1']
        const uint8_t *payload = s_listSecBuf + 12;
        if (memcmp(payload + 2, "LST1", 4) == 0) {
            char curFirst[256];
            bool hasCur = peekListingFirstName(payload + 6, curFirst, sizeof(curFirst));
            bool isDupPage = false;
            if (hasCur) {
                if (hasPrevPage && strcmp(curFirst, prevFirstName) == 0) {
                    isDupPage = true;
                } else {
                    for (uint16_t k = 0; k < count; k++) {
                        fileData *existing = file_manager_get_file_data(k);
                        if (existing && strcmp(curFirst, existing->filename) == 0) {
                            isDupPage = true;
                            break;
                        }
                    }
                }
            }
            if (isDupPage) {
                // Stale or already-loaded page still in flight on I2S DMA — wait & retry!
                missRetries++;
                if ((missRetries & 7) == 0 && isIdempotent) {
                    needSend = true;
                }
                pmModalPumpForMs(10);
                continue;
            }
            if (hasCur) {
                strcpy(prevFirstName, curFirst);
                hasPrevPage = true;
            }
            missRetries = 0;
            hasNext = parseListingPage(&count, payload + 6);
            cmd = PICO_CMD_GET_NEXT_CONTENTS;
            arg = count;
            isIdempotent = true;
            needSend = true;
        } else {
            missRetries++;
            if ((missRetries & 7) == 0 && isIdempotent) {
                needSend = true;
            }
            pmModalPumpForMs(8);
        }
    }

    if (count > 0) {
        file_manager_sort(count);
        file_manager_clean_list(&count);
    }
    picoSendCommand(PICO_CMD_NONE, 0);
    return count;
}

// Exact PM startup lid-closed check (FUN_80018698)
static void waitUntilLidClosed(bool isPal) {
    bool secondFrame = false;
    bool lidWasOpened = false;
    issueCDROMCommand(CDROM_CMD_NOP, NULL, 0); // 0x01 Getstat
    waitForINT3();

    for (int okFrames = 0; okFrames < 3; okFrames++) {
        int bufX = secondFrame ? SCREEN_WIDTH : 0;
        DMAChain *chain = &s_dmaChains[secondFrame];
        secondFrame = !secondFrame;

        GPU_GP1 = gp1_fbOffset(bufX, 0);
        chain->nextPacket = chain->data;
        uint32_t *ptr = allocatePacket(chain, 4);
        ptr[0] = gp0_texpage(0, true, false);
        ptr[1] = gp0_fbOffset1(bufX, 0);
        ptr[2] = gp0_fbOffset2(bufX + SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
        ptr[3] = gp0_fbOrigin(bufX, 0);

        if (isPal) {
            ptr = allocatePacket(chain, 3);
            ptr[0] = gp0_vramFill();
            ptr[1] = gp0_xy(bufX, 0);
            ptr[2] = gp0_xy(SCREEN_WIDTH, 256);
        }

        pmDrawBox(chain, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, false, g_cfg.bg, false);
        pmDrawTexture(chain, &s_logoTex, 96, 110);
        /* waitUntilLidClosed() runs before pmConfigLoad(); never draw the seasonal
         * Santa hat here before reading config.ini (snow=0|1|2). */

        if (cdromStatus & 0x10u) {
            lidWasOpened = true;
            int lw = pmMeasureString(g_lang->lidOpened);
            int lx = 160 - lw / 2;
            if (lx < 4) lx = 4;
            pmPrintString(chain, &s_fontTex, lx, 170, g_lang->lidOpened, SCREEN_WIDTH - 4);
            okFrames = 0;
        } else if ((cdromStatus & 0x02u) == 0) {
            okFrames = 0;
        }

        *(chain->nextPacket) = gp0_endTag(0);
        waitForGP0Ready();
        waitForVblank();
        sendLinkedList(chain->data);

        issueCDROMCommand(CDROM_CMD_NOP, NULL, 0); // 0x01 Getstat
        waitForINT3();
    }
    updateCDROM_TOC();
    if (lidWasOpened) {
        delayMicroseconds(450000);
        picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)((PICO_EXT_SD_REMOUNT << 1) | 1u));
        delayMicroseconds(80000);
        picoSendCommand(PICO_CMD_NONE, 0);
    }
    cdromShellOpenSeen = false;
}

#ifdef PICO_MOCK_UI
static void mockTtyPuts(const char *s) {
    while (*s) {
        register uint32_t a0 __asm__("a0") = (uint8_t)*s++;
        register uint32_t t1 __asm__("t1") = 0x3Cu; // BIOS A(3Ch) putchar -> DuckStation I/TTY
        register uint32_t t2 __asm__("t2") = 0xA0u;
        __asm__ volatile("addiu $sp, $sp, -16\n\tjalr %2\n\tnop\n\taddiu $sp, $sp, 16\n"
                         : "+r"(a0), "+r"(t1), "+r"(t2) :
                         : "v0", "v1", "a1", "a2", "a3", "t0", "t3", "t4", "t5", "t6", "t7", "t8", "t9", "ra", "memory");
    }
}
#endif

// Non-blocking async 128x128 8bpp cover loader (matches PM FUN_8001295c + cdromBusy safety)
static void stepAsyncCoverLoader(uint16_t selectedIdx) {
    if (cdromBusy) {
        // Watchdog: if an interrupted async cover read's PAUSE INT2 was ever dropped
        // during rapid scrolling, cleanly abort and recover after ~0.4s even while
        // s_coverDelay is still counting down.
        if (++s_coverBusyFrames >= 24u) {
            s_coverBusyFrames = 0;
            abortAsyncCDROMRead();
            if (s_coverState == 2) {
                s_coverState = 0;
            }
        }
        return;
    }
    s_coverBusyFrames = 0;

    if (s_coverDelay > 0) return;

#ifdef PICO_MOCK_UI
    if (s_coverState == 0) {
        // Exercise the REAL async CD-ROM READ_N + cdromINT1 + PAUSE INT2 pipeline on sector 16
        memset(s_coverSecBuf, 0, 32);
        startCDROMRead(16, s_coverSecBuf, 1, 2340, true, false);
        s_coverState = 2;
        return;
    } else if (s_coverState == 2) {
        // Synthesize a distinct 128x128 8bpp test cover per item once async READ_N + PAUSE finishes
        uint16_t *clut = (uint16_t *)s_coverRaw;
        for (int i = 0; i < 256; i++) {
            uint16_t r = (uint16_t)(((i + selectedIdx * 23) & 0x1Fu));
            uint16_t g = (uint16_t)((((i >> 2) + selectedIdx * 7) & 0x1Fu));
            uint16_t b = (uint16_t)(((31 - (i & 0x1Fu)) & 0x1Fu));
            clut[i] = (uint16_t)(r | (g << 5) | (b << 10));
        }
        uint8_t *px = s_coverRaw + 512;
        for (int y = 0; y < 128; y++) {
            for (int x = 0; x < 128; x++) {
                bool border = (x < 4 || x >= 124 || y < 4 || y >= 124);
                px[y * 128 + x] = border ? 255 : (uint8_t)((x + y + selectedIdx * 17) & 0xFF);
            }
        }
        uploadIndexedTexture(&s_coverTex, s_coverRaw + 512, s_coverRaw,
                             0, 256, 0, 384, 128, 128, GP0_COLOR_8BPP);
        s_coverState = 4;
        mockTtyPuts("MOCK_COVER_UPLOADED\n");
    }
    return;
#endif

    if (s_coverState == 0) {
        // Match official PM & firmware DirectoryListing::openCover():
        // BOTH folders (GameFolder.cov) and .cue files (Game.cov) support cover art!
        uint16_t rawIdx = file_manager_get_file_index(selectedIdx);
        picoSendCommand(PICO_CMD_GET_COVER, rawIdx);
        s_coverPart    = 0;
        s_coverRetries = 0;
        // Wait 1 VBlank (~16.7 ms) so HC05 finishes clocking GET_COVER to RP2040
        // and Core 1 invalidates the previous cover's cached sector 4850!
        s_coverState   = 5;
    } else if (s_coverState == 5) {
        s_coverState   = 1;
    } else if (s_coverState == 1) {
        memset(s_coverSecBuf, 0, 32);
        startCDROMRead(PICO_LBA_COVER_BASE + (uint32_t)s_coverPart, s_coverSecBuf, 1, 2340, true, false);
        s_coverState = 2;
    } else if (s_coverState == 2) {
        if (!waitingForInt5) {
            if (++s_coverRetries < 3) {
                s_coverPart  = 0;
                s_coverState = 0;
            } else {
                picoSendCommand(PICO_CMD_NONE, 0);
                s_coverState = 3;
            }
            return;
        }
        if (!waitingForInt1) {
            const uint8_t *hdr = s_coverSecBuf + 12;
            if (memcmp(hdr, "DEAD", 4) == 0) {
                picoSendCommand(PICO_CMD_NONE, 0);
                s_coverState = 3;
                return;
            }
            if (memcmp(hdr, "PART", 4) != 0) {
                // Core 1 openCover() may still be scanning exFAT (>16 ms); retry before giving up.
                // On retry 12 / 24, re-send GET_COVER in case an earlier HC05 command collided.
                if (++s_coverRetries < 36) {
                    if (s_coverRetries == 12 || s_coverRetries == 24) {
                        uint16_t rawIdx = file_manager_get_file_index(selectedIdx);
                        picoSendCommand(PICO_CMD_GET_COVER, rawIdx);
                        s_coverPart = 0;
                        s_coverState = 5;
                    } else {
                        s_coverState = 1;
                    }
                } else {
                    picoSendCommand(PICO_CMD_NONE, 0);
                    s_coverState = 3;
                }
                return;
            }
            uint16_t gotPart = (uint16_t)(hdr[4] | ((uint16_t)hdr[5] << 8));
            if (gotPart == (uint16_t)s_coverPart) {
                s_coverRetries = 0;
                memcpy(s_coverRaw + s_coverPart * COVER_PART_BYTES, hdr + 6, COVER_PART_BYTES);
                if (s_coverPart == COVER_PARTS - 1) {
                    // First 512 bytes = 8bpp CLUT, next 16384 bytes = 128x128 pixels
                    uploadIndexedTexture(&s_coverTex, s_coverRaw + 512, s_coverRaw,
                                         0, 256, 0, 384, 128, 128, GP0_COLOR_8BPP);
                    picoSendCommand(PICO_CMD_NONE, 0);
                    s_coverState = 4;
                } else {
                    s_coverPart++;
                    s_coverState = 1;
                }
            } else {
                if (++s_coverRetries < 20) {
                    s_coverState = 1;
                } else {
                    picoSendCommand(PICO_CMD_NONE, 0);
                    s_coverState = 3;
                }
            }
        } else {
            /* waitingForInt1 was re-armed externally while waiting for this
             * cover part: never stall in state 2 — re-read the current part. */
            if (++s_coverRetries < 20) {
                s_coverState = 1;
            } else {
                picoSendCommand(PICO_CMD_NONE, 0);
                s_coverState = 3;
            }
        }
    }
}

static void drawOptionsOverlay(DMAChain *chain, uint16_t buttons, uint16_t prevButtons,
                               MenuAction *outAction) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    bool showOc = pmSysInfoIsOverclockBuild();
    int optCount = showOc ? 7 : 6;
    if (s_optSelected >= optCount) s_optSelected = optCount - 1;
    if (s_optSelected < 0) s_optSelected = 0;

    int innerH = showOc ? 91 : 78;
    int outerH = showOc ? 118 : 105;
    pmDrawBox(chain, 15, 25, 156, outerH, true, g_cfg.bg, false);
    pmDrawBox(chain, 20, 30, 146, innerH, true, g_cfg.filelist, false);

    // Back closes options modal
    if ((!(g_cfg.backMask & buttons)) && (g_cfg.backMask & prevButtons)) {
        sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        s_overlay = OVERLAY_NONE;
        s_optSelected = 0;
        return;
    }

    int idxEdc = showOc ? 5 : 4;
    int idxBs  = showOc ? 6 : 5;

    if (pressed & BUTTON_MASK_DOWN) {
        s_optSelected = (s_optSelected + 1) % optCount;
        sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
    } else if (pressed & BUTTON_MASK_UP) {
        s_optSelected = (s_optSelected > 0) ? (s_optSelected - 1) : (optCount - 1);
        sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
    } else if (pressed & g_cfg.openMask) {
        /* Confirm (X/Circle) only activates the 4 action items. Boolean switches
         * below respond solely to LEFT/RIGHT and openMask never toggles them. */
        if (s_optSelected < 4) {
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
            if (s_optSelected == 0) { *outAction = MENU_ACTION_MOUNT_FAST;        s_overlay = OVERLAY_NONE; return; }
            if (s_optSelected == 1) { *outAction = MENU_ACTION_MOUNT_REGULAR;     s_overlay = OVERLAY_NONE; return; }
            if (s_optSelected == 2) { *outAction = MENU_ACTION_OPEN_PLAYER_GAME;  s_overlay = OVERLAY_NONE; return; }
            if (s_optSelected == 3) { pmCheatsReset(); s_overlay = OVERLAY_CHEATS; return; }
        }
    } else if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
        /* Boolean switches: LEFT = OFF, RIGHT = ON (same as pm_cheats).
         * Only click when the value actually changes. */
        bool val = (pressed & BUTTON_MASK_RIGHT) != 0;
        if (showOc && s_optSelected == 4) {
            if (s_launchOptOc != val) {
                s_launchOptOc = val;
                sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
            }
        } else if (s_optSelected == idxEdc) {
            if (s_launchOptEdc != val) {
                s_launchOptEdc = val;
                sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
            }
        } else if (s_optSelected == idxBs) {
            if (s_launchOptBs != val) {
                s_launchOptBs = val;
                sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
            }
        }
    }

    const char *labels[7];
    bool toggles[7];
    int n = 0;
    labels[n] = g_lang->fastBoot;        toggles[n++] = false;
    labels[n] = g_lang->regularBoot;     toggles[n++] = false;
    labels[n] = g_lang->picoPlayerMedia; toggles[n++] = false;
    labels[n] = g_lang->cheats;          toggles[n++] = false;
    if (showOc) {
        labels[n] = g_lang->overclock;   toggles[n++] = s_launchOptOc;
    }
    labels[n] = g_lang->edcCorrection;   toggles[n++] = s_launchOptEdc;
    labels[n] = g_lang->bootsectorFix;   toggles[n++] = s_launchOptBs;

    for (int i = 0; i < optCount; i++) {
        int y = 30 + i * 13;
        if (i == s_optSelected) {
            pmDrawSolidRect(chain, 20, y, 146, 13, g_cfg.cursor);
        }
        char line[64];
        if (i < 4) {
            snprintf(line, sizeof(line), "   %s", labels[i]);
        } else {
            snprintf(line, sizeof(line), "%c %s",
                     toggles[i] ? (char)0x8A : (char)0x8B, labels[i]);
        }
        pmPrintString(chain, &s_fontTex, 22, y, line, 164);
    }

    char footer[64];
    snprintf(footer, sizeof(footer), "%c OK      %c %s",
             (char)g_cfg.openGlyph, (char)g_cfg.backGlyph, g_lang->back);
    int fw = pmMeasureString(footer);
    pmPrintString(chain, &s_fontTex, 15 + (156 - fw) / 2, 30 + innerH + 5, footer, 169);
}

static void drawToolsOverlay(DMAChain *chain, uint16_t buttons, uint16_t prevButtons,
                             MenuAction *outAction) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    const int boxX = 24;
    const int boxY = 20;
    const int boxW = 272;
    const int boxH = 199;
    const int itemCount = 9;

    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);
    pmPrintString(chain, &s_fontTex, boxX + 8, boxY + 5, g_lang->tools, boxX + boxW - 6);
    pmDrawSolidRect(chain, boxX + 6, boxY + 21, boxW - 12, 1, g_cfg.frame);

    if (pressed & (g_cfg.backMask | BUTTON_MASK_SELECT)) {
        s_toolsStatus = NULL;
        s_overlay = OVERLAY_NONE;
        sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        resetCoverIfNeeded();
        return;
    } else if (pressed & BUTTON_MASK_DOWN) {
        s_toolsSelected = (s_toolsSelected + 1) % itemCount;
        s_toolsStatus = NULL;
        sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
    } else if (pressed & BUTTON_MASK_UP) {
        s_toolsSelected = (s_toolsSelected > 0) ? (s_toolsSelected - 1) : (itemCount - 1);
        s_toolsStatus = NULL;
        sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
    } else if (pressed & g_cfg.openMask) {
        static const MenuAction kToolsAct[8] = {
            MENU_ACTION_OPEN_MCMAN,
            MENU_ACTION_OPEN_PADTEST,
            MENU_ACTION_OPEN_VIDTEST,
            MENU_ACTION_OPEN_SPUTEST,
            MENU_ACTION_OPEN_CDBENCH,
            MENU_ACTION_OPEN_BIOSDUMP,
            MENU_ACTION_OPEN_SYSINFO,
            MENU_ACTION_BOOTLOADER
        };
        s_toolsStatus = NULL;
        s_overlay = OVERLAY_NONE;
        if (s_toolsSelected < 8) {
            *outAction = kToolsAct[s_toolsSelected];
        } else {
            s_creditsOpen = true;
        }
        sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        return;
    }

    const char *labels[9] = {
        g_lang->mcManager,
        g_lang->padTester,
        g_lang->videoTest,
        g_lang->spuTest,
        g_lang->cdBench,
        g_lang->biosDumper,
        g_lang->sysInfo,
        g_lang->sysUpdater,
        g_lang->credits
    };

    for (int i = 0; i < itemCount; i++) {
        int y = boxY + 26 + i * 16;
        if (i == s_toolsSelected) {
            pmStepCursorAnimation();
            pmDrawSolidRect(chain, boxX + 6, y - 1, boxW - 12, 13, g_cfg.cursor);
        }
        pmPrintString(chain, &s_fontTex, boxX + 12, y, labels[i], boxX + boxW - 8);
    }

    pmDrawSolidRect(chain, boxX + 6, boxY + 172, boxW - 12, 1, g_cfg.frame);
    if (s_toolsStatus) {
        int sw = pmMeasureString(s_toolsStatus);
        int sx = boxX + (boxW - sw) / 2;
        if (sx < boxX + 6) sx = boxX + 6;
        pmPrintString(chain, &s_fontTex, sx, boxY + 178, s_toolsStatus, boxX + boxW - 6);
    } else {
        char footer[64];
        snprintf(footer, sizeof(footer), "%c OK      %c %s",
                 (char)g_cfg.openGlyph, (char)g_cfg.backGlyph, g_lang->back);
        int fw = pmMeasureString(footer);
        pmPrintString(chain, &s_fontTex, boxX + (boxW - fw) / 2, boxY + 178, footer, boxX + boxW - 6);
    }
}

static void drawMainScreen(DMAChain *chain, uint16_t buttons, uint16_t prevButtons,
                           MenuAction *outAction, uint16_t fileCount, uint16_t *selectedIdx) {
    const bool styleFull = (g_cfg.style == 1);
    const int boxX = 9;
    const int boxY = styleFull ? 36 : 15;
    const int boxW = styleFull ? 302 : 172;
    const int boxH = styleFull ? 169 : 195;
    const int pageSize = styleFull ? 13 : 15;
    const int maxTextX = boxX + boxW - 2;

    uint16_t pressed = (uint16_t)(~prevButtons & buttons);

    // System Information screen
    if (s_sysInfoOpen) {
        if (pressed & g_cfg.backMask) {
            s_sysInfoOpen = false;
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
            resetCoverIfNeeded();
        } else {
            pmSysInfoDraw(chain, &s_fontTex, &s_logoTex);
            if (g_cfg.snow == PM_SEASON_CHRISTMAS) {
                drawSantaHat(chain, 96, 8);
            }
            return;
        }
    }

    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, true);
    pmDrawTexture(chain, &s_logoTex, styleFull ? 96 : 185, styleFull ? 8 : 14);
    if (g_cfg.snow == PM_SEASON_CHRISTMAS) {
        drawSantaHat(chain, styleFull ? 96 : 185, styleFull ? 8 : 14);
    }

    // Track idle vs input for cover delay & long-title scroll
    if (buttons == 0) {
        if (!s_creditsOpen && *outAction == MENU_ACTION_NONE && s_overlay == OVERLAY_NONE) {
            if (s_coverDelay > 0) s_coverDelay--;
            else if (s_scrollDelay > 0) s_scrollDelay--;
        }
    } else {
        if (buttons & (BUTTON_MASK_UP | BUTTON_MASK_DOWN | BUTTON_MASK_LEFT |
                       BUTTON_MASK_RIGHT | BUTTON_MASK_L1 | BUTTON_MASK_R1 |
                       BUTTON_MASK_L2 | BUTTON_MASK_R2)) {
            resetSelectionEffects();
            if (buttons & (BUTTON_MASK_UP | BUTTON_MASK_DOWN | BUTTON_MASK_LEFT |
                           BUTTON_MASK_RIGHT | BUTTON_MASK_L1 | BUTTON_MASK_R1)) {
                s_alphaToastFrames = 0;
            }
        }
    }

    // Hold auto-repeat for UP / DOWN
    if ((buttons & BUTTON_MASK_UP) && (prevButtons & BUTTON_MASK_UP)) {
        if (++s_holdRepeat > 30) { pressed ^= BUTTON_MASK_UP; s_holdRepeat = 25; }
    } else if ((buttons & BUTTON_MASK_DOWN) && (prevButtons & BUTTON_MASK_DOWN)) {
        if (++s_holdRepeat > 30) { pressed ^= BUTTON_MASK_DOWN; s_holdRepeat = 25; }
    } else {
        s_holdRepeat = 0;
    }

    if (*outAction != MENU_ACTION_NONE) {
        pmPrintString(chain, &s_fontTex, 40, 40, g_lang->loading, 310);
        return;
    }

    if (s_creditsOpen) {
        if (pressed & g_cfg.backMask) {
            s_creditsOpen = false;
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
            resetCoverIfNeeded();
            return;
        }
        int tx = boxX + 8;
        int ty = boxY + 8;
        char header[128];
        snprintf(header, sizeof(header),
                 "PicoStation (%s)\nPicoMenu (%s)\nPicoPlayer (%s)\n\n%s: Schickacka",
                 PICOSTATION_RELEASE_STR, PICOMENU_RELEASE_STR, PICOPLAYER_RELEASE_STR,
                 pmLangCurrent() == PM_LANG_NL ? "Door" : pmLangCurrent() == 8 ? "Por" : "By");
        pmPrintString(chain, &s_fontTex, tx, ty, header, maxTextX);

        char thanks[192];
        snprintf(thanks, sizeof(thanks),
                 "%s:\nGemmi, megavolt85,\nRama, Skitchin, Raijin,\nspicyjpeg, Danhans42,\nNicolasNoble, Maniac Vera",
                 g_lang->hugeThanks);
        pmPrintString(chain, &s_fontTex, tx, ty + 78, thanks, maxTextX);

        char footL[48];
        snprintf(footL, sizeof(footL), "%c %s", (char)g_cfg.backGlyph, g_lang->back);
        pmPrintString(chain, &s_fontTex, 10, 215, footL, SCREEN_WIDTH - 4);
        return;
    }

    bool noSdState = (s_dirDepth == 0) && !pmSysInfoIsSdPresent();
    if (!noSdState && s_dirDepth == 0 && fileCount == 1) {
        fileData *fd0 = file_manager_get_file_data(0);
        if (fd0 && strcmp(fd0->filename, "No SD Card") == 0) {
            noSdState = true;
        }
    }

    // Navigation input (only when no overlay is open)
    if (s_overlay == OVERLAY_NONE) {
        if (fileCount > 0 && !noSdState) {
            if (pressed & BUTTON_MASK_UP) {
                *selectedIdx = (*selectedIdx > 0) ? (uint16_t)(*selectedIdx - 1) : (uint16_t)(fileCount - 1);
            } else if (pressed & BUTTON_MASK_DOWN) {
                *selectedIdx = (*selectedIdx + 1 < fileCount) ? (uint16_t)(*selectedIdx + 1) : 0;
            }
            if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_L1)) {
                *selectedIdx = (*selectedIdx >= pageSize) ? (uint16_t)(*selectedIdx - pageSize) : 0;
            } else if (pressed & (BUTTON_MASK_RIGHT | BUTTON_MASK_R1)) {
                *selectedIdx = (*selectedIdx + pageSize < fileCount) ? (uint16_t)(*selectedIdx + pageSize)
                                                                     : (uint16_t)(fileCount - 1);
            }
            if (pressed & (BUTTON_MASK_UP | BUTTON_MASK_DOWN | BUTTON_MASK_LEFT |
                           BUTTON_MASK_RIGHT | BUTTON_MASK_L1 | BUTTON_MASK_R1)) {
                sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
            }
            if (fileCount > 1 && (pressed & (BUTTON_MASK_L2 | BUTTON_MASK_R2))) {
                int dir = (pressed & BUTTON_MASK_R2) ? 1 : -1;
                uint16_t nextIdx = jumpAlphaIndex(fileCount, *selectedIdx, dir);
                if (nextIdx != *selectedIdx) {
                    *selectedIdx = nextIdx;
                    resetSelectionEffects();
                    sound_playOnChannel(&s_sfxClick, SFX_VOL, SFX_VOL, 0);
                }
                fileData *curFd = file_manager_get_file_data(*selectedIdx);
                if (curFd) {
                    s_alphaToastChar   = alphaBucket(curFd->filename);
                    s_alphaToastIsDir  = (curFd->flag == 1);
                    s_alphaToastFrames = 60;
                }
            }
            if (pressed & g_cfg.openMask) {
                fileData *fd = file_manager_get_file_data(*selectedIdx);
                if (strcmp(fd->filename, "No SD Card") != 0) {
                    *outAction = (fd->flag == 0) ? MENU_ACTION_OPEN_OPTIONS : MENU_ACTION_GOTO_DIRECTORY;
                    sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
                }
            }
        }
        if ((pressed & g_cfg.backMask) && s_dirDepth > 0) {
            *outAction = MENU_ACTION_GOTO_PARENT;
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        }
        if ((pressed & BUTTON_MASK_SQUARE) && s_dirDepth == 0 && !noSdState && *outAction == MENU_ACTION_NONE) {
            *outAction = MENU_ACTION_OPEN_PLAYER;
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        }
        if ((pressed & BUTTON_MASK_TRIANGLE) && !s_creditsOpen && *outAction == MENU_ACTION_NONE) {
            *outAction = MENU_ACTION_OPEN_SETTINGS;
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        }
        if ((pressed & BUTTON_MASK_SELECT) && !s_creditsOpen && *outAction == MENU_ACTION_NONE) {
            *outAction = MENU_ACTION_OPEN_TOOLS;
            sound_playOnChannel(&s_sfxSlide, SFX_VOL, SFX_VOL, 1);
        }
    }

    // Counter "X de Y"
    char cntBuf[32];
    uint16_t dispCount = noSdState ? 0u : fileCount;
    snprintf(cntBuf, sizeof(cntBuf), "%u %s %u",
             dispCount ? (unsigned)(*selectedIdx + 1) : 0u, g_lang->of, (unsigned)dispCount);
    pmPrintString(chain, &s_fontTex, styleFull ? 16 : 186, styleFull ? 16 : 56, cntBuf, 315);

    if (noSdState) {
        int w1 = pmMeasureString(g_lang->noSdCard);
        int x1 = boxX + (boxW - w1) / 2;
        if (x1 < boxX + 4) x1 = boxX + 4;
        int y1 = boxY + (boxH - 13) / 2;
        pmPrintString(chain, &s_fontTex, x1, y1, g_lang->noSdCard, boxX + boxW - 4);
    } else if (fileCount == 0) {
        pmPrintString(chain, &s_fontTex, 40, 40, g_lang->emptyFolder, maxTextX);
    } else {
        // Style 0: Draw & step async 128x128 cover art on the right
        if (!styleFull) {
            if (s_coverState == 4) {
                pmDrawTexture(chain, &s_coverTex, 185, 82);
            }
            if (s_overlay == OVERLAY_NONE && *outAction == MENU_ACTION_NONE) {
                stepAsyncCoverLoader(*selectedIdx);
            }
        }

        int start = 0;
        if (fileCount > pageSize) {
            start = (int)*selectedIdx - (pageSize / 2);
            if (start < 0) start = 0;
            if (start > (int)fileCount - pageSize) start = (int)fileCount - pageSize;
        }
        int visible = (int)fileCount - start;
        if (visible > pageSize) visible = pageSize;

        for (int i = 0; i < visible; i++) {
            uint16_t idx = (uint16_t)(start + i);
            fileData *fd = file_manager_get_file_data(idx);
            char icon = (fd->flag == 0) ? (char)0x8F : (char)0x92;
            const char *dispName = (strcmp(fd->filename, "No SD Card") == 0) ? g_lang->noSdCard : fd->filename;
            char line[300];
            snprintf(line, sizeof(line), "%c %s", icon, dispName);

            int rowY = boxY + i * 13;
            if (idx == *selectedIdx) {
                int w = pmMeasureString(line) + 2;
                if (w > boxW) {
                    if (s_scrollDelay == 0) {
                        s_scrollDelay = 15;
                        if (s_scrollOffset == 0 && s_scrollDir < 0) {
                            s_scrollDir = 1;
                            s_scrollDelay = 30;
                        } else {
                            s_scrollOffset += s_scrollDir;
                        }
                    }
                    int fnLen = (int)strlen(fd->filename);
                    if (s_scrollOffset < 0) s_scrollOffset = 0;
                    if (s_scrollOffset >= fnLen) s_scrollOffset = (fnLen > 0) ? (fnLen - 1) : 0;
                    snprintf(line, sizeof(line), "%c %s", icon, fd->filename + s_scrollOffset);
                    if ((pmMeasureString(line) < boxW - 6 || s_scrollOffset >= fnLen - 1) && s_scrollDir > 0) {
                        s_scrollDir = -1;
                        s_scrollDelay = 30;
                    }
                    w = boxW;
                }
                pmStepCursorAnimation();
                pmDrawSolidRect(chain, boxX, rowY, w, 13, g_cfg.cursor);
            }

            pmPrintString(chain, &s_fontTex, boxX + 1, rowY, line, maxTextX);
        }

        if (s_overlay == OVERLAY_NONE && s_alphaToastFrames > 0) {
            s_alphaToastFrames--;
            char toast[8];
            snprintf(toast, sizeof(toast), "%c %c",
                     s_alphaToastIsDir ? (char)0x92 : (char)0x8F, s_alphaToastChar);
            int tw = pmMeasureString(toast) + 10;
            int tx = boxX + boxW - tw - 4;
            int ty = boxY + 4;
            pmDrawBox(chain, tx, ty, tw, 16, true, g_cfg.filelist, false);
            pmPrintString(chain, &s_fontTex, tx + 5, ty + 2, toast, tx + tw - 2);
        }
    }

    // Bottom help bar (hidden while an overlay modal is open)
    if (s_overlay == OVERLAY_NONE) {
        if (s_dirDepth > 0) {
            char footer[128];
            if (fileCount > 0) {
                snprintf(footer, sizeof(footer), "%c %s   %c %s",
                         (char)g_cfg.openGlyph, g_lang->open,
                         (char)g_cfg.backGlyph, g_lang->back);
            } else {
                snprintf(footer, sizeof(footer), "%c %s",
                         (char)g_cfg.backGlyph, g_lang->back);
            }
            pmPrintString(chain, &s_fontTex, 10, 215, footer, 312);
        } else {
            char leftBuf[48];
            char toolsBuf[48];
            char cfgBuf[48];
            const char *items[4];
            int widths[4];
            int count = 0;
            if (fileCount > 0 && !noSdState) {
                snprintf(leftBuf, sizeof(leftBuf), "%c %s",
                         (char)g_cfg.openGlyph, g_lang->open);
                items[count++] = leftBuf;
            }
            snprintf(toolsBuf, sizeof(toolsBuf), "\x8c %s", g_lang->tools);
            items[count++] = toolsBuf;
            if (!noSdState) {
                items[count++] = "\x90 PicoPlayer";
            }
            snprintf(cfgBuf, sizeof(cfgBuf), "\x95 %s", g_lang->settings);
            items[count++] = cfgBuf;

            int totalW = 0;
            for (int i = 0; i < count; i++) {
                widths[i] = pmMeasureString(items[i]);
                totalW += widths[i];
            }
            int span = (SCREEN_WIDTH - 12) - totalW;
            int gap = (count > 1 && span > 0) ? (span / (count - 1)) : 2;
            int curX = 6;
            for (int i = 0; i < count; i++) {
                pmPrintString(chain, &s_fontTex, curX, 215, items[i], SCREEN_WIDTH - 2);
                curX += widths[i] + gap;
            }
        }
    }
}

static void leaveActiveOverlayForLid(void) {
    if (s_overlay == OVERLAY_NONE) return;
    cdromShellOpenSeen = true;
    switch (s_overlay) {
        case OVERLAY_PADTEST:  pmPadTestLeave();  break;
        case OVERLAY_VIDTEST:  pmVidTestLeave();  break;
        case OVERLAY_SPUTEST:  pmSpuTestLeave();  break;
        case OVERLAY_CDBENCH:  pmCdBenchLeave();  break;
        case OVERLAY_BIOSDUMP: pmBiosDumpLeave(); break;
        case OVERLAY_MCMAN:    pmMcManLeave();    break;
        default: break;
    }
    s_overlay = OVERLAY_NONE;
}

static bool pmPollLidOpen(void) {
    if (cdromShellOpenSeen) return true;
    if (cdromBusy || s_coverState == 2) return false;
    issueCDROMCommand(CDROM_CMD_NOP, NULL, 0);
    waitForINT3();
    return (cdromStatus & 0x10u) != 0;
}

static void pmHandleLidOpenModal(bool isPal, bool fromPlayer) {
    (void)isPal;
    (void)fromPlayer;
    cancelInFlightCover();
    cdromBusy = false;
    s_screensaverActive = false;
    s_autostartActive = false;

    drawNoticeModal(g_lang->lidOpened, g_lang->lidSwapHint, false);

    uint32_t frameCount = 0;
    int closedFrames = 0;
    for (;;) {
        pmModalAnimPumpIfActive();
        frameCount++;
        if ((frameCount % 6u) == 0u) {
            cdromShellOpenSeen = false;
            issueCDROMCommand(CDROM_CMD_NOP, NULL, 0);
            waitForINT3();
            if (cdromStatus & 0x10u) {
                closedFrames = 0;
            } else {
                closedFrames++;
            }
            if (closedFrames >= 3) {
                break;
            }
        }
    }

    /* Reloading phase: show loading modal, re-init CD-ROM, remount SD safely. */
    drawLoadingModal(g_lang->lidReloading, false);
    cdromShellOpenSeen = false;
    cdromBusy = false;
    initCDROM();

    issueCDROMCommand(CDROM_CMD_INIT, NULL, 0);
    waitForINT3();
    pmModalWaitInt2Ms(1000);

    uint8_t session = 1;
    issueCDROMCommand(CDROM_CMD_SETSESSION, &session, sizeof(session));
    waitForINT3();
    pmModalWaitInt2Ms(2000);

    pmModalPumpForMs(100);
    picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)((PICO_EXT_SD_REMOUNT << 1) | 1u));
    pmModalPumpForMs(20);

    /* Synchronized remount handshake: wait for the RP2040 to publish a fresh
     * "LST1" listing sector before releasing the command (no blind sleep). */
    {
        const uint32_t fps = pmModalIsPal() ? 50u : 60u;
        const uint32_t timeoutFrames = (2500u * fps + 999u) / 1000u;
        const uint32_t halfFrames = timeoutFrames / 2u;
        const uint32_t startVb = g_vblankCounter;
        bool resendDone = false;
        int int5Errors = 0;

        for (;;) {
            memset(s_listSecBuf, 0, sizeof(s_listSecBuf));
            startCDROMRead(PICO_LBA_LISTING, s_listSecBuf, 1, 2340, true, true);
            if (!waitingForInt5) {
                if (++int5Errors >= 2) {
                    break;
                }
            } else {
                int5Errors = 0;
                const uint8_t *payload = s_listSecBuf + 12;
                if (memcmp(payload + 2, "LST1", 4) == 0) {
                    break;
                }
            }

            const uint32_t elapsed = (uint32_t)(g_vblankCounter - startVb);
            if (!resendDone && elapsed >= halfFrames) {
                picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)((PICO_EXT_SD_REMOUNT << 1) | 1u));
                resendDone = true;
            }
            if (elapsed >= timeoutFrames) {
                break;
            }
            pmModalPumpForMs(15);
        }
    }

    picoSendCommand(PICO_CMD_NONE, 0);
    cdromShellOpenSeen = false;
}

DMAChain *pmGetScratchChain(void) {
    return &s_dmaChains[0];
}

int main(int argc, const char **argv) {
    (void)argc;
    (void)argv;
#ifdef PICO_MOCK_UI
    mockTtyPuts("MOCK_ENTRY_MAIN\n");
#endif

    COUNTERS[1].mode = 0x0100;
    s_dmaChains = (DMAChain *)malloc(sizeof(DMAChain) * 2);
    s_coverRaw  = (uint8_t *)malloc(COVER_PART_BYTES * COVER_PARTS);
    if (!s_dmaChains || !s_coverRaw) {
        for (;;) { __asm__ volatile(""); }
    }
    pmConfigInitDefaults();

    initIRQ();
#if DEBUG_LOGGING_ENABLED
    initSerialIO(115200);
#endif
    bool isPal = ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL);
    setupGPU(isPal ? GP1_MODE_PAL : GP1_MODE_NTSC, SCREEN_WIDTH, SCREEN_HEIGHT);

    DMA_DPCR |= DMA_DPCR_CH_ENABLE(DMA_GPU);
    GPU_GP1 = gp1_dmaRequestMode(GP1_DREQ_GP0_WRITE);
    GPU_GP1 = gp1_dispBlank(false);

    // Upload PM 8bpp Latin-1 13px font (96x196 @ 640,0; CLUT @ 640,196),
    // 4bpp PicoStation logo (128x20 @ 736,0), and 4bpp PlayStation DVD logo (64x48 @ 736,32)
    uploadIndexedTexture(&s_fontTex, pmFontTexture, pmFontPalette,
                         640, 0, 640, 196, 96, 196, GP0_COLOR_8BPP);
    pmPatchFontArrowGlyphs(pmFontTexture);
    uploadIndexedTexture(&s_logoTex, pmLogoTexture, pmLogoPalette,
                         736, 0, 736, 20, 128, 20, GP0_COLOR_4BPP);
    uploadIndexedTexture(&s_psLogoTex, pmPsLogoTexture, pmPsLogoPalette,
                         736, 32, 736, 80, PM_PSLOGO_W, PM_PSLOGO_H, GP0_COLOR_4BPP);

    initCDROM();
    initSPU();
    initControllerBus();

    sound_loadSoundFromBinary(click_sfx, &s_sfxClick);
    sound_loadSoundFromBinary(slide_sfx, &s_sfxSlide);

    // Check lid closed & sync TOC before reading config.ini / wallpaper / root listing
    waitUntilLidClosed(isPal);

    // Match official PM: do not probe memory cards with 0x81 0x53 / 0x81 0x20
    // on startup (sendGameID always sends 0x81 0x21 unconditionally to both ports).
    pmConfigLoad();
    /* Probe de wallpaper so no boot se estiver ligada; se desligada, e
     * adiada para a primeira abertura das Configuracoes (pm_settings.c),
     * preservando a visibilidade da opcao sem atrasar a splash. */
    if (g_cfg.wallpaper) {
        pmDetectWallpaper();
    }
    pmWallpaperLoad();
    pmSysInfoProbeEarly();
    waitForDMADone();
    waitForGP0Ready();
    sendGameID("PICO-00001", 0x03u);
    if (!pmSysInfoIsSdPresent()) {
        g_cfg.saveTarget = PM_SAVE_MC;
    }
    if (g_cfg.saveTarget == PM_SAVE_MC || !g_cfg.sdConfigFound) {
        bool mcLoaded = false;
        for (int attempt = 0; attempt < 15 && !mcLoaded; attempt++) {
            int waitMs = (attempt == 0) ? 250 : 60;
            if (attempt == 4) {
                sendGameID("PICO-00001", 0x03u);
                waitMs = 250;
            }
            for (int i = 0; i < waitMs; i++) {
                delayMicroseconds(1000);
            }
            mcLoaded = pmSettingsSyncOnBoot(NULL, NULL, 0, 0);
        }
        if (g_cfg.wallpaper && !g_cfg.hasWallpaperTex && g_cfg.wallpaperAvailable) {
            waitForDMADone();
            waitForGP0Ready();
            pmWallpaperLoad();
        }
    }
    pmSettingsApplyReleaseSeasonDefault();
    if (g_cfg.autostartSec > 0u && pmSysInfoIsSdPresent()) {
        static uint8_t s_lgSec[2352] __attribute__((aligned(4)));
        picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)(PICO_EXT_GET_LASTGAME << 1));
        for (int attempt = 0; attempt < 5; attempt++) {
            memset(s_lgSec, 0, sizeof(s_lgSec));
            startCDROMRead(PICO_LBA_LASTGAME, s_lgSec, 1, 2340, true, true);
            if (!waitingForInt5) break;
            const uint8_t *hdr = s_lgSec + 12;
            if (memcmp(hdr, "DEAD", 4) == 0) break;
            if (memcmp(hdr, "LSTG", 4) == 0) {
                if (hdr[21] != '\0') {
                    s_autostartMode = hdr[4];
                    memcpy(s_autostartCheatMask, hdr + 5, 16);
                    strncpy(s_autostartName, (const char *)(hdr + 21), sizeof(s_autostartName) - 1);
                    s_autostartName[sizeof(s_autostartName) - 1] = '\0';
                    s_autostartFrames = (uint32_t)g_cfg.autostartSec * (isPal ? 50u : 60u);
                    s_autostartActive = true;
                }
                break;
            }
            delayMicroseconds(5000);
        }
        picoSendCommand(PICO_CMD_NONE, 0);
    }
    initControllerBus();
    file_manager_init();

    bool secondFrame = false;
    MenuAction pendingAction = MENU_ACTION_GOTO_ROOT;
    uint16_t fileCount = 0;
    uint16_t selectedIdx = 0;
    uint16_t prevButtons = getButtons(g_cfg.openMask, g_cfg.backMask);

    for (;;) {
        s_frame++;
        // Drain any previous frame's GPU DMA before polling SIO0 so the PS1
        // bus is 100% idle during controller/BlueRetro exchange (eliminates
        // transient mid-scroll rumble blips).
        waitForDMADone();
        waitForGP0Ready();
        uint16_t buttons = (s_overlay == OVERLAY_PADTEST) ? 0u : getButtons(g_cfg.openMask, g_cfg.backMask);
        bool lidModalFromPlayer = false;

        if (s_playerOpen) {
            DMAChain *chain = &s_dmaChains[0];
            chain->nextPacket = chain->data;

            /* Player screensaver: the menu screensaver only ran in the
             * menu branch, so an idle stopped/paused player never showed
             * it (and a pad wake-up glitch could start playback by itself).
             * Same wake-latch discipline as the menu: first press wakes
             * and is swallowed until release. */
            if (s_screensaverActive) {
                bool lidOpen = false;
                if (cdromShellOpenSeen) {
                    lidOpen = true;
                } else if ((++s_lidPollTick % 15u) == 0u) {
                    lidOpen = pmPollLidOpen();
                }
                if (lidOpen) {
                    picoplayer_abort_for_lid();
                    s_playerOpen = false;
                    s_screensaverActive = false;
                    lidModalFromPlayer = true;
                    goto handle_lid_modal;
                }
                if (buttons != 0) {
                    s_screensaverActive = false;
                    s_idleFrames = 0;
                    s_ssWakeLatch = true;
                    buttons = 0;
                    s_playerLatchedPressed = 0;
                    picoplayer_restore_display();
                } else {
                    int drawX = secondFrame ? SCREEN_WIDTH : 0;
                    int dispX = secondFrame ? 0 : SCREEN_WIDTH;
                    chain = &s_dmaChains[secondFrame];
                    secondFrame = !secondFrame;
                    chain->nextPacket = chain->data;

                    uint32_t *ptr = allocatePacket(chain, 4);
                    ptr[0] = gp0_texpage(0, true, false);
                    ptr[1] = gp0_fbOffset1(drawX, 0);
                    ptr[2] = gp0_fbOffset2(drawX + SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
                    ptr[3] = gp0_fbOrigin(drawX, 0);

                    screensaverStepAndDraw(chain);
                    *(chain->nextPacket) = gp0_endTag(0);
                    waitForGP0Ready();
                    waitForVblank();
                    GPU_GP1 = gp1_fbOffset(dispX, 0);
                    sendLinkedList(chain->data);
                    prevButtons = 0;
                    continue;
                }
            } else if (s_ssWakeLatch) {
                if (buttons == 0) {
                    s_ssWakeLatch = false;
                    s_playerLatchedPressed = 0;
                } else {
                    buttons = 0;
                    s_playerLatchedPressed = 0;
                }
            }

            bool anyInput = (buttons | s_playerLatchedPressed) != 0;
            bool leave = picoplayer_update_and_draw(chain, &s_fontTex,
                                                    (uint16_t) (buttons | s_playerLatchedPressed),
                                                    s_playerPrev);
            s_playerLatchedPressed = 0;
            s_playerPrev = buttons;
            prevButtons  = buttons;
            /* Repesca apos o tick (decode do PiP estica a iteracao) e
             * lacheia bordas p/ o proximo frame: tap curto nao se perde
             * entre amostras mesmo com o loop lento. POREM so fora do
             * fullscreen: em FS o tick VLC+MDEC ja encosta no limiar do
             * present (2 VBlanks); o poll extra (~2 ms, IRQs mascaradas)
             * cruza o limiar e derruba quadros — na 2.4 esse poll nao
             * existia e o FS era liso. Em FS o poll do topo do loop ja
             * basta p/ SELECT/CIRCLE/START. */
            if (!picoplayer_is_video_fullscreen() && !picoplayer_is_scope() && !s_ssWakeLatch) {
                uint16_t nowB = getButtons(g_cfg.openMask, g_cfg.backMask);
                s_playerLatchedPressed |= (uint16_t) (~buttons & nowB);
            }

            if (leave) {
                if (picoplayer_exited_by_lid()) {
                    picoplayer_abort_for_lid();
                    s_playerOpen = false;
                    s_screensaverActive = false;
                    lidModalFromPlayer = true;
                    goto handle_lid_modal;
                }
                picoplayer_begin_exit();
                drawLoadingModal("PicoMenu", false);
                picoplayer_finish_exit();
                picoSendCommand(PICO_CMD_NONE, 0);
                pmModalPumpForMs(20);
                s_playerLatchedPressed = 0;
                if (g_cfg.wallpaper) {
                    pmWallpaperLoad();
                }
                fileCount = 0;
                for (int retry = 0; retry < 3 && fileCount == 0; retry++) {
                    if (retry > 0) {
                        uint8_t session = 1;
                        initCDROM();
                        issueCDROMCommand(CDROM_CMD_INIT, NULL, 0);
                        waitForINT3();
                        waitForINT2();
                        issueCDROMCommand(CDROM_CMD_SETSESSION, &session, sizeof(session));
                        waitForINT3();
                        pmModalWaitInt2Ms(2000);
                        pmModalPumpForMs(50);
                    }
                    fileCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
                }
                pmModalAnimStop();
                selectedIdx         = 0;
                s_dirDepth          = 0;
                s_playerOpen        = false;
                s_idleFrames        = 0;
                s_screensaverActive = false;
                s_ssWakeLatch       = false;
                secondFrame         = s_loadModalBuf;
                pendingAction       = MENU_ACTION_NONE;
                s_alphaToastFrames  = 0;
                resetSelectionEffects();
                continue;
            }

            bool hasChain   = (chain->nextPacket != chain->data);
            bool needFresh  = picoplayer_needs_fresh_vblank();
            bool inScope    = picoplayer_is_scope();

            if (inScope) {
                if (hasChain) {
                    *(chain->nextPacket) = gp0_endTag(0);
                    waitForGP0Ready();
                    sendLinkedList(chain->data);
                    waitForDMADone();
                    waitForGP0Ready();
                }
                {
                    /* Wait for a fresh VBlank edge via g_vblankCounter so fast
                     * patterns (<16 ms) hold 60 fps while heavy patterns that
                     * overran mid-scanout snap cleanly to the next VBlank
                     * instead of consuming a stale flag (0 tearing). */
                    uint32_t vbNow = g_vblankCounter;
                    while (g_vblankCounter == vbNow) {
                        __asm__ volatile("");
                    }
                    vblank = false;
                }
                picoplayer_present_vblank();
            } else {
                if (hasChain) {
                    *(chain->nextPacket) = gp0_endTag(0);
                    waitForGP0Ready();
                }
                if (needFresh || (hasChain && vblank)) {
                    /* Wait for a FRESH VBlank edge so both UI dirty rects (0.3 ms)
                     * and PiP MDEC upload (0.3..5.2 ms) start strictly at scanline
                     * 240 — ZERO list flicker AND ZERO PiP vertical tearing! */
                    vblank = false;
                    {
                        /* Spin puro (forma 2.4): polls de pad aqui dentro atrasavam
                         * o present p/ depois da borda do VBlank (frames perdidos
                         * em fullscreen — beta10). Taps durante o tick continuam
                         * cobertos pelo poll pos-tick acima (fora do fullscreen). */
                        while (!vblank) {
                            __asm__ volatile("");
                        }
                    }
                    vblank = false;
                } else {
                    waitForVblank();
                }
                /* In 640x480i interlaced mode, commit UI updates strictly at the start of
                 * an EVEN field (GP1 bit 13 == 0) so HDMI/TV weave deinterlacers always
                 * pair matching Even+Odd fields — eliminates 1px black combing stripes on
                 * the moving cursor and scrolling list items without affecting video PiP. */
                if (hasChain && !needFresh && !picoplayer_is_video_fullscreen() &&
                    (anyInput || !picoplayer_in_video_mode()) &&
                    (GPU_GP1 & GP1_STAT_FB_VRES_BITMASK) == GP1_STAT_FB_VRES_512 &&
                    (GPU_GP1 & GP1_STAT_DISP_FIELD_BITMASK) == GP1_STAT_DISP_FIELD_ODD) {
                    vblank = false;
                    while (!vblank) {
                        __asm__ volatile("");
                    }
                    vblank = false;
                }
                picoplayer_present_vblank();
                if (hasChain) {
                    sendLinkedList(chain->data);
                    if (needFresh) {
                        waitForDMADone();
                        waitForGP0Ready();
                    }
                }
                picoplayer_post_present();
            }

            /* Idle counting for the player screensaver (only when nothing
             * is playing: stopped/paused grid or paused video). */
            {
                const uint32_t ssTimeoutP = (uint32_t) g_cfg.screensaverSec * (isPal ? 50u : 60u);
                if (anyInput) {
                    s_idleFrames = 0;
                } else if (ssTimeoutP > 0u && !picoplayer_is_playing() &&
                           !picoplayer_in_video_mode()) {
                    if (++s_idleFrames >= ssTimeoutP) {
                        picoplayer_prepare_screensaver();
                        screensaverStart();
                        s_idleFrames = 0;
                    }
                } else {
                    s_idleFrames = 0;
                }
            }
            continue;
        }

#ifndef PICO_MOCK_UI
        if (s_overlay != OVERLAY_BOOTING) {
            bool lidOpen = false;
            if (cdromShellOpenSeen) {
                lidOpen = true;
            } else if (!cdromBusy && s_coverState != 2) {
                if (++s_lidPollTick >= 15u) {
                    s_lidPollTick = 0;
                    lidOpen = pmPollLidOpen();
                }
            }
            if (lidOpen) {
                leaveActiveOverlayForLid();
                lidModalFromPlayer = false;
                goto handle_lid_modal;
            }
        }
#endif

        int drawX = secondFrame ? SCREEN_WIDTH : 0;
        int dispX = secondFrame ? 0 : SCREEN_WIDTH;
        DMAChain *chain = &s_dmaChains[secondFrame];
        secondFrame = !secondFrame;

        // Build next frame into hidden backbuffer (drawX); display flip to the
        // completed frontbuffer (dispX) is deferred strictly inside VBlank below
        // so moving sprites (PlayStation DVD screensaver) NEVER tear!
        chain->nextPacket = chain->data;

        uint32_t *ptr = allocatePacket(chain, 4);
        int drawH = (s_overlay == OVERLAY_VIDTEST && isPal && pmVidTestIsFullscreenPattern()) ? 256 : SCREEN_HEIGHT;
        ptr[0] = gp0_texpage(0, true, false);
        ptr[1] = gp0_fbOffset1(drawX, 0);
        ptr[2] = gp0_fbOffset2(drawX + SCREEN_WIDTH - 1, drawH - 1);
        ptr[3] = gp0_fbOrigin(drawX, 0);

        // Autostart countdown modal (before directory listing / screensaver)
        if (s_autostartActive) {
            if (buttons != 0) {
                s_autostartActive = false;
                s_ssWakeLatch = true;
                playSfxSlide();
                buttons = 0;
            } else {
                const uint32_t fps = isPal ? 50u : 60u;
                uint32_t secsLeft = (s_autostartFrames + fps - 1u) / fps;
                if (s_autostartFrames > 0u) {
                    s_autostartFrames--;
                }
                if (!(s_overlay == OVERLAY_VIDTEST && pmVidTestIsFullscreenPattern())) {
                    drawMenuBackground(chain, true);
                }
                pmDrawBox(chain, 24, 68, 272, 100, true, g_cfg.filelist, false);
                pmDrawTexture(chain, &s_logoTex, 96, 76);
                if (g_cfg.snow == PM_SEASON_CHRISTMAS) {
                    drawSantaHat(chain, 96, 76);
                }
                char msg[56];
                const char *modeTag = (s_autostartMode == 2u) ? " (Cheats)"
                                    : (s_autostartMode == 1u) ? " (Full)"
                                                              : " (Fast)";
                snprintf(msg, sizeof(msg), g_lang->autostartInFmt, (unsigned)secsLeft, modeTag);
                pmPrintString(chain, &s_fontTex, 36, 108, msg, 286);
                pmPrintString(chain, &s_fontTex, 36, 126, s_autostartName, 286);
                pmPrintString(chain, &s_fontTex, 36, 148, g_lang->anyBtnCancel, 286);
                if (s_autostartFrames == 0u) {
                    s_autostartActive = false;
                    PmBootMode bmode = BOOT_MODE_FAST;
                    if (s_autostartMode == 2u) {
                        bmode = pmCheatsLoadForLastGame(s_autostartCheatMask) ? BOOT_MODE_CHEATS : BOOT_MODE_FAST;
                    } else if (s_autostartMode == 1u) {
                        bmode = BOOT_MODE_REGULAR;
                    }
                    pmBootStartLastGame(bmode, s_autostartName, 0x03u,
                                        g_cfg.optOverclock, g_cfg.optEdc, g_cfg.optBootsector);
                    s_overlay = OVERLAY_BOOTING;
                    pendingAction = MENU_ACTION_NONE;
                }
                *(chain->nextPacket) = gp0_endTag(0);
                waitForGP0Ready();
                waitForVblank();
                GPU_GP1 = gp1_fbOffset(dispX, 0);
                sendLinkedList(chain->data);
                prevButtons = buttons;
                continue;
            }
        }

        // Anti-Burn-in DVD Screensaver: configurable timeout via config.ini (default 60s; 0=off)
        const uint32_t ssTimeout = (uint32_t)g_cfg.screensaverSec * (isPal ? 50u : 60u);
        if (s_screensaverActive) {
            bool wakeInput = (s_overlay == OVERLAY_PADTEST) ? pmPadTestPollAnyWake() : (buttons != 0);
            if (wakeInput) {
                s_screensaverActive = false;
                s_idleFrames = 0;
                s_ssWakeLatch = true; // Keep swallowing input until all buttons are released!
                buttons = 0;
                if (s_overlay == OVERLAY_PADTEST) {
                    pmPadTestOnScreensaverWake();
                }
            } else {
                screensaverStepAndDraw(chain);
                *(chain->nextPacket) = gp0_endTag(0);
                waitForGP0Ready();
                waitForVblank();
                GPU_GP1 = gp1_fbOffset(dispX, 0);
                sendLinkedList(chain->data);
                prevButtons = 0;
                continue;
            }
        } else if (s_ssWakeLatch) {
            if (s_overlay == OVERLAY_PADTEST) {
                // Pad Tester handles its own wake latch via padPollRaw()
                s_ssWakeLatch = false;
            } else if (buttons == 0) {
                s_ssWakeLatch = false;
            } else {
                buttons = 0;
            }
            s_idleFrames = 0;
        } else if (ssTimeout > 0u &&
                   (s_overlay == OVERLAY_NONE ||
                    s_overlay == OVERLAY_SETTINGS ||
                    s_overlay == OVERLAY_OPTIONS ||
                    s_overlay == OVERLAY_TOOLS ||
                    s_overlay == OVERLAY_CHEATS ||
                    s_overlay == OVERLAY_PADTEST ||
                    (s_overlay == OVERLAY_VIDTEST && !pmVidTestIsFullscreenPattern()) ||
                    (s_overlay == OVERLAY_SPUTEST && !pmSpuTestIsPlaying()) ||
                    (s_overlay == OVERLAY_CDBENCH && !pmCdBenchIsRunning()) ||
                    (s_overlay == OVERLAY_BIOSDUMP && !pmBiosDumpIsBusy()) ||
                    (s_overlay == OVERLAY_MCMAN && !pmMcManIsBusy())) &&
                   pendingAction == MENU_ACTION_NONE) {
            bool hasInput = (s_overlay == OVERLAY_PADTEST) ? pmPadTestHasActivity() : (buttons != 0);
            if (hasInput) {
                s_idleFrames = 0;
            } else if (++s_idleFrames >= ssTimeout) {
                screensaverStart();
            }
        } else {
            s_idleFrames = 0;
        }

        // Refresh live RP2040 temperature every ~2 seconds while System Info is open
        if (s_sysInfoOpen && !s_screensaverActive && (++s_sysInfoRefreshTick >= (isPal ? 100u : 120u))) {
            s_sysInfoRefreshTick = 0;
            pmSysInfoRefreshLive();
        }

        if (!(s_overlay == OVERLAY_VIDTEST && pmVidTestIsFullscreenPattern()) &&
            s_overlay != OVERLAY_MCMAN) {
            drawMenuBackground(chain, true);
        }
#ifdef PICO_MOCK_UI
        // Automated D-pad + cover-interruption + Options + Credits stress script
        static uint32_t s_mockFrame = 0;
        s_mockFrame++;
        if (s_mockFrame == 1) {
            mockTtyPuts("MOCK_F1_START\n");
        } else if (s_mockFrame == 2) {
            mockTtyPuts("MOCK_F2_START\n");
        } else if (s_mockFrame == 11) {
            mockTtyPuts("MOCK_F11_COVER\n");
        } else if (s_mockFrame == 12 || s_mockFrame == 13 || s_mockFrame == 30 || s_mockFrame == 45 ||
            s_mockFrame == 60 || s_mockFrame == 75 || s_mockFrame == 90) {
            // Deliberately press DOWN right on frame 12 (while async cover READ_N is in flight!)
            buttons |= BUTTON_MASK_DOWN;
        } else if (s_mockFrame == 120) {
            buttons |= BUTTON_MASK_UP;
            mockTtyPuts("MOCK_DPAD_SURVIVED\n");
        } else if (s_mockFrame == 150) {
            buttons |= g_cfg.openMask; // Open Options on .cue item (selectedIdx=6)
        } else if (s_mockFrame == 165) {
            buttons |= BUTTON_MASK_DOWN;
            mockTtyPuts("MOCK_OPTIONS_OK\n");
        } else if (s_mockFrame == 180) {
            buttons |= g_cfg.backMask; // Close Options
        } else if (s_mockFrame == 200) {
            buttons |= BUTTON_MASK_SELECT; // Open Credits
            mockTtyPuts("MOCK_CREDITS_OK\n");
        } else if (s_mockFrame == 230) {
            buttons |= BUTTON_MASK_SELECT; // Close Credits
        } else if (s_mockFrame == 250) {
            mockTtyPuts("MOCK_FRAME_250_PASS\n");
            // Also verify PT-BR lang=8 selection + REAL Fast Boot (FUN_8001fd0c + 0x8000FF2C LoadExec!)
            pmLangSelect(8);
            mockTtyPuts(g_lang->loading);
            mockTtyPuts("\n");
            // Launch BOOT_MODE_FAST on our own ISO (reads SYSTEM.CNF -> SCES_313.37 -> sends GameID 0x21 -> runs trampoline LoadExec!)
            pendingAction = MENU_ACTION_MOUNT_FAST;
        }
#endif

        if (s_overlay == OVERLAY_NONE) {
            drawMainScreen(chain, buttons, prevButtons, &pendingAction, fileCount, &selectedIdx);
        } else if (s_overlay == OVERLAY_PADTEST) {
            bool stillOpen = pmPadTestDrawAndUpdate(chain, &s_fontTex, playSfxClick, playSfxSlide);
            if (!stillOpen) {
                pmPadTestLeave();
                s_overlay = OVERLAY_NONE;
                s_ssWakeLatch = true;
                s_idleFrames = 0;
                resetCoverIfNeeded();
            }
        } else if (s_overlay == OVERLAY_VIDTEST) {
            bool stillOpen = pmVidTestDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                                                    playSfxClick, playSfxSlide);
            if (!stillOpen) {
                pmVidTestLeave();
                s_overlay = OVERLAY_NONE;
                s_ssWakeLatch = true;
                s_idleFrames = 0;
                resetCoverIfNeeded();
            }
        } else if (s_overlay == OVERLAY_SPUTEST) {
            bool stillOpen = pmSpuTestDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                                                    playSfxClick, playSfxSlide);
            if (!stillOpen) {
                pmSpuTestLeave();
                s_overlay = OVERLAY_NONE;
                s_ssWakeLatch = true;
                s_idleFrames = 0;
                resetCoverIfNeeded();
            }
        } else if (s_overlay == OVERLAY_CDBENCH) {
            bool stillOpen = pmCdBenchDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                                                    playSfxClick, playSfxSlide);
            if (!stillOpen) {
                pmCdBenchLeave();
                s_overlay = OVERLAY_NONE;
                s_ssWakeLatch = true;
                s_idleFrames = 0;
                resetCoverIfNeeded();
            }
        } else if (s_overlay == OVERLAY_BIOSDUMP) {
            bool stillOpen = pmBiosDumpDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                                                     playSfxClick, playSfxSlide);
            if (!stillOpen) {
                pmBiosDumpLeave();
                s_overlay = OVERLAY_NONE;
                s_ssWakeLatch = true;
                s_idleFrames = 0;
                resetCoverIfNeeded();
            }
        } else if (s_overlay == OVERLAY_MCMAN) {
            bool stillOpen = pmMcManDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                                                  playSfxClick, playSfxSlide);
            if (!stillOpen) {
                pmMcManLeave();
                if (pmMcManDirChanged()) {
                    fileCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
                    selectedIdx = 0;
                    s_dirDepth = 0;
                }
                s_overlay = OVERLAY_NONE;
                s_ssWakeLatch = true;
                s_idleFrames = 0;
                resetCoverIfNeeded();
            }
        } else {
            // Render main list dimmed/static behind active modal
            drawMainScreen(chain, 0, 0, &pendingAction, fileCount, &selectedIdx);
            if (s_overlay == OVERLAY_OPTIONS) {
                drawOptionsOverlay(chain, buttons, prevButtons, &pendingAction);
            } else if (s_overlay == OVERLAY_CHEATS) {
                uint16_t rawIdx = file_manager_get_file_index(selectedIdx);
                int r = pmCheatsDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                                               rawIdx, &s_sfxClick, &s_sfxSlide);
                if (r == 1) {
                    s_overlay = OVERLAY_OPTIONS;
                } else if (r == 2) {
                    pendingAction = MENU_ACTION_MOUNT_CHEATS;
                    s_overlay = OVERLAY_NONE;
                }
            } else if (s_overlay == OVERLAY_BOOTING) {
                pmBootStepAndDraw(chain, &s_fontTex);
            } else if (s_overlay == OVERLAY_SETTINGS) {
                bool stillOpen = pmSettingsDrawAndUpdate(chain, &s_fontTex, buttons, prevButtons,
                    playSfxClick, playSfxSlide);
                if (!stillOpen) {
                    s_overlay = OVERLAY_NONE;
                    resetCoverIfNeeded();
                }
            } else if (s_overlay == OVERLAY_TOOLS) {
                drawToolsOverlay(chain, buttons, prevButtons, &pendingAction);
            }
        }

        *(chain->nextPacket) = gp0_endTag(0);
#ifdef PICO_MOCK_UI
        if (s_mockFrame <= 3) mockTtyPuts("MOCK_PRE_GP0\n");
#endif
        waitForGP0Ready();
#ifdef PICO_MOCK_UI
        if (s_mockFrame <= 3) mockTtyPuts("MOCK_PRE_VBLANK\n");
#endif
        waitForVblank();
#ifdef PICO_MOCK_UI
        if (s_mockFrame <= 3) mockTtyPuts("MOCK_POST_VBLANK\n");
#endif
        GPU_GP1 = gp1_fbOffset(dispX, 0);
        sendLinkedList(chain->data);
        prevButtons = buttons;

        if (pendingAction == MENU_ACTION_NONE) continue;
        if (cdromBusy) {
            cancelInFlightCover();
        }

        if (pendingAction == MENU_ACTION_GOTO_ROOT) {
#ifdef PICO_MOCK_UI
            mockTtyPuts("MOCK_GOTO_ROOT\n");
            static const char *const kMockItems[] = {
                "Resident Evil 2 - Dual Shock Ver. (USA)",
                "Resident Evil 3 - Nemesis (USA)",
                "Tomb Raider (USA) (v1.0)",
                "PaRappa the Rapper (USA)",
                "MediEvil (Europe)",
                "Crash Bandicoot (Europe) (No EDC)",
                "Castlevania - Symphony of the Night.cue",
                "Final Fantasy VII (Disc 1).cue",
                "Metal Gear Solid (Disc 1).cue",
                "Gran Turismo 2 (Simulation).cue"
            };
            fileCount = 0;
            for (int i = 0; i < 10; i++) {
                uint8_t isDir = (i < 6) ? 1 : 0;
                file_manager_init_file_data(fileCount, isDir, (char *)kMockItems[i],
                                            (uint16_t)strlen(kMockItems[i]));
                fileCount++;
            }
            file_manager_sort(fileCount);
            mockTtyPuts("MOCK_SORT_DONE\n");
#else
            cancelInFlightCover();
            fileCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
#endif
            selectedIdx = 0;
            s_dirDepth = 0;
            s_alphaToastFrames = 0;
            resetSelectionEffects();
        } else if (pendingAction == MENU_ACTION_GOTO_PARENT) {
            cancelInFlightCover();
            fileCount = pmLoadDirectoryListing(PICO_CMD_GOTO_PARENT, 0);
            if (s_dirDepth > 0) s_dirDepth--;
            selectedIdx = s_dirStack[s_dirDepth];
            if (selectedIdx >= fileCount && fileCount > 0) selectedIdx = 0;
            s_alphaToastFrames = 0;
            resetSelectionEffects();
        } else if (pendingAction == MENU_ACTION_GOTO_DIRECTORY) {
            cancelInFlightCover();
            uint16_t rawIdx = file_manager_get_file_index(selectedIdx);
            if (s_dirDepth < 16) s_dirStack[s_dirDepth++] = selectedIdx;
            fileCount = pmLoadDirectoryListing(PICO_CMD_GOTO_DIRECTORY, rawIdx);
            selectedIdx = 0;
            s_alphaToastFrames = 0;
            resetSelectionEffects();
        } else if (pendingAction == MENU_ACTION_BOOTLOADER) {
            picoSendCommand(PICO_CMD_BOOTLOADER, 0xBEEF);
        } else if (pendingAction == MENU_ACTION_OPEN_SYSINFO) {
            cancelInFlightCover();
            pmSysInfoOpen();
            s_sysInfoOpen = true;
            s_sysInfoRefreshTick = 0;
        } else if (pendingAction == MENU_ACTION_OPEN_SETTINGS) {
            cancelInFlightCover();
            s_overlay = OVERLAY_SETTINGS;
        } else if (pendingAction == MENU_ACTION_OPEN_TOOLS) {
            cancelInFlightCover();
            s_toolsSelected = 0;
            s_toolsStatus = NULL;
            s_overlay = OVERLAY_TOOLS;
        } else if (pendingAction == MENU_ACTION_OPEN_PADTEST) {
            cancelInFlightCover();
            pmPadTestEnter();
            s_overlay = OVERLAY_PADTEST;
        } else if (pendingAction == MENU_ACTION_OPEN_VIDTEST) {
            cancelInFlightCover();
            pmVidTestEnter();
            s_overlay = OVERLAY_VIDTEST;
        } else if (pendingAction == MENU_ACTION_OPEN_SPUTEST) {
            cancelInFlightCover();
            pmSpuTestEnter();
            s_overlay = OVERLAY_SPUTEST;
        } else if (pendingAction == MENU_ACTION_OPEN_CDBENCH) {
            cancelInFlightCover();
            pmCdBenchEnter();
            s_overlay = OVERLAY_CDBENCH;
        } else if (pendingAction == MENU_ACTION_OPEN_BIOSDUMP) {
            cancelInFlightCover();
            pmBiosDumpEnter();
            s_overlay = OVERLAY_BIOSDUMP;
        } else if (pendingAction == MENU_ACTION_OPEN_MCMAN) {
            cancelInFlightCover();
            pmMcManEnter(fileCount);
            s_overlay = OVERLAY_MCMAN;
        } else if (pendingAction == MENU_ACTION_OPEN_OPTIONS) {
            s_optSelected  = 0;
            s_launchOptOc  = g_cfg.optOverclock;
            s_launchOptEdc = g_cfg.optEdc;
            s_launchOptBs  = g_cfg.optBootsector;
            s_overlay = OVERLAY_OPTIONS;
        } else if (pendingAction == MENU_ACTION_OPEN_PLAYER) {
            cancelInFlightCover();
            if (pmSysInfoIsSdPresent()) {
                /* Show a clean "PicoPlayer / Aguarde, carregando..." modal on screen
                 * while picoplayer_enter() scans SD:/PicoPlayer/ and preloads covers. */
                drawLoadingModal("PicoPlayer", true);

                picoplayer_enter();
                pmModalAnimStop();
                s_playerOpen = true;
                s_playerPrev = buttons;
            }
        } else if (pendingAction == MENU_ACTION_OPEN_PLAYER_GAME) {
            cancelInFlightCover();
            /* Mount selected .cue image and open PicoPlayer 3.0 directly in
             * Game Video (STR/MDEC) mode without resetting the PS1! */
            fileData *fd    = file_manager_get_file_data(selectedIdx);
            uint16_t rawIdx = file_manager_get_file_index(selectedIdx);
            pmDrawLoadingProgress("PicoPlayer", 0, 0, 0);

            picoplayer_enter_game_video(rawIdx, fd ? fd->filename : NULL);
            pmModalAnimStop();
            s_playerOpen = true;
            s_playerPrev = buttons;
        } else if (pendingAction == MENU_ACTION_MOUNT_FAST ||
                   pendingAction == MENU_ACTION_MOUNT_REGULAR ||
                   pendingAction == MENU_ACTION_MOUNT_CHEATS) {
            cancelInFlightCover();
            PmBootMode mode = (pendingAction == MENU_ACTION_MOUNT_REGULAR) ? BOOT_MODE_REGULAR :
                               (pendingAction == MENU_ACTION_MOUNT_CHEATS)  ? BOOT_MODE_CHEATS  :
                                                                              BOOT_MODE_FAST;
            pmBootStart(mode, selectedIdx, 0x03u,
                        s_launchOptOc, s_launchOptEdc, s_launchOptBs);
            s_overlay = OVERLAY_BOOTING;
        }

        pendingAction = MENU_ACTION_NONE;
        continue;

    handle_lid_modal:
        if (s_overlay != OVERLAY_NONE) {
            leaveActiveOverlayForLid();
        }
        pmHandleLidOpenModal(isPal, lidModalFromPlayer);
        fileCount = 0;
        for (int retry = 0; retry < 3 && fileCount == 0; retry++) {
            if (retry > 0) {
                uint8_t session = 1;
                initCDROM();
                issueCDROMCommand(CDROM_CMD_INIT, NULL, 0);
                waitForINT3();
                waitForINT2();
                issueCDROMCommand(CDROM_CMD_SETSESSION, &session, sizeof(session));
                waitForINT3();
                pmModalWaitInt2Ms(2000);
                pmModalPumpForMs(50);
            }
            fileCount = pmLoadDirectoryListing(PICO_CMD_GOTO_ROOT, 0);
        }
        pmSysInfoProbeEarly();
        bool noSdAfterRemount = !pmSysInfoIsSdPresent();
        if (!noSdAfterRemount && fileCount == 1) {
            fileData *fd0 = file_manager_get_file_data(0);
            if (fd0 && strcmp(fd0->filename, "No SD Card") == 0) {
                noSdAfterRemount = true;
            }
        }
        if (noSdAfterRemount) {
            g_cfg.saveTarget = PM_SAVE_MC;
            g_cfg.hasWallpaperTex = false;
            g_cfg.wallpaperAvailable = false;
        } else {
            pmDetectWallpaper();
            if (g_cfg.wallpaper) {
                pmWallpaperLoad();
            }
        }
        pmModalAnimStop();
        selectedIdx = 0;
        s_dirDepth = 0;
        s_overlay = OVERLAY_NONE;
        s_sysInfoOpen = false;
        s_creditsOpen = false;
        s_idleFrames = 0;
        s_screensaverActive = false;
        s_ssWakeLatch = true;
        secondFrame = s_loadModalBuf;
        pendingAction = MENU_ACTION_NONE;
        s_alphaToastFrames = 0;
        resetSelectionEffects();
        if (lidModalFromPlayer) {
            s_playerOpen = false;
            s_playerPrev = 0;
            s_playerLatchedPressed = 0;
        }
        s_lidPollTick = 0;
        continue;
    }

    return 0;
}
