#include "pm_biosdump.h"

#include <stdio.h>
#include <string.h>

#include "controller.h"
#include "pm_config.h"
#include "pm_crc32.h"
#include "pm_lang.h"
#include "pm_sdio.h"
#include "pm_ui.h"
#include "psxproject/cdrom.h"

#define BIOS_ROM_ADDR   0xBFC00000u
#define BIOS_ROM_SIZE   524288u
#define BIOS_CHUNKS     (BIOS_ROM_SIZE / PM_SDIO_CHUNK_SIZE) /* 256 */

typedef enum {
    BD_IDLE = 0,
    BD_OPENING,
    BD_DUMPING,
    BD_CLOSING,
    BD_DONE,
    BD_ERROR,
    BD_CANCELLED
} BiosDumpState;

typedef struct {
    const char *title;
    const char *lblVer;
    const char *lblReg;
    const char *lblCrc;
    const char *lblFile;
    const char *lblStatusIdle;
    const char *lblStatusOpen;
    const char *lblStatusDump;
    const char *lblStatusClose;
    const char *lblStatusOk;
    const char *lblStatusCancel;
    const char *lblErrProto;
    const char *lblErrNoSd;
    const char *lblErrWrite;
    const char *lblErrCrc;
    const char *lblErrNoRam;
    const char *footStart;
    const char *footCancel;
    const char *footBack;
} BiosDumpStrings;

/* Latin-1 encoded to match pmFontSprites (0x21..0xFF). */
static const BiosDumpStrings s_bdUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        "BIOS Dumper", "BIOS:", "Regi\xe3""o:", "CRC32:", "Destino:",
        "Pronto para gravar 512 KB no SD", "Abrindo em /Dumps/BIOS/...",
        "Gravando ROM no cart\xe3""o SD...", "Verificando e fechando...",
        "Dump OK - CRC32 verificado!", "Dump cancelado.",
        "Requer PicoStation FW 2.9+", "Cart\xe3""o SD n\xe3""o encontrado",
        "Erro de grava\xe7\xe3""o no SD", "Falha na verifica\xe7\xe3""o CRC32",
        "Mem\xf3""ria RAM insuficiente",
        "Iniciar Dump", "Cancelar", "Voltar"
    },
    /* 1: EN */
    {
        "BIOS Dumper", "BIOS:", "Region:", "CRC32:", "Output:",
        "Ready to dump 512 KB to SD", "Opening in /Dumps/BIOS/...",
        "Dumping ROM to SD card...", "Verifying and closing...",
        "Dump OK - CRC32 verified!", "Dump cancelled.",
        "Requires PicoStation FW 2.9+", "SD card not found",
        "SD write error", "CRC32 verification failed",
        "Not enough RAM",
        "Start Dump", "Cancel", "Back"
    },
    /* 2: DE */
    {
        "BIOS Dumper", "BIOS:", "Region:", "CRC32:", "Ziel:",
        "Bereit: 512 KB auf SD sichern", "Ziel /Dumps/BIOS/ ge\xf6""ffnet",
        "ROM wird auf SD geschrieben...", "Pr\xfc""fe und schlie\xdf""e...",
        "Dump OK - CRC32 best\xe4""tigt!", "Dump abgebrochen.",
        "Erfordert PicoStation FW 2.9+", "SD-Karte nicht gefunden",
        "SD-Schreibfehler", "CRC32-Pr\xfc""fung fehlgeschlagen",
        "Zu wenig RAM",
        "Start", "Abbruch", "Zur\xfc""ck"
    },
    /* 3: ES */
    {
        "BIOS Dumper", "BIOS:", "Regi\xf3""n:", "CRC32:", "Destino:",
        "Listo para guardar 512 KB en SD", "Abriendo en /Dumps/BIOS/...",
        "Volcando ROM a la tarjeta SD...", "Verificando y cerrando...",
        "Dump OK - CRC32 verificado!", "Volcado cancelado.",
        "Requiere PicoStation FW 2.9+", "Tarjeta SD no encontrada",
        "Error de escritura en SD", "Fallo al verificar CRC32",
        "Memoria RAM insuficiente",
        "Iniciar", "Cancelar", "Volver"
    },
    /* 4: FR */
    {
        "BIOS Dumper", "BIOS:", "R\xe9""gion:", "CRC32:", "Fichier:",
        "Pr\xea""t: 512 Ko vers la carte SD", "Ouvert: /Dumps/BIOS/...",
        "Copie de la ROM sur SD...", "V\xe9""rification et fermeture...",
        "Dump OK - CRC32 v\xe9""rifi\xe9""!", "Copie annul\xe9""e.",
        "Requiert PicoStation FW 2.9+", "Carte SD introuvable",
        "Erreur d'\xe9""criture SD", "Echec v\xe9""rification CRC32",
        "RAM insuffisante",
        "D\xe9""marrer", "Annuler", "Retour"
    },
    /* 5: IT */
    {
        "BIOS Dumper", "BIOS:", "Regione:", "CRC32:", "File:",
        "Pronto: 512 KB su scheda SD", "Apertura /Dumps/BIOS/...",
        "Scrittura ROM su scheda SD...", "Verifica e chiusura...",
        "Dump OK - CRC32 verificato!", "Operazione annullata.",
        "Richiede PicoStation FW 2.9+", "Scheda SD non trovata",
        "Errore scrittura SD", "Verifica CRC32 fallita",
        "RAM insufficiente",
        "Avvia", "Annulla", "Indietro"
    },
    /* 6: NL */
    {
        "BIOS-dump", "BIOS:", "Regio:", "CRC32:", "Doel:",
        "Klaar voor 512 KB naar SD", "/Dumps/BIOS/ openen...",
        "ROM naar SD schrijven...", "Controleren en sluiten...",
        "Dump klaar - CRC32 klopt!", "Dump geannuleerd.",
        "PicoStation FW 2.9+ vereist", "Geen SD-kaart",
        "Schrijffout op SD", "CRC32 klopt niet",
        "Te weinig RAM",
        "Dump starten", "Annuleren", "Terug"
    }
};

static bool          s_memErr = false;
static bool          s_sdioWriteActive = false;
static BiosDumpState s_state = BD_IDLE;
static uint32_t      s_romCrc = 0;
static uint16_t      s_chunkIdx = 0;
static uint8_t       s_lastErr = 0;
static char          s_verStr[24];
static char          s_regStr[16];
static char          s_fileName[40];
static char          s_errDetail[48];

static bool bdIsLightTheme(void) {
    int lum = (int)g_cfg.filelist.r * 3 + (int)g_cfg.filelist.g * 6 + (int)g_cfg.filelist.b;
    return lum > 1300;
}

static void bdPrintColor(DMAChain *chain, const TextureInfo *font, int x, int y,
                         const char *str, int maxX, RgbColor col) {
    RgbColor prev = g_cfg.text;
    g_cfg.text = col;
    pmPrintString(chain, font, x, y, str, maxX);
    g_cfg.text = prev;
}

static const BiosDumpStrings *bdLang(void) {
    return &s_bdUi[pmLangIndex6()];
}

static void bdProbeRom(void) {
    /* Version string at 0xBFC7FF32 */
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
        size_t len = n - 19u;
        if (len >= 2u && raw[n - 2u] == ' ') len -= 2u;
        if (len >= sizeof(s_verStr) - 1u) len = sizeof(s_verStr) - 2u;
        s_verStr[0] = 'v';
        memcpy(s_verStr + 1, raw + 19, len);
        s_verStr[1 + len] = '\0';
    } else if (n >= 4) {
        snprintf(s_verStr, sizeof(s_verStr), "%.20s", raw);
    } else {
        snprintf(s_verStr, sizeof(s_verStr), "N/D");
    }

    uint8_t reg = *(const volatile uint8_t *)0xBFC7FF52u;
    const char *regTag = "UNK";
    if (reg == 'J' || reg == 'I') {
        snprintf(s_regStr, sizeof(s_regStr), "NTSC-J (SCEI)");
        regTag = "NTSC-J";
    } else if (reg == 'A') {
        snprintf(s_regStr, sizeof(s_regStr), "NTSC-U (SCEA)");
        regTag = "NTSC-U";
    } else if (reg == 'E') {
        snprintf(s_regStr, sizeof(s_regStr), "PAL (SCEE)");
        regTag = "PAL";
    } else if (reg == 'D') {
        snprintf(s_regStr, sizeof(s_regStr), "DTL / Debug");
        regTag = "DTL";
    } else {
        snprintf(s_regStr, sizeof(s_regStr), "0x%02X", (unsigned)reg);
    }

    s_romCrc = pmCrc32((const uint8_t *)BIOS_ROM_ADDR, BIOS_ROM_SIZE);
    snprintf(s_fileName, sizeof(s_fileName), "BIOS_%s_%08lX.bin", regTag, (unsigned long)s_romCrc);
}

void pmBiosDumpEnter(void) {
    s_state = BD_IDLE;
    s_sdioWriteActive = false;
    s_chunkIdx = 0;
    s_lastErr = 0;
    s_errDetail[0] = '\0';
    s_memErr = !pmSdioBeginSession();
    bdProbeRom();
    if (s_memErr) {
        const BiosDumpStrings *ui = bdLang();
        s_lastErr = 0;
        snprintf(s_errDetail, sizeof(s_errDetail), "%s", ui->lblErrNoRam);
        s_state = BD_ERROR;
        return;
    }
    pmSdioSyncSeq();
}

void pmBiosDumpLeave(void) {
    if (!cdromShellOpenSeen && (s_sdioWriteActive || s_state == BD_OPENING || s_state == BD_DUMPING || s_state == BD_CLOSING)) {
        PmSdioStatus st;
        pmSdioCloseWrite(true, 0, 0, &st);
    }
    s_sdioWriteActive = false;
    pmSdioEndSession();
    s_memErr = false;
    s_state = BD_IDLE;
}

bool pmBiosDumpIsBusy(void) {
    return (s_state == BD_OPENING || s_state == BD_DUMPING || s_state == BD_CLOSING);
}

static void bdSetError(uint8_t errCode, const char *detail) {
    s_lastErr = errCode;
    if (detail) {
        snprintf(s_errDetail, sizeof(s_errDetail), "%s", detail);
    } else {
        s_errDetail[0] = '\0';
    }
    s_state = BD_ERROR;
}

bool pmBiosDumpDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                             uint16_t buttons, uint16_t prevButtons,
                             void (*sfxClick)(void), void (*sfxSlide)(void)) {
    const BiosDumpStrings *ui = bdLang();
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    bool busy = pmBiosDumpIsBusy();

    if (!busy && (pressed & g_cfg.backMask)) {
        if (sfxSlide) sfxSlide();
        return false;
    }

    if (busy && (pressed & g_cfg.backMask)) {
        PmSdioStatus st;
        if (pmSdioCloseWrite(true, 0, 0, &st)) {
            s_sdioWriteActive = false;
        }
        s_state = BD_CANCELLED;
        if (sfxSlide) sfxSlide();
    } else if (!busy && !s_memErr && (pressed & g_cfg.openMask)) {
        s_chunkIdx = 0;
        s_lastErr = 0;
        s_errDetail[0] = '\0';
        s_sdioWriteActive = true;
        s_state = BD_OPENING;
        if (sfxClick) sfxClick();
    } else {
        /* Incremental state machine (1 chunk per frame keeps UI responsive). */
        if (s_state == BD_OPENING) {
            PmSdioStatus st;
            if (!pmSdioOpenWrite(0, s_fileName, &st)) {
                bdSetError(st.state, (st.state == PM_SDIO_ERR_PROTO) ? ui->lblErrProto :
                                     (st.state == PM_SDIO_ERR_NOSD)  ? ui->lblErrNoSd  : ui->lblErrWrite);
            } else {
                s_chunkIdx = 0;
                s_state = BD_DUMPING;
            }
        } else if (s_state == BD_DUMPING) {
            const uint8_t *src = (const uint8_t *)(BIOS_ROM_ADDR + (uint32_t)s_chunkIdx * PM_SDIO_CHUNK_SIZE);
            PmSdioStatus st;
            uint32_t localCrc = 0;
            if (!pmSdioWriteChunkWithRetry(s_chunkIdx, src, PM_SDIO_CHUNK_SIZE, &localCrc, &st)) {
                PmSdioStatus ab;
                if (pmSdioCloseWrite(true, 0, 0, &ab)) {
                    s_sdioWriteActive = false;
                }
                bdSetError(st.state, (st.state == PM_SDIO_ERR_PROTO) ? ui->lblErrProto :
                                     (st.state == PM_SDIO_ERR_NOSD)  ? ui->lblErrNoSd  : ui->lblErrWrite);
            } else {
                s_chunkIdx++;
                if (s_chunkIdx >= BIOS_CHUNKS) {
                    s_state = BD_CLOSING;
                }
            }
        } else if (s_state == BD_CLOSING) {
            PmSdioStatus st;
            if (!pmSdioCloseWrite(false, s_romCrc, BIOS_ROM_SIZE, &st)) {
                bdSetError(st.state, (st.state == PM_SDIO_ERR_PROTO) ? ui->lblErrProto : ui->lblErrWrite);
            } else if (st.totalCrc32 != s_romCrc || st.bytesDone != BIOS_ROM_SIZE) {
                s_sdioWriteActive = false;
                bdSetError(PM_SDIO_ERR_WRITE, ui->lblErrCrc);
            } else {
                s_sdioWriteActive = false;
                s_state = BD_DONE;
            }
        }
    }

    const int boxX = 14, boxY = 16, boxW = 292, boxH = 208;
    const bool light = bdIsLightTheme();
    const RgbColor bgBar   = light ? (RgbColor){0xB4, 0xB8, 0xC0} : (RgbColor){0x14, 0x16, 0x20};
    const RgbColor fillOk  = (RgbColor){0x28, 0xB8, 0x4C};
    const RgbColor fillRun = (RgbColor){0x2E, 0x86, 0xDE};
    const RgbColor fillErr = (RgbColor){0xD6, 0x36, 0x36};
    const RgbColor txtOk   = light ? (RgbColor){0x12, 0x6E, 0x28} : (RgbColor){0x4E, 0xE2, 0x72};
    const RgbColor txtErr  = light ? (RgbColor){0xA8, 0x1C, 0x1C} : (RgbColor){0xFF, 0x5E, 0x5E};
    const RgbColor txtWarn = light ? (RgbColor){0x80, 0x58, 0x08} : (RgbColor){0xF2, 0xC9, 0x4C};

    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);
    pmPrintString(chain, font, boxX + 8, boxY + 6, ui->title, boxX + boxW - 8);
    pmDrawSolidRect(chain, boxX + 6, boxY + 22, boxW - 12, 1, g_cfg.frame);

    char line[64];
    int y = boxY + 30;
    snprintf(line, sizeof(line), "%s %s", ui->lblVer, s_verStr);
    pmPrintString(chain, font, boxX + 12, y, line, boxX + boxW - 10); y += 16;

    snprintf(line, sizeof(line), "%s %s", ui->lblReg, s_regStr);
    pmPrintString(chain, font, boxX + 12, y, line, boxX + boxW - 10); y += 16;

    snprintf(line, sizeof(line), "%s %08lX", ui->lblCrc, (unsigned long)s_romCrc);
    pmPrintString(chain, font, boxX + 12, y, line, boxX + boxW - 10); y += 16;

    snprintf(line, sizeof(line), "%s /Dumps/BIOS/%s", ui->lblFile, s_fileName);
    pmPrintString(chain, font, boxX + 12, y, line, boxX + boxW - 10); y += 22;

    /* Progress bar */
    const int barX = boxX + 12, barY = y, barW = boxW - 24, barH = 14;
    pmDrawSolidRect(chain, barX, barY, barW, barH, bgBar);
    uint32_t pct = ((uint32_t)s_chunkIdx * 100u) / BIOS_CHUNKS;
    if (s_state == BD_DONE) pct = 100u;
    int fw = (int)((uint32_t)(barW - 2) * pct / 100u);
    if (fw > 0) {
        RgbColor col = (s_state == BD_DONE) ? fillOk : (s_state == BD_ERROR) ? fillErr : fillRun;
        pmDrawSolidRect(chain, barX + 1, barY + 1, fw, barH - 2, col);
    }
    y += 22;

    uint32_t kbDone = ((uint32_t)s_chunkIdx * PM_SDIO_CHUNK_SIZE) / 1024u;
    snprintf(line, sizeof(line), "%lu / 512 KB  (%lu%%)  [%u/%u]",
             (unsigned long)kbDone, (unsigned long)pct, (unsigned)s_chunkIdx, (unsigned)BIOS_CHUNKS);
    int lw = pmMeasureString(line);
    pmPrintString(chain, font, boxX + (boxW - lw) / 2, y, line, boxX + boxW - 8);
    y += 20;

    /* Status banner */
    const char *msg = ui->lblStatusIdle;
    RgbColor msgCol = g_cfg.text;
    if (s_state == BD_OPENING)       { msg = ui->lblStatusOpen;   msgCol = txtWarn; }
    else if (s_state == BD_DUMPING)  { msg = ui->lblStatusDump;   msgCol = txtWarn; }
    else if (s_state == BD_CLOSING)  { msg = ui->lblStatusClose;  msgCol = txtWarn; }
    else if (s_state == BD_DONE)     { msg = ui->lblStatusOk;     msgCol = txtOk;   }
    else if (s_state == BD_CANCELLED){ msg = ui->lblStatusCancel; msgCol = txtWarn; }
    else if (s_state == BD_ERROR) {
        msg = (s_errDetail[0] != '\0') ? s_errDetail : ui->lblErrWrite;
        msgCol = txtErr;
    }

    int mw = pmMeasureString(msg);
    int mx = boxX + (boxW - mw) / 2;
    if (mx < boxX + 8) mx = boxX + 8;
    bdPrintColor(chain, font, mx, y, msg, boxX + boxW - 8, msgCol);

    if (s_state == BD_ERROR && s_lastErr != 0) {
        snprintf(line, sizeof(line), "SDIO err=%u  chunk=%u", (unsigned)s_lastErr, (unsigned)s_chunkIdx);
        int ew = pmMeasureString(line);
        pmPrintString(chain, font, boxX + (boxW - ew) / 2, y + 16, line, boxX + boxW - 8);
    }

    pmDrawSolidRect(chain, boxX + 6, boxY + boxH - 26, boxW - 12, 1, g_cfg.frame);
    char foot[64];
    if (busy) {
        snprintf(foot, sizeof(foot), "%c %s", (char)g_cfg.backGlyph, ui->footCancel);
    } else {
        snprintf(foot, sizeof(foot), "%c %s      %c %s",
                 (char)g_cfg.openGlyph, ui->footStart,
                 (char)g_cfg.backGlyph, ui->footBack);
    }
    int ftw = pmMeasureString(foot);
    pmPrintString(chain, font, boxX + (boxW - ftw) / 2, boxY + boxH - 19, foot, boxX + boxW - 6);
    return true;
}
