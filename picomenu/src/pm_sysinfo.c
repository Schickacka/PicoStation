#include "pm_sysinfo.h"

#include <stdio.h>
#include <string.h>

#include "ps1/cdrom.h"
#include "ps1/registers.h"
#include "psxproject/cdrom.h"
#include "psxproject/delay.h"
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_proto.h"
#include "pm_ui.h"

#define PICOSTATION_VER_SHORT "2.9"
#define PICOMENU_VER_SHORT    "2.8"
#define PICOPLAYER_VER_SHORT  "2.4"

typedef struct __attribute__((packed)) {
    char     magic[4];       /* "SYS1" */
    uint16_t structVer;      /* 2 */
    uint16_t cpuClockMhz;
    int16_t  tempDeciC;
    uint8_t  chipId;         /* 0=RP2040, 1=RP2350 */
    uint8_t  boardId;        /* 0=PU-18, 1=PU-8 */
    uint8_t  overclockBuild; /* 0=Stock, 1=OC */
    uint8_t  scexRegion;     /* 0=SCEA, 1=SCEE, 2=SCEI, 3=Universal */
    uint8_t  sdPresent;
    uint8_t  sdFsType;       /* 0=None, 1=FAT12, 2=FAT16, 3=FAT32, 4=exFAT */
    uint32_t sdTotalMB;
    uint32_t sdUsedMB;       /* Used MB (0xFFFFFFFF if unknown) */
    uint8_t  flags;          /* bit0=open-drain, bit1=SubQ CRC, bit2=LibCrypt SBI */
    uint8_t  reserved[3];
    char     fwVersion[16];
    uint16_t ramUsedKB;
    uint16_t ramTotalKB;
    uint16_t flashUsedKB;
    uint16_t flashTotalKB;
} PicoSysInfoPacket;

_Static_assert(sizeof(PicoSysInfoPacket) == 52u, "PicoSysInfoPacket must be 52 bytes");

typedef struct {
    bool     ps1Probed;
    uint32_t biosCrc32;
    char     biosVerDate[24];
    char     consoleRegion[20];
    char     videoMode[16];
    char     gpuRev[20];
    char     mechaconVer[24];

    bool              hasPicoInfo;
    PicoSysInfoPacket pico;
} SysInfoState;

static SysInfoState s_sys;
static uint8_t      s_sysSecBuf[2352] __attribute__((aligned(4)));

/* Fast 16-entry nibble IEEE 802.3 CRC32 (matches Redump / DuckStation / PSIO) */
static uint32_t calcBiosCrc32(void) {
    static const uint32_t kNibble[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
        0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
        0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
    };
    const volatile uint32_t *rom = (const volatile uint32_t *)0xBFC00000u;
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < (524288u / 4u); i++) {
        uint32_t w = rom[i];
        for (int b = 0; b < 4; b++) {
            uint8_t byte = (uint8_t)(w & 0xFFu);
            w >>= 8;
            crc ^= (uint32_t)byte;
            crc = (crc >> 4) ^ kNibble[crc & 0x0Fu];
            crc = (crc >> 4) ^ kNibble[crc & 0x0Fu];
        }
    }
    return ~crc;
}

static void parseBiosVersionString(char *outVerDate, size_t outSize) {
    /* Standard Sony PS1 BIOS string at 0xBFC7FF32:
     *   "System ROM Version 2.2 12/04/95 A" */
    char raw[40];
    const volatile uint8_t *p = (const volatile uint8_t *)0xBFC7FF32u;
    size_t n = 0;
    for (; n < sizeof(raw) - 1u; n++) {
        uint8_t c = p[n];
        if (c < 0x20u || c > 0x7Eu) break;
        raw[n] = (char)c;
    }
    raw[n] = '\0';

    if (strncmp(raw, "System ROM Version ", 19) == 0 && n > 20) {
        char trimmed[24];
        size_t len = n - 19u;
        if (len >= 2u && raw[n - 2u] == ' ') len -= 2u;
        if (len >= sizeof(trimmed)) len = sizeof(trimmed) - 1u;
        memcpy(trimmed, raw + 19, len);
        trimmed[len] = '\0';
        snprintf(outVerDate, outSize, "v%s", trimmed);
    } else if (n >= 4) {
        snprintf(outVerDate, outSize, "%.20s", raw);
    } else {
        snprintf(outVerDate, outSize, "--");
    }
}

static void probePs1HardwareOnce(void) {
    if (s_sys.ps1Probed) return;

    s_sys.biosCrc32 = calcBiosCrc32();
    parseBiosVersionString(s_sys.biosVerDate, sizeof(s_sys.biosVerDate));

    /* Console BIOS region char at 0xBFC7FF52 (exact ROM byte, no guesswork) */
    uint8_t reg = *(const volatile uint8_t *)0xBFC7FF52u;
    if (reg == 'J' || reg == 'I') {
        snprintf(s_sys.consoleRegion, sizeof(s_sys.consoleRegion), "NTSC-J (SCEI)");
    } else if (reg == 'A') {
        snprintf(s_sys.consoleRegion, sizeof(s_sys.consoleRegion), "NTSC-U (SCEA)");
    } else if (reg == 'E') {
        snprintf(s_sys.consoleRegion, sizeof(s_sys.consoleRegion), "PAL (SCEE)");
    } else if (reg == 'D') {
        snprintf(s_sys.consoleRegion, sizeof(s_sys.consoleRegion), "DTL / Debug");
    } else {
        snprintf(s_sys.consoleRegion, sizeof(s_sys.consoleRegion), "0x%02X", (unsigned)reg);
    }

    bool isPal = ((GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL);
    snprintf(s_sys.videoMode, sizeof(s_sys.videoMode), "%s", isPal ? "PAL 50Hz" : "NTSC 60Hz");

    /* GPU Revision probe via GP1(0x10) Get GPU Info param 7 (returns 2 on GPUv2 208-pin) */
    waitForDMADone();
    waitForGP0Ready();
    GPU_GP1 = 0x10000007u;
    delayMicroseconds(5);
    uint32_t gpuType = GPU_GP0;
    snprintf(s_sys.gpuRev, sizeof(s_sys.gpuRev), "%s",
             ((gpuType & 0xFFu) == 2u) ? "GPUv2 (208-pin)" : "GPUv0 (160-pin)");

    /* Mechacon / CD-ROM HC05 version via CDROM_CMD_TEST(0x20) */
    snprintf(s_sys.mechaconVer, sizeof(s_sys.mechaconVer), "--");
    if (!cdromBusy) {
        uint8_t sub = 0x20u;
        issueCDROMCommand(CDROM_CMD_TEST, &sub, 1);
        for (int w = 0; w < 5000 && waitingForInt3 && waitingForInt5; w++) {
            delayMicroseconds(100);
        }
        if (!waitingForInt3 && cdromRespLength >= 4) {
            snprintf(s_sys.mechaconVer, sizeof(s_sys.mechaconVer),
                     "%02X/%02X/%02X v%02X",
                     (unsigned)cdromResponse[0],
                     (unsigned)cdromResponse[1],
                     (unsigned)cdromResponse[2],
                     (unsigned)cdromResponse[3]);
        }
    }

    s_sys.ps1Probed = true;
}

static void fetchPicoTelemetry(void) {
#ifdef PICO_MOCK_UI
    memset(&s_sys.pico, 0, sizeof(s_sys.pico));
    memcpy(s_sys.pico.magic, "SYS1", 4);
    s_sys.pico.structVer      = 2;
    s_sys.pico.cpuClockMhz    = 270;
    s_sys.pico.tempDeciC      = 384;
    s_sys.pico.chipId         = 0;
    s_sys.pico.boardId        = 1;
    s_sys.pico.overclockBuild = 1;
    s_sys.pico.scexRegion     = 2;
    s_sys.pico.sdPresent      = 1;
    s_sys.pico.sdFsType       = 3;
    s_sys.pico.sdTotalMB      = 30436;
    s_sys.pico.sdUsedMB       = 14540;
    s_sys.pico.flags          = (1u << 2);
    snprintf(s_sys.pico.fwVersion, sizeof(s_sys.pico.fwVersion), PICOSTATION_VER_SHORT);
    s_sys.pico.ramUsedKB      = 245;
    s_sys.pico.ramTotalKB     = 264;
    s_sys.pico.flashUsedKB    = 591;
    s_sys.pico.flashTotalKB   = 2048;
    s_sys.hasPicoInfo = true;
    return;
#else
    picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)(PICO_EXT_GET_SYSINFO << 1));
    for (int attempt = 0; attempt < 12; attempt++) {
        memset(s_sysSecBuf, 0, 128);
        startCDROMRead(PICO_LBA_SYSINFO, s_sysSecBuf, 1, 2340, true, true);
        if (!waitingForInt5) {
            break;
        }
        const uint8_t *hdr = s_sysSecBuf + 12;
        if (memcmp(hdr, "SYS1", 4) == 0) {
            memcpy(&s_sys.pico, hdr, sizeof(s_sys.pico));
            s_sys.pico.fwVersion[sizeof(s_sys.pico.fwVersion) - 1u] = '\0';
            s_sys.hasPicoInfo = true;
            break;
        }
        delayMicroseconds(10000);
    }
    /* Always disarm MenuDataKind::SYSINFO / PROCESS_FILES cleanly (matches pmConfigLoad) */
    picoSendCommand(PICO_CMD_NONE, 0);
#endif
}

void pmSysInfoProbeEarly(void) {
    fetchPicoTelemetry();
}

bool pmSysInfoIsOverclockBuild(void) {
    return s_sys.hasPicoInfo && (s_sys.pico.overclockBuild != 0u);
}

bool pmSysInfoIsSdPresent(void) {
    return !s_sys.hasPicoInfo || (s_sys.pico.sdPresent != 0u);
}

void pmSysInfoOpen(void) {
    probePs1HardwareOnce();
    fetchPicoTelemetry();
}

void pmSysInfoRefreshLive(void) {
    if (!cdromBusy) {
        fetchPicoTelemetry();
    }
}

static void formatSizeMB(uint32_t mb, char *out, size_t outSize) {
    if (mb >= 1024u) {
        uint32_t gbInt = mb / 1024u;
        uint32_t gbDec = ((mb % 1024u) * 10u) / 1024u;
        snprintf(out, outSize, "%u.%u GB", (unsigned)gbInt, (unsigned)gbDec);
    } else {
        snprintf(out, outSize, "%u MB", (unsigned)mb);
    }
}

typedef struct {
    const char *regionLbl;
    const char *videoLbl;
    const char *profileLbl;
    const char *subqOn;
    const char *subqStd;
    const char *noTelemetry;
} SysInfoUiStrings;

static const SysInfoUiStrings s_siUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */ { "Regi\xe3""o", "V\xed""deo", "Perfil", "Ativo", "Padr\xe3""o", "Telemetria RP2040: Indispon\xed""vel (Emulador)" },
    /* 1: EN    */ { "Region", "Video", "Profile", "Active", "Default", "RP2040 Telemetry: Unavailable (Emulator)" },
    /* 2: DE    */ { "Region", "Video", "Profil", "Aktiv", "Standard", "RP2040-Telemetrie: Nicht verf. (Emulator)" },
    /* 3: ES    */ { "Regi\xf3""n", "V\xed""deo", "Perfil", "Activo", "Est\xe1""ndar", "Telemetr\xed""a RP2040: No disp. (Emulador)" },
    /* 4: FR    */ { "R\xe9""gion", "Vid\xe9""o", "Profil", "Actif", "D\xe9""faut", "T\xe9""l\xe9""m\xe9""trie RP2040: Indisp. (\xc9""mulateur)" },
    /* 5: IT    */ { "Regione", "Video", "Profilo", "Attivo", "Predef.", "Telemetria RP2040: Non disp. (Emulatore)" },
    /* 6: NL    */ { "Regio", "Video", "Profiel", "Actief", "Standaard", "Geen RP2040-telemetrie (emulator)" }
};

void pmSysInfoDraw(DMAChain *chain, const TextureInfo *fontTex, const TextureInfo *logoTex) {
    /* Strict 2-column tabular layout (no cascading columns!) */
    const int col1X   = 14;
    const int col1Max = 162;
    const int col2X   = 166;
    const int col2Max = 308;

    pmDrawTexture(chain, logoTex, 96, 8);
    pmDrawBox(chain, 8, 34, 304, 176, true, g_cfg.filelist, true);

    static const RgbColor kTitleBg = { 28, 52, 108 };
    static const RgbColor kDivCol  = { 72, 104, 168 };
    const SysInfoUiStrings *siUi = &s_siUi[pmLangIndex6()];
    pmDrawSolidRect(chain, 10, 36, 300, 15, kTitleBg);
    RgbColor savedText = g_cfg.text;
    g_cfg.text = (RgbColor){ 0xFF, 0xFF, 0xFF };
    pmPrintString(chain, fontTex, 14, 37, g_lang->sysInfoTitle, 306);
    g_cfg.text = savedText;

    int y = 53;
    char c1[64];
    char c2[64];

    /* --- Section 1: PlayStation 1 Hardware (100% direct silicon reads) --- */
    snprintf(c1, sizeof(c1), "BIOS: %s", s_sys.biosVerDate);
    snprintf(c2, sizeof(c2), "%s: %s", siUi->regionLbl, s_sys.consoleRegion);
    pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
    pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
    y += 13;

    snprintf(c1, sizeof(c1), "BIOS CRC32: %08X", (unsigned)s_sys.biosCrc32);
    snprintf(c2, sizeof(c2), "%s: %s", siUi->videoLbl, s_sys.videoMode);
    pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
    pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
    y += 13;

    snprintf(c1, sizeof(c1), "GPU: %s", s_sys.gpuRev);
    snprintf(c2, sizeof(c2), "RAM: 2MB / VRAM: 1MB");
    pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
    pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
    y += 13;

    snprintf(c1, sizeof(c1), "HC05: %s", s_sys.mechaconVer);
    snprintf(c2, sizeof(c2), "CPU: R3000A 33.8MHz");
    pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
    pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
    y += 15;

    /* Clean horizontal divider */
    pmDrawSolidRect(chain, 14, y, 292, 1, kDivCol);
    y += 4;

    /* --- Section 2: PicoStation / RP2040 Telemetry --- */
    if (s_sys.hasPicoInfo) {
        const PicoSysInfoPacket *p = &s_sys.pico;
        const char *chip  = (p->chipId == 1u) ? "RP2350" : "RP2040";
        const char *board = (p->boardId == 1u) ? "PU-8" : "PU-18";
        const char *oc    = (p->overclockBuild != 0u) ? "OC" : (pmLangCurrent() == PM_LANG_NL ? "Std." : "Stock");
        const char *scex  = (p->scexRegion == 0u) ? "SCEA" :
                            (p->scexRegion == 1u) ? "SCEE" :
                            (p->scexRegion == 2u) ? "SCEI" : (pmLangCurrent() == PM_LANG_NL ? "Univ." : "Universal");
        const char *fsStr = (p->sdFsType == 1u) ? "FAT12" :
                            (p->sdFsType == 2u) ? "FAT16" :
                            (p->sdFsType == 3u) ? "FAT32" :
                            (p->sdFsType == 4u) ? "exFAT" : "--";

        snprintf(c1, sizeof(c1), "Firmware: %s",
                 p->fwVersion[0] ? p->fwVersion : PICOSTATION_VER_SHORT);
        snprintf(c2, sizeof(c2), "Menu %s / Player %s",
                 PICOMENU_VER_SHORT, PICOPLAYER_VER_SHORT);
        pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
        pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
        y += 13;

        snprintf(c1, sizeof(c1), "%s: %s %s (%s)", siUi->profileLbl, board, oc, scex);
        snprintf(c2, sizeof(c2), "Chip: %s @ %uMHz", chip, (unsigned)p->cpuClockMhz);
        pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
        pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
        y += 13;

        if (p->structVer >= 2u && p->ramTotalKB > 0u && p->flashTotalKB > 0u) {
            uint32_t ramPct = ((uint32_t)p->ramUsedKB * 100u + (p->ramTotalKB / 2u)) / p->ramTotalKB;
            uint32_t flPct  = ((uint32_t)p->flashUsedKB * 100u + (p->flashTotalKB / 2u)) / p->flashTotalKB;
            if (ramPct > 100u) ramPct = 100u;
            if (flPct > 100u)  flPct = 100u;
            snprintf(c1, sizeof(c1), "RAM: %u%% (%u/%uKB)",
                     (unsigned)ramPct, (unsigned)p->ramUsedKB, (unsigned)p->ramTotalKB);
            snprintf(c2, sizeof(c2), "Flash: %u%% (%u/%uKB)",
                     (unsigned)flPct, (unsigned)p->flashUsedKB, (unsigned)p->flashTotalKB);
            pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
            pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
            y += 13;
        }

        int tAbs = (p->tempDeciC < 0) ? -p->tempDeciC : p->tempDeciC;
        snprintf(c1, sizeof(c1), "Temp.: %s%d.%d C",
                 (p->tempDeciC < 0) ? "-" : "", tAbs / 10, tAbs % 10);
        snprintf(c2, sizeof(c2), "LibCrypt: SBI/LSD");
        pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
        pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
        y += 13;

        snprintf(c1, sizeof(c1), "SCEX: %s", (p->flags & 1u) ? "Open-Drain" : "Push-Pull");
        snprintf(c2, sizeof(c2), "SubQ CRC: %s", (p->flags & 2u) ? siUi->subqOn : siUi->subqStd);
        pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
        pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
        y += 14;

        char sdLine[80];
        if (p->sdPresent && p->sdTotalMB > 0u) {
            char tot[20];
            formatSizeMB(p->sdTotalMB, tot, sizeof(tot));
            if (p->sdUsedMB != 0xFFFFFFFFu && p->sdUsedMB <= p->sdTotalMB) {
                char used[20];
                formatSizeMB(p->sdUsedMB, used, sizeof(used));
                uint32_t pct = (uint32_t)(((uint64_t)p->sdUsedMB * 100u + (p->sdTotalMB / 2u)) / p->sdTotalMB);
                if (pct > 100u) pct = 100u;
                snprintf(sdLine, sizeof(sdLine), "SD (%s): %u%% (%s %s %s)",
                         fsStr, (unsigned)pct, used, g_lang->of, tot);
            } else {
                snprintf(sdLine, sizeof(sdLine), "SD (%s): %s", fsStr, tot);
            }
        } else {
            snprintf(sdLine, sizeof(sdLine), "SD: %s", g_lang->noSdCard);
        }
        pmPrintString(chain, fontTex, col1X, y, sdLine, col2Max);
    } else {
        snprintf(c1, sizeof(c1), "Firmware: %s", PICOSTATION_VER_SHORT);
        snprintf(c2, sizeof(c2), "Menu %s / Player %s",
                 PICOMENU_VER_SHORT, PICOPLAYER_VER_SHORT);
        pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
        pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
        y += 16;
        pmPrintString(chain, fontTex, col1X, y, siUi->noTelemetry, col2Max);
        y += 16;
        snprintf(c1, sizeof(c1), "LibCrypt: SBI/LSD");
        snprintf(c2, sizeof(c2), "MDEC: BS v1/v2/v3 + XA");
        pmPrintString(chain, fontTex, col1X, y, c1, col1Max);
        pmPrintString(chain, fontTex, col2X, y, c2, col2Max);
    }

    char foot[64];
    snprintf(foot, sizeof(foot), "%c %s", (char)g_cfg.backGlyph, g_lang->back);
    pmPrintString(chain, fontTex, 10, 215, foot, 312);
}
