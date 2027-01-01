#include "pm_mcbackup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controller.h"
#include "pm_config.h"
#include "pm_crc32.h"
#include "pm_lang.h"
#include "pm_memcard.h"
#include "pm_sdio.h"
#include "pm_settings.h"
#include "pm_ui.h"
#include "pu20_skin.h"
#include "psxproject/cdrom.h"

#define MC_TOTAL_BYTES   131072u
#define MC_FRAMES_TOTAL  1024u
#define MC_FRAMES_CHUNK  16u    /* 16 * 128 = 2048 B */
#define MC_CHUNKS_TOTAL  64u    /* 64 * 2048 = 131072 B */
#define MC_LIST_VIS      5

typedef enum {
    MCB_TAB_BACKUP = 0,
    MCB_TAB_RESTORE = 1
} McbTab;

typedef enum {
    MCB_IDLE = 0,
    MCB_BKP_OPEN,
    MCB_BKP_RUN,
    MCB_BKP_CLOSE,
    MCB_RST_CONFIRM,
    MCB_RST_OPEN,
    MCB_RST_RUN,
    MCB_DEL_CONFIRM,
    MCB_DONE,
    MCB_ERROR,
    MCB_CANCELLED
} McbState;

typedef struct {
    const char *title;
    const char *tabBackup;
    const char *tabRestore;
    const char *slotFmt;
    const char *present;
    const char *missing;
    const char *destFmt;
    const char *noFiles;
    const char *confirmFmt;
    const char *stReadyBkp;
    const char *stReadyRst;
    const char *stRunning;
    const char *stBkpOk;
    const char *stRstOk;
    const char *stDelOk;
    const char *stCancel;
    const char *errNoMc;
    const char *errNoBuf;
    const char *errProto;
    const char *errNoSd;
    const char *errMcRead;
    const char *errMcWrite;
    const char *errSdIo;
    const char *errCrc;
    const char *errInvalidMcr;
    const char *footBkp;
    const char *footRst;
    const char *footDel;
    const char *footConfirm;
    const char *footCancel;
    const char *footHoldCancel;
    const char *footSlot;
    const char *footTab;
    const char *footBack;
    const char *delTitle;
    const char *rstTitle;
    const char *areYouSure;
    const char *yes;
    const char *no;
} McbStrings;

static const McbStrings s_mcbUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        "Backup / Restaurar MC", "Backup", "Restaurar", "Slot %d:",
        "Presente", "Ausente", "Sa\xed""da: /Dumps/MemoryCards/%s",
        "Nenhum .mcr em /Dumps/MemoryCards", "Sobrescrever Slot %d?",
        "Pronto para salvar 128 KB no SD", "Escolha um arquivo para restaurar",
        "Transferindo dados...", "Backup OK - CRC32 verificado!",
        "Restaura\xe7\xe3""o OK - 1024/1024 frames!", "Backup apagado!",
        "Opera\xe7\xe3""o cancelada.",
        "Insira um Memory Card no slot", "Mem\xf3""ria RAM insuficiente",
        "Requer PicoStation FW 2.9+", "Cart\xe3""o SD n\xe3""o encontrado",
        "Erro ao ler Memory Card", "Erro ao gravar Memory Card",
        "Erro de E/S no cart\xe3""o SD", "Falha CRC32 no arquivo",
        "Arquivo .mcr inv\xe1""lido!",
        "Fazer Backup", "Restaurar Backup", "Apagar", "Confirmar", "Cancelar",
        "Segurar %c apertado para cancelar",
        "Slot", "Aba", "Voltar",
        "Apagar Backup?", "Sobrescrever MC?", "Tem certeza?",
        "Sim", "N\xe3""o"
    },
    /* 1: EN */
    {
        "MC Backup / Restore", "Backup", "Restore", "Slot %d:",
        "Present", "Missing", "Output: /Dumps/MemoryCards/%s",
        "No .mcr in /Dumps/MemoryCards", "Overwrite Slot %d?",
        "Ready to backup 128 KB to SD", "Select a file to restore",
        "Transferring data...", "Backup OK - CRC32 verified!",
        "Restore OK - 1024/1024 frames!", "Backup deleted!",
        "Operation cancelled.",
        "Insert a Memory Card in slot", "Not enough RAM",
        "Requires PicoStation FW 2.9+", "SD card not found",
        "Memory Card read error", "Memory Card write error",
        "SD card I/O error", "File CRC32 mismatch",
        "Invalid .mcr file!",
        "Backup", "Restore Backup", "Delete", "Confirm", "Cancel",
        "Hold %c to cancel",
        "Slot", "Tab", "Back",
        "Delete Backup?", "Overwrite MC?", "Are you sure?",
        "Yes", "No"
    },
    /* 2: DE */
    {
        "MC Backup / Wiederh.", "Backup", "Wiederh.", "Slot %d:",
        "Vorhanden", "Fehlt", "Ziel: /Dumps/MemoryCards/%s",
        "Keine .mcr in /Dumps/MemoryCards", "Slot %d \xfc""berschreiben?",
        "Bereit: 128 KB auf SD sichern", "Datei zum Wiederherstellen",
        "Daten werden \xfc""bertragen...", "Backup OK - CRC32 gepr\xfc""ft!",
        "Wiederhergestellt - 1024/1024!", "Backup gel\xf6""scht!",
        "Abgebrochen.",
        "Memory Card einstecken", "Zu wenig RAM",
        "Erfordert PicoStation FW 2.9+", "SD-Karte nicht gefunden",
        "Memory Card Lesefehler", "Memory Card Schreibfehler",
        "SD-Karten E/A-Fehler", "CRC32-Fehler",
        "Ung\xfc""ltige .mcr-Datei!",
        "Backup", "Wiederh.", "L\xf6""schen", "Best\xe4""t.", "Abbruch",
        "%c gedr\xfc""ckt halten: Abbruch",
        "Slot", "Tab", "Zur\xfc""ck",
        "Backup l\xf6""schen?", "MC \xfc""berschreiben?", "Sind Sie sicher?",
        "Ja", "Nein"
    },
    /* 3: ES */
    {
        "Backup / Restaurar MC", "Backup", "Restaurar", "Slot %d:",
        "Presente", "Ausente", "Salida: /Dumps/MemoryCards/%s",
        "Sin .mcr en /Dumps/MemoryCards", "\xbf""Sobrescribir Slot %d?",
        "Listo: 128 KB hacia la SD", "Elige archivo para restaurar",
        "Transfiriendo datos...", "Backup OK - CRC32 verificado!",
        "Restauraci\xf3""n OK - 1024/1024!", "Backup borrado!",
        "Operaci\xf3""n cancelada.",
        "Inserta una Memory Card", "Memoria RAM insuficiente",
        "Requiere PicoStation FW 2.9+", "Tarjeta SD no encontrada",
        "Error leyendo Memory Card", "Error grabando Memory Card",
        "Error de E/S en SD", "Fallo CRC32",
        "Archivo .mcr inv\xe1""lido!",
        "Backup", "Restaurar", "Borrar", "Confirmar", "Cancelar",
        "Mantener %c para cancelar",
        "Slot", "Pesta\xf1""a", "Volver",
        "\xbf""Borrar Backup?", "\xbf""Sobrescribir MC?", "\xbf""Est\xe1""s seguro?",
        "S\xed""", "No"
    },
    /* 4: FR */
    {
        "Backup / Restaurer MC", "Backup", "Restaurer", "Slot %d:",
        "Pr\xe9""sente", "Absente", "Sortie: /Dumps/MemoryCards/%s",
        "Aucun .mcr /Dumps/MemoryCards", "\xc9""craser le Slot %d ?",
        "Pr\xea""t: 128 Ko vers SD", "Choisir un fichier \xe0"" restaurer",
        "Transfert en cours...", "Backup OK - CRC32 v\xe9""rifi\xe9""!",
        "Restauration OK - 1024/1024!", "Backup supprim\xe9""!",
        "Op\xe9""ration annul\xe9""e.",
        "Ins\xe9""rez une carte m\xe9""moire", "RAM insuffisante",
        "Requiert PicoStation FW 2.9+", "Carte SD introuvable",
        "Erreur lecture carte", "Erreur \xe9""criture carte",
        "Erreur E/S carte SD", "Erreur CRC32",
        "Fichier .mcr invalide!",
        "Backup", "Restaurer", "Suppr.", "Confirmer", "Annuler",
        "Maintenir %c pour annuler",
        "Slot", "Onglet", "Retour",
        "Suppr. Backup ?", "\xc9""craser Carte ?", "\xca""tes-vous s\xfb""r ?",
        "Oui", "Non"
    },
    /* 5: IT */
    {
        "Backup / Ripristina MC", "Backup", "Ripristina", "Slot %d:",
        "Presente", "Assente", "File: /Dumps/MemoryCards/%s",
        "Nessun .mcr /Dumps/MemoryCards", "Sovrascrivere Slot %d?",
        "Pronto: 128 KB su scheda SD", "Scegli un file da ripristinare",
        "Trasferimento in corso...", "Backup OK - CRC32 verificato!",
        "Ripristino OK - 1024/1024!", "Backup eliminato!",
        "Operazione annullata.",
        "Inserire una Memory Card", "RAM insufficiente",
        "Richiede PicoStation FW 2.9+", "Scheda SD non trovata",
        "Errore lettura card", "Errore scrittura card",
        "Errore I/O scheda SD", "Errore CRC32",
        "File .mcr non valido!",
        "Backup", "Ripristina", "Elimina", "Conferma", "Annulla",
        "Tieni premuto %c per annullare",
        "Slot", "Scheda", "Indietro",
        "Elimina Backup?", "Sovrascrivi MC?", "Sei sicuro?",
        "S\xec""", "No"
    },
    /* 6: NL */
    {
        "MC-back-up / herstel", "Back-up", "Herstel", "Slot %d:",
        "Aanwezig", "Ontbreekt", "Doel: /Dumps/MemoryCards/%s",
        "Geen .mcr in /Dumps/MemoryCards", "Slot %d overschrijven?",
        "Klaar voor 128 KB naar SD", "Kies een back-up",
        "Overzetten...", "Back-up klaar - CRC32 klopt!",
        "Hersteld - 1024/1024 frames!", "Back-up verwijderd!",
        "Geannuleerd.",
        "Plaats een memorycard in slot", "Te weinig RAM",
        "PicoStation FW 2.9+ vereist", "Geen SD-kaart",
        "Leesfout memorycard", "Schrijffout memorycard",
        "SD-kaartfout", "CRC32 klopt niet",
        "Ongeldig .mcr-bestand!",
        "Back-up", "Herstellen", "Wissen", "Bevestigen", "Annuleren",
        "Houd %c vast om te stoppen",
        "Slot", "Tab", "Terug",
        "Back-up wissen?", "MC overschrijven?", "Weet je het zeker?",
        "Ja", "Nee"
    }
};

static uint8_t  *s_buf = NULL;       /* 2048 B allocated on Enter, freed on Leave */
static uint8_t  *s_chunk0Buf = NULL; /* 2048 B directory buffer for validated restore */
static uint8_t   s_frameInChunk = 0;
static bool      s_chunkLoaded = false;
static bool      s_sdioReady = false;
static bool      s_sdioWriteActive = false;
static bool      s_sdioReadActive = false;
static McbTab    s_tab = MCB_TAB_BACKUP;
static McbState  s_state = MCB_IDLE;
static int       s_slot = 0;   /* 0=Slot 1, 1=Slot 2 */
static bool      s_slotPresent[2] = {false, false};
static uint32_t  s_pollTick = 0;
static uint32_t  s_animTick = 0;
static int       s_confirmSel = 0; /* 0=No (default), 1=Yes */
static uint16_t  s_chunkIdx = 0;
static uint32_t  s_localCrc = 0xFFFFFFFFu;
static char      s_bkpName[40];
static char      s_statusMsg[52];
static bool      s_statusErr = false;
static bool      s_statusOk = false;

static char    (*s_saves)[PM_SDIO_NAME_STRIDE] = NULL;
static uint16_t  s_saveCount = 0;
static uint16_t  s_saveSel = 0;
static uint16_t  s_saveScroll = 0;
static bool      s_listLoaded = false;
static bool      s_didRestore = false;

static bool mcbHasMcrExt(const char *name) {
    if (!name) return false;
    size_t n = strlen(name);
    if (n < 5u) return false;
    const char *e = name + n - 4u;
    return ((e[0] == '.') &&
            (e[1] == 'm' || e[1] == 'M') &&
            (e[2] == 'c' || e[2] == 'C') &&
            (e[3] == 'r' || e[3] == 'R'));
}

static bool mcbIsSlim(void) {
    return (g_cfg.theme == PM_THEME_PSONE_SLIM);
}

static void mcbDrawBevelPanel(DMAChain *chain, int x, int y, int w, int h) {
    if (mcbIsSlim()) {
        Pu20Rgb top = { 210, 212, 206 };
        Pu20Rgb bot = { 172, 174, 168 };
        Pu20Rgb hi  = { 242, 244, 238 };
        Pu20Rgb lo  = {  52,  54,  50 };
        pu20DrawGradientQuad(chain, x, y, x + w, y + h, top, top, bot, bot, false);
        pmDrawSolidRect(chain, x, y, w, 2, (RgbColor){ hi.r, hi.g, hi.b });
        pmDrawSolidRect(chain, x, y, 2, h, (RgbColor){ hi.r, hi.g, hi.b });
        pmDrawSolidRect(chain, x, y + h - 2, w, 2, (RgbColor){ lo.r, lo.g, lo.b });
        pmDrawSolidRect(chain, x + w - 2, y, 2, h, (RgbColor){ lo.r, lo.g, lo.b });
    } else {
        Pu20Rgb fill = { 22, 28, 74 };
        Pu20Rgb hi   = { 136, 148, 238 };
        Pu20Rgb lo   = { 6, 6, 22 };
        pmDrawSolidRect(chain, x, y, w, h, (RgbColor){ fill.r, fill.g, fill.b });
        pmDrawSolidRect(chain, x, y, w, 2, (RgbColor){ hi.r, hi.g, hi.b });
        pmDrawSolidRect(chain, x, y, 1, h, (RgbColor){ hi.r, hi.g, hi.b });
        pmDrawSolidRect(chain, x, y + h - 2, w, 2, (RgbColor){ lo.r, lo.g, lo.b });
        pmDrawSolidRect(chain, x + w - 1, y, 1, h, (RgbColor){ lo.r, lo.g, lo.b });
    }
}

static void mcbDrawTitleBox(DMAChain *chain, int x, int y, int w, int h) {
    if (mcbIsSlim()) {
        Pu20Rgb edge = { 148, 150, 144 };
        Pu20Rgb glow = { 216, 218, 212 };
        int midX = x + w / 2;
        pu20DrawGradientQuad(chain, x + 2, y + 2, midX, y + h - 2, edge, glow, edge, glow, false);
        pu20DrawGradientQuad(chain, midX, y + 2, x + w - 2, y + h - 2, glow, edge, glow, edge, false);
        pmDrawSolidRect(chain, x, y, w, 2, (RgbColor){ 238, 240, 234 });
        pmDrawSolidRect(chain, x, y, 2, h, (RgbColor){ 238, 240, 234 });
        pmDrawSolidRect(chain, x, y + h - 2, w, 2, (RgbColor){ 80, 82, 78 });
        pmDrawSolidRect(chain, x + w - 2, y, 2, h, (RgbColor){ 80, 82, 78 });
    } else {
        pu20DrawTitlePanelRect(chain, x, y, w, h);
    }
}

static void mcbDrawItemBar(DMAChain *chain, int x, int y, int w, int h, bool selected) {
    if (mcbIsSlim()) {
        RgbColor fill = selected ? (RgbColor){ 86, 90, 86 } : (RgbColor){ 176, 178, 172 };
        RgbColor hi   = selected ? (RgbColor){ 146, 150, 144 } : (RgbColor){ 224, 226, 220 };
        RgbColor lo   = selected ? (RgbColor){ 40, 42, 40 } : (RgbColor){ 104, 106, 102 };
        pmDrawSolidRect(chain, x, y, w, h, fill);
        pmDrawSolidRect(chain, x, y, w, 1, hi);
        pmDrawSolidRect(chain, x, y, 1, h, hi);
        pmDrawSolidRect(chain, x, y + h - 1, w, 1, lo);
        pmDrawSolidRect(chain, x + w - 1, y, 1, h, lo);
    } else {
        pu20DrawShellButton(chain, x, y, w, h, selected);
    }
}

static void mcbDrawText(DMAChain *chain, const TextureInfo *font, int x, int y,
                        const char *str, int maxX, bool forceLight) {
    if (mcbIsSlim() && !forceLight) {
        pu20DrawText(chain, font, x, y, str, maxX, (Pu20Rgb){ 32, 34, 32 });
    } else {
        pu20DrawText(chain, font, x, y, str, maxX, (Pu20Rgb){ 255, 255, 255 });
    }
}

static void mcbDrawConfirmModal(DMAChain *chain, const TextureInfo *font,
                                const McbStrings *ui, const char *title,
                                const char *line1, const char *line2) {
    const int w = 244, h = 104;
    const int x = (320 - w) / 2;
    const int y = (240 - h) / 2;

    mcbDrawBevelPanel(chain, x, y, w, h);
    mcbDrawTitleBox(chain, x + 4, y + 4, w - 8, 19);
    mcbDrawText(chain, font, x + (w - pmMeasureString(title)) / 2, y + 7, title, x + w - 8, false);

    if (line1 && line1[0]) {
        int lw = pmMeasureString(line1);
        int lx = x + (w - lw) / 2;
        if (lx < x + 8) lx = x + 8;
        mcbDrawText(chain, font, lx, y + 27, line1, x + w - 8, false);
    }
    if (line2 && line2[0]) {
        int lw = pmMeasureString(line2);
        int lx = x + (w - lw) / 2;
        if (lx < x + 8) lx = x + 8;
        mcbDrawText(chain, font, lx, y + 40, line2, x + w - 8, false);
    }

    const char *opts[2] = { ui->no, ui->yes };
    for (int i = 0; i < 2; i++) {
        int bx = x + 40 + i * 92;
        int by = y + 57;
        bool sel = (s_confirmSel == i);
        mcbDrawItemBar(chain, bx, by, 72, 18, sel);
        mcbDrawText(chain, font, bx + (72 - pmMeasureString(opts[i])) / 2, by + 3, opts[i], bx + 70, sel);
    }
    {
        int bx = x + 40 + s_confirmSel * 92;
        int by = y + 57;
        pu20DrawArrow(chain, bx + 72 - 12, by + 11, s_animTick);
    }

    char ftr[64];
    (void)ui;
    snprintf(ftr, sizeof(ftr), g_lang->modalConfirmFmt, (char)g_cfg.openGlyph, (char)g_cfg.backGlyph);
    int fw = pmMeasureString(ftr);
    mcbDrawText(chain, font, x + (w - fw) / 2, y + 83, ftr, x + w - 6, false);
}

static bool mcbIsLightTheme(void) {
    int lum = (int)g_cfg.filelist.r * 3 + (int)g_cfg.filelist.g * 6 + (int)g_cfg.filelist.b;
    return lum > 1300;
}

static void mcbPrintColor(DMAChain *chain, const TextureInfo *font, int x, int y,
                          const char *str, int maxX, RgbColor col) {
    RgbColor prev = g_cfg.text;
    g_cfg.text = col;
    pmPrintString(chain, font, x, y, str, maxX);
    g_cfg.text = prev;
}

static const McbStrings *mcbLang(void) {
    return &s_mcbUi[pmLangIndex6()];
}

static uint32_t mcbCrcUpdate(uint32_t crc, const uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc;
}

static void mcbSetErr(const char *msg) {
    snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", msg);
    s_statusErr = true;
    s_statusOk = false;
    s_state = MCB_ERROR;
}

static void mcbRefreshList(void) {
    const McbStrings *ui = mcbLang();
    PmSdioStatus st;
    s_saveCount = 0;
    s_saveSel = 0;
    s_saveScroll = 0;
    s_listLoaded = true;
    if (!s_saves) {
        snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", ui->errNoBuf);
        s_statusErr = true;
        s_statusOk = false;
        return;
    }
    if (!pmSdioListSaves(s_saves, PM_SDIO_MAX_SAVES, &s_saveCount, &st)) {
        const char *err = (st.state == PM_SDIO_ERR_PROTO) ? ui->errProto :
                          (st.state == PM_SDIO_ERR_NOSD)  ? ui->errNoSd  : ui->errSdIo;
        snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", err);
        s_statusErr = true;
        s_statusOk = false;
    } else {
        s_statusMsg[0] = '\0';
        s_statusErr = false;
        s_statusOk = false;
    }
}

static bool mcbValidateChunk0(const uint8_t *buf) {
    /* Frame 0: "MC" magic + XOR checksum */
    if (buf[0] != 'M' || buf[1] != 'C') return false;
    uint8_t x = 0;
    for (uint32_t i = 0; i < 127u; i++) x ^= buf[i];
    if (x != buf[127]) return false;

    /* Frames 1..15: directory entries state tag + XOR checksum */
    for (uint32_t f = 1u; f <= 15u; f++) {
        const uint8_t *fr = buf + f * MC_FRAME_SIZE;
        uint8_t st = fr[0];
        bool okSt = (st == 0x51u || st == 0x52u || st == 0x53u ||
                     st == 0xA0u || st == 0xA1u || st == 0xA2u || st == 0xA3u ||
                     st == 0xFFu);
        if (!okSt) return false;
        x = 0;
        for (uint32_t i = 0; i < 127u; i++) x ^= fr[i];
        if (x != fr[127]) return false;
    }
    return true;
}

void pmMcBackupEnter(int initialSlot, int initialTab) {
    s_sdioReady = pmSdioBeginSession();
    if (!s_buf) {
        s_buf = (uint8_t *)malloc(PM_SDIO_CHUNK_SIZE);
    }
    if (!s_chunk0Buf) {
        s_chunk0Buf = (uint8_t *)malloc(PM_SDIO_CHUNK_SIZE);
    }
    if (!s_saves) {
        s_saves = (char (*)[PM_SDIO_NAME_STRIDE])malloc(PM_SDIO_MAX_SAVES * PM_SDIO_NAME_STRIDE);
    }
    s_tab = (initialTab == 1) ? MCB_TAB_RESTORE : MCB_TAB_BACKUP;
    s_state = MCB_IDLE;
    s_sdioWriteActive = false;
    s_sdioReadActive = false;
    s_slot = (initialSlot == 1) ? 1 : 0;
    s_didRestore = false;
    s_chunkIdx = 0;
    s_frameInChunk = 0;
    s_chunkLoaded = false;
    s_localCrc = 0xFFFFFFFFu;
    s_bkpName[0] = '\0';
    s_statusMsg[0] = '\0';
    s_statusErr = false;
    s_statusOk = false;
    s_listLoaded = false;
    s_saveCount = 0;
    s_saveSel = 0;
    s_saveScroll = 0;
    s_pollTick = 0;
    s_animTick = 0;
    s_confirmSel = 0;
    s_slotPresent[0] = pmMcPresentSlot(0);
    s_slotPresent[1] = pmMcPresentSlot(1);
    if (!s_sdioReady || !s_buf || !s_chunk0Buf) {
        mcbSetErr(mcbLang()->errNoBuf);
        return;
    }
    pmSdioSyncSeq();
    if (s_tab == MCB_TAB_RESTORE) {
        mcbRefreshList();
    }
}

bool pmMcBackupDidRestore(void) {
    return s_didRestore;
}

void pmMcBackupLeave(void) {
    if (!cdromShellOpenSeen) {
        if (s_sdioWriteActive || s_state == MCB_BKP_OPEN || s_state == MCB_BKP_RUN || s_state == MCB_BKP_CLOSE) {
            PmSdioStatus st;
            pmSdioCloseWrite(true, 0, 0, &st);
        } else if (s_sdioReadActive || s_state == MCB_RST_OPEN || s_state == MCB_RST_RUN) {
            pmSdioCloseRead();
        }
    }
    s_sdioWriteActive = false;
    s_sdioReadActive = false;
    if (s_buf) {
        free(s_buf);
        s_buf = NULL;
    }
    if (s_chunk0Buf) {
        free(s_chunk0Buf);
        s_chunk0Buf = NULL;
    }
    if (s_saves) {
        free(s_saves);
        s_saves = NULL;
    }
    pmSdioEndSession();
    s_sdioReady = false;
    s_chunkLoaded = false;
    s_frameInChunk = 0;
    s_state = MCB_IDLE;
}

bool pmMcBackupIsBusy(void) {
    return (s_state == MCB_BKP_OPEN || s_state == MCB_BKP_RUN ||
            s_state == MCB_BKP_CLOSE || s_state == MCB_RST_OPEN || s_state == MCB_RST_RUN);
}

static bool mcbReadMcChunk(int slot, uint16_t chunkIdx, uint8_t *out2048) {
    uint16_t base = (uint16_t)(chunkIdx * MC_FRAMES_CHUNK);
    for (uint16_t i = 0; i < MC_FRAMES_CHUNK; i++) {
        if (!pmMcReadFrame(slot, (uint16_t)(base + i), out2048 + (uint32_t)i * MC_FRAME_SIZE)) {
            return false;
        }
    }
    return true;
}

bool pmMcBackupDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                             uint16_t buttons, uint16_t prevButtons,
                             void (*sfxClick)(void), void (*sfxSlide)(void)) {
    const McbStrings *ui = mcbLang();
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    bool busy = pmMcBackupIsBusy();
    s_animTick++;

    if (!busy && ((s_pollTick++ & 31u) == 0u)) {
        s_slotPresent[0] = pmMcPresentSlot(0);
        s_slotPresent[1] = pmMcPresentSlot(1);
    }

    if (s_state == MCB_RST_CONFIRM) {
        if (pressed & g_cfg.backMask) {
            s_state = MCB_IDLE;
            if (sfxSlide) sfxSlide();
        } else if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
            s_confirmSel ^= 1;
            if (sfxClick) sfxClick();
        } else if (pressed & g_cfg.openMask) {
            if (s_confirmSel == 1) {
                if (!s_sdioReady || !s_buf || !s_chunk0Buf) {
                    mcbSetErr(ui->errNoBuf);
                } else {
                    s_chunkIdx = 0;
                    s_frameInChunk = 0;
                    s_chunkLoaded = false;
                    s_sdioReadActive = true;
                    s_state = MCB_RST_OPEN;
                    if (sfxClick) sfxClick();
                }
            } else {
                s_state = MCB_IDLE;
                if (sfxSlide) sfxSlide();
            }
        }
    } else if (s_state == MCB_DEL_CONFIRM) {
        if (pressed & g_cfg.backMask) {
            s_state = MCB_IDLE;
            if (sfxSlide) sfxSlide();
        } else if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
            s_confirmSel ^= 1;
            if (sfxClick) sfxClick();
        } else if (pressed & g_cfg.openMask) {
            if (s_confirmSel == 1) {
                PmSdioStatus st;
                uint16_t prevSel = s_saveSel;
                if (!s_saves || s_saveSel >= s_saveCount || !pmSdioDeleteSave(s_saves[s_saveSel], &st)) {
                    mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto :
                              (st.state == PM_SDIO_ERR_NOSD)  ? ui->errNoSd  : ui->errSdIo);
                } else {
                    mcbRefreshList();
                    if (s_saveCount > 0) {
                        s_saveSel = (prevSel < s_saveCount) ? prevSel : (uint16_t)(s_saveCount - 1u);
                        if (s_saveSel < s_saveScroll) s_saveScroll = s_saveSel;
                        if (s_saveSel >= s_saveScroll + MC_LIST_VIS) {
                            s_saveScroll = (uint16_t)(s_saveSel - MC_LIST_VIS + 1u);
                        }
                    }
                    snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", ui->stDelOk);
                    s_statusOk = true;
                    s_statusErr = false;
                    s_state = MCB_IDLE;
                    if (sfxClick) sfxClick();
                }
            } else {
                s_state = MCB_IDLE;
                if (sfxSlide) sfxSlide();
            }
        }
    } else if (!busy) {
        if (pressed & g_cfg.backMask) {
            if (sfxSlide) sfxSlide();
            return false;
        }
        if (pressed & (BUTTON_MASK_L1 | BUTTON_MASK_R1)) {
            s_tab = (s_tab == MCB_TAB_BACKUP) ? MCB_TAB_RESTORE : MCB_TAB_BACKUP;
            s_state = MCB_IDLE;
            s_statusMsg[0] = '\0';
            s_statusErr = false;
            s_statusOk = false;
            if (s_tab == MCB_TAB_RESTORE && !s_listLoaded) {
                mcbRefreshList();
            }
            if (sfxClick) sfxClick();
        } else if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
            s_slot ^= 1;
            s_slotPresent[s_slot] = pmMcPresentSlot(s_slot);
            if (sfxClick) sfxClick();
        } else if (s_tab == MCB_TAB_RESTORE && (pressed & BUTTON_MASK_SQUARE)) {
            if (s_saveCount > 0 && s_saves && mcbHasMcrExt(s_saves[s_saveSel])) {
                s_confirmSel = 0;
                s_state = MCB_DEL_CONFIRM;
                if (sfxClick) sfxClick();
            }
        } else if (s_tab == MCB_TAB_RESTORE && s_saveCount > 0 && (pressed & BUTTON_MASK_UP)) {
            s_saveSel = (s_saveSel > 0) ? (uint16_t)(s_saveSel - 1u) : (uint16_t)(s_saveCount - 1u);
            if (s_saveSel < s_saveScroll) s_saveScroll = s_saveSel;
            if (s_saveSel >= s_saveScroll + MC_LIST_VIS) s_saveScroll = (uint16_t)(s_saveSel - MC_LIST_VIS + 1u);
            if (sfxClick) sfxClick();
        } else if (s_tab == MCB_TAB_RESTORE && s_saveCount > 0 && (pressed & BUTTON_MASK_DOWN)) {
            s_saveSel = (uint16_t)((s_saveSel + 1u) % s_saveCount);
            if (s_saveSel < s_saveScroll) s_saveScroll = s_saveSel;
            if (s_saveSel >= s_saveScroll + MC_LIST_VIS) s_saveScroll = (uint16_t)(s_saveSel - MC_LIST_VIS + 1u);
            if (sfxClick) sfxClick();
        } else if (pressed & g_cfg.openMask) {
            s_statusMsg[0] = '\0';
            s_statusErr = false;
            s_statusOk = false;
            if (s_tab == MCB_TAB_BACKUP) {
                if (!s_sdioReady || !s_buf || !s_chunk0Buf) {
                    mcbSetErr(ui->errNoBuf);
                } else if (!pmMcPresentSlot(s_slot)) {
                    mcbSetErr(ui->errNoMc);
                } else {
                    s_chunkIdx = 0;
                    s_localCrc = 0xFFFFFFFFu;
                    s_sdioWriteActive = true;
                    s_state = MCB_BKP_OPEN;
                    if (sfxClick) sfxClick();
                }
            } else if (s_saveCount > 0) {
                if (!s_sdioReady || !s_buf || !s_chunk0Buf) {
                    mcbSetErr(ui->errNoBuf);
                } else if (!pmMcPresentSlot(s_slot)) {
                    mcbSetErr(ui->errNoMc);
                } else {
                    s_confirmSel = 0;
                    s_state = MCB_RST_CONFIRM;
                    if (sfxClick) sfxClick();
                }
            }
        }
    } else {
        /* Running transfer: hold back button to cancel between chunks. */
        if ((buttons & g_cfg.backMask) != 0u) {
            if (s_state == MCB_BKP_OPEN || s_state == MCB_BKP_RUN || s_state == MCB_BKP_CLOSE) {
                PmSdioStatus ab;
                if (pmSdioCloseWrite(true, 0, 0, &ab)) {
                    s_sdioWriteActive = false;
                }
            } else {
                pmSdioCloseRead();
                s_sdioReadActive = false;
            }
            s_chunkLoaded = false;
            s_frameInChunk = 0;
            s_state = MCB_CANCELLED;
            snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", ui->stCancel);
            s_statusErr = false;
            s_statusOk = false;
            if (sfxSlide) sfxSlide();
        } else if (s_state == MCB_BKP_OPEN) {
            /* Compute short CRC from chunk 0 (frames 0..15) for deterministic filename. */
            if (!mcbReadMcChunk(s_slot, 0, s_buf)) {
                mcbSetErr(ui->errMcRead);
            } else {
                uint32_t dirCrc = pmCrc32(s_buf, PM_SDIO_CHUNK_SIZE);
                snprintf(s_bkpName, sizeof(s_bkpName), "MC%d_%08lX.mcr", s_slot + 1, (unsigned long)dirCrc);
                PmSdioStatus st;
                if (!pmSdioOpenWrite(1, s_bkpName, &st)) {
                    mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto :
                              (st.state == PM_SDIO_ERR_NOSD)  ? ui->errNoSd  : ui->errSdIo);
                } else {
                    if (st.bytesDone > 0u && st.bytesDone <= 99u) {
                        snprintf(s_bkpName, sizeof(s_bkpName), "MC%d_%08lX_%02lu.mcr",
                                 s_slot + 1, (unsigned long)dirCrc, (unsigned long)st.bytesDone);
                    }
                    s_chunkIdx = 0;
                    s_localCrc = 0xFFFFFFFFu;
                    s_state = MCB_BKP_RUN;
                }
            }
        } else if (s_state == MCB_BKP_RUN) {
            if (!mcbReadMcChunk(s_slot, s_chunkIdx, s_buf)) {
                PmSdioStatus ab;
                pmSdioCloseWrite(true, 0, 0, &ab);
                mcbSetErr(ui->errMcRead);
            } else {
                PmSdioStatus st;
                uint32_t chunkCrc = 0;
                if (!pmSdioWriteChunkWithRetry(s_chunkIdx, s_buf, PM_SDIO_CHUNK_SIZE, &chunkCrc, &st)) {
                    PmSdioStatus ab;
                    if (pmSdioCloseWrite(true, 0, 0, &ab)) {
                        s_sdioWriteActive = false;
                    }
                    mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto :
                              (st.state == PM_SDIO_ERR_NOSD)  ? ui->errNoSd  : ui->errSdIo);
                } else {
                    s_localCrc = mcbCrcUpdate(s_localCrc, s_buf, PM_SDIO_CHUNK_SIZE);
                    s_chunkIdx++;
                    if (s_chunkIdx >= MC_CHUNKS_TOTAL) {
                        s_state = MCB_BKP_CLOSE;
                    }
                }
            }
        } else if (s_state == MCB_BKP_CLOSE) {
            PmSdioStatus st;
            uint32_t expectedCrc = ~s_localCrc;
            if (!pmSdioCloseWrite(false, expectedCrc, MC_TOTAL_BYTES, &st)) {
                mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto : ui->errSdIo);
            } else if (st.totalCrc32 != expectedCrc || st.bytesDone != MC_TOTAL_BYTES) {
                s_sdioWriteActive = false;
                mcbSetErr(ui->errCrc);
            } else {
                s_sdioWriteActive = false;
                snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", ui->stBkpOk);
                s_statusOk = true;
                s_statusErr = false;
                s_listLoaded = false;
                s_state = MCB_DONE;
            }
        } else if (s_state == MCB_RST_OPEN) {
            PmSdioStatus st;
            if (!pmSdioOpenRead(s_saveSel, &st)) {
                mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto :
                          (st.state == PM_SDIO_ERR_NOSD)  ? ui->errNoSd  : ui->errSdIo);
            } else if (!pmSdioReadChunk(0, s_chunk0Buf, &st)) {
                pmSdioCloseRead();
                mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto : ui->errSdIo);
            } else if (!mcbValidateChunk0(s_chunk0Buf)) {
                pmSdioCloseRead();
                mcbSetErr(ui->errInvalidMcr);
            } else {
                s_chunkIdx = 1u;
                s_frameInChunk = 0u;
                s_chunkLoaded = false;
                s_state = MCB_RST_RUN;
            }
        } else if (s_state == MCB_RST_RUN) {
            PmSdioStatus st;
            if (s_chunkIdx < MC_CHUNKS_TOTAL) {
                if (!s_chunkLoaded) {
                    if (!pmSdioReadChunk(s_chunkIdx, s_buf, &st)) {
                        pmSdioCloseRead();
                        mcbSetErr((st.state == PM_SDIO_ERR_PROTO) ? ui->errProto : ui->errSdIo);
                    } else {
                        s_chunkLoaded = true;
                        s_frameInChunk = 0u;
                    }
                } else {
                    uint16_t frameNum = (uint16_t)(s_chunkIdx * MC_FRAMES_CHUNK + s_frameInChunk);
                    if (!pmMcWriteFrame(s_slot, frameNum, s_buf + (uint32_t)s_frameInChunk * MC_FRAME_SIZE)) {
                        pmSdioCloseRead();
                        s_chunkLoaded = false;
                        mcbSetErr(ui->errMcWrite);
                    } else {
                        s_didRestore = true;
                        s_frameInChunk++;
                        if (s_frameInChunk >= MC_FRAMES_CHUNK) {
                            s_chunkLoaded = false;
                            s_frameInChunk = 0u;
                            s_chunkIdx++;
                        }
                    }
                }
            } else {
                /* Commit directory chunk 0 last, and header frame 0 very last. */
                uint16_t frameNum = (s_frameInChunk < 15u) ? (uint16_t)(s_frameInChunk + 1u) : 0u;
                if (!pmMcWriteFrame(s_slot, frameNum, s_chunk0Buf + (uint32_t)frameNum * MC_FRAME_SIZE)) {
                    pmSdioCloseRead();
                    mcbSetErr(ui->errMcWrite);
                } else {
                    s_didRestore = true;
                    s_frameInChunk++;
                    if (s_frameInChunk >= MC_FRAMES_CHUNK) {
                        pmSdioCloseRead();
                        s_sdioReadActive = false;
                        snprintf(s_statusMsg, sizeof(s_statusMsg), "%s", ui->stRstOk);
                        s_statusOk = true;
                        s_statusErr = false;
                        s_state = MCB_DONE;
                    }
                }
            }
        }
    }

    const int boxX = 14, boxY = 14, boxW = 292, boxH = 212;
    const bool light = mcbIsLightTheme();
    const RgbColor bgBar   = light ? (RgbColor){0xB4, 0xB8, 0xC0} : (RgbColor){0x14, 0x16, 0x20};
    const RgbColor tabBg   = light ? (RgbColor){0xC4, 0xC8, 0xD0} : (RgbColor){0x1C, 0x20, 0x30};
    const RgbColor fillOk  = (RgbColor){0x28, 0xB8, 0x4C};
    const RgbColor fillRun = (RgbColor){0x2E, 0x86, 0xDE};
    const RgbColor fillErr = (RgbColor){0xD6, 0x36, 0x36};
    const RgbColor txtOk   = light ? (RgbColor){0x12, 0x6E, 0x28} : (RgbColor){0x4E, 0xE2, 0x72};
    const RgbColor txtErr  = light ? (RgbColor){0xA8, 0x1C, 0x1C} : (RgbColor){0xFF, 0x5E, 0x5E};
    const RgbColor txtWarn = light ? (RgbColor){0x80, 0x58, 0x08} : (RgbColor){0xF2, 0xC9, 0x4C};

    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);
    pmPrintString(chain, font, boxX + 8, boxY + 5, ui->title, boxX + 158);

    /* Top tabs */
    pmDrawSolidRect(chain, boxX + 160, boxY + 4, 56, 14, (s_tab == MCB_TAB_BACKUP) ? g_cfg.cursor : tabBg);
    pmDrawSolidRect(chain, boxX + 220, boxY + 4, 64, 14, (s_tab == MCB_TAB_RESTORE) ? g_cfg.cursor : tabBg);
    pmPrintString(chain, font, boxX + 160 + (56 - pmMeasureString(ui->tabBackup)) / 2, boxY + 5, ui->tabBackup, boxX + 215);
    pmPrintString(chain, font, boxX + 220 + (64 - pmMeasureString(ui->tabRestore)) / 2, boxY + 5, ui->tabRestore, boxX + 283);
    pmDrawSolidRect(chain, boxX + 6, boxY + 21, boxW - 12, 1, g_cfg.frame);

    /* Slot selector bar */
    char slotLine[48];
    snprintf(slotLine, sizeof(slotLine), "%s  \x88 Slot %d \x89   (%s)",
             (s_slot == 0) ? "MC1" : "MC2", s_slot + 1,
             s_slotPresent[s_slot] ? ui->present : ui->missing);
    mcbPrintColor(chain, font, boxX + 12, boxY + 26, slotLine, boxX + boxW - 10,
                  s_slotPresent[s_slot] ? txtOk : txtErr);

    int progY = boxY + 122;
    bool inModal = (s_state == MCB_RST_CONFIRM || s_state == MCB_DEL_CONFIRM);
    if (s_tab == MCB_TAB_BACKUP) {
        char dst[64];
        snprintf(dst, sizeof(dst), ui->destFmt, s_bkpName[0] ? s_bkpName : "MCx_CRC.mcr");
        pmPrintString(chain, font, boxX + 12, boxY + 50, dst, boxX + boxW - 10);
        const char *sub = (s_state == MCB_DONE) ? ui->stBkpOk : busy ? ui->stRunning : ui->stReadyBkp;
        pmPrintString(chain, font, boxX + 12, boxY + 72, sub, boxX + boxW - 10);
        progY = boxY + 104;
    } else {
        /* Restore file list */
        int listX = boxX + 10, listY = boxY + 44, listW = boxW - 20, listH = MC_LIST_VIS * 14 + 4;
        pmDrawBox(chain, listX, listY, listW, listH, true, tabBg, false);
        if (!s_saves || s_saveCount == 0) {
            int nw = pmMeasureString(ui->noFiles);
            pmPrintString(chain, font, listX + (listW - nw) / 2, listY + 28, ui->noFiles, listX + listW - 6);
        } else {
            int selRy = -1;
            for (int i = 0; i < MC_LIST_VIS; i++) {
                uint16_t idx = (uint16_t)(s_saveScroll + i);
                if (idx >= s_saveCount) break;
                int ry = listY + 2 + i * 14;
                if (idx == s_saveSel) {
                    pmStepCursorAnimation();
                    pmDrawSolidRect(chain, listX + 2, ry, listW - 4, 13, g_cfg.cursor);
                    selRy = ry;
                }
                pmPrintString(chain, font, listX + 6, ry, s_saves[idx], listX + listW - 22);
            }
            if (selRy >= 0 && !inModal && !busy) {
                pu20DrawArrow(chain, listX + listW - 14, selRy + 8, s_animTick);
            }
        }
        progY = boxY + 122;
    }

    /* Progress bar */
    const int barX = boxX + 12, barY = progY, barW = boxW - 24, barH = 12;
    pmDrawSolidRect(chain, barX, barY, barW, barH, bgBar);
    uint32_t kbDone = (uint32_t)s_chunkIdx * 2u;
    uint32_t pct = ((uint32_t)s_chunkIdx * 100u) / MC_CHUNKS_TOTAL;
    if (s_state == MCB_RST_OPEN) {
        kbDone = 0u;
        pct = 0u;
    } else if (s_state == MCB_RST_RUN) {
        uint32_t doneFrames = (s_chunkIdx >= 1u)
            ? ((uint32_t)(s_chunkIdx - 1u) * MC_FRAMES_CHUNK + (uint32_t)s_frameInChunk)
            : 0u;
        if (doneFrames > MC_FRAMES_TOTAL) doneFrames = MC_FRAMES_TOTAL;
        kbDone = doneFrames / 8u;
        pct = (doneFrames * 100u) / MC_FRAMES_TOTAL;
    } else if (s_state == MCB_DONE) {
        kbDone = MC_TOTAL_BYTES / 1024u;
        pct = 100u;
    }
    int fw = (int)((uint32_t)(barW - 2) * pct / 100u);
    if (fw > 0) {
        RgbColor col = (s_state == MCB_DONE) ? fillOk : (s_state == MCB_ERROR) ? fillErr : fillRun;
        pmDrawSolidRect(chain, barX + 1, barY + 1, fw, barH - 2, col);
    }

    char info[64];
    if (s_statusMsg[0] != '\0' && !inModal) {
        int iw = pmMeasureString(s_statusMsg);
        int ix = boxX + (boxW - iw) / 2;
        if (ix < boxX + 8) ix = boxX + 8;
        mcbPrintColor(chain, font, ix, barY + 16, s_statusMsg, boxX + boxW - 8,
                      s_statusErr ? txtErr : s_statusOk ? txtOk : txtWarn);
    } else {
        snprintf(info, sizeof(info), "%lu / %u KB  (%lu%%)",
                 (unsigned long)kbDone, (unsigned)(MC_TOTAL_BYTES / 1024u), (unsigned long)pct);
        int iw = pmMeasureString(info);
        pmPrintString(chain, font, boxX + (boxW - iw) / 2, barY + 16, info, boxX + boxW - 8);
    }

    /* Native 2-line footer */
    pmDrawSolidRect(chain, boxX + 6, boxY + boxH - 36, boxW - 12, 1, g_cfg.frame);
    char foot1[80], foot2[80];
    if (busy) {
        snprintf(foot1, sizeof(foot1), ui->footHoldCancel, (char)g_cfg.backGlyph);
        foot2[0] = '\0';
    } else if (s_tab == MCB_TAB_RESTORE) {
        snprintf(foot1, sizeof(foot1), "%c %s   \x88 \x89 %s",
                 (char)g_cfg.openGlyph, ui->footRst, ui->footSlot);
        snprintf(foot2, sizeof(foot2), "\x90 %s   \x8d \x8e %s   %c %s",
                 ui->footDel, ui->footTab, (char)g_cfg.backGlyph, ui->footBack);
    } else {
        snprintf(foot1, sizeof(foot1), "%c %s   \x88 \x89 %s",
                 (char)g_cfg.openGlyph, ui->footBkp, ui->footSlot);
        snprintf(foot2, sizeof(foot2), "\x8d \x8e %s   %c %s",
                 ui->footTab, (char)g_cfg.backGlyph, ui->footBack);
    }
    int w1 = pmMeasureString(foot1);
    pmPrintString(chain, font, boxX + (boxW - w1) / 2, boxY + boxH - 31, foot1, boxX + boxW - 6);
    if (foot2[0] != '\0') {
        int w2 = pmMeasureString(foot2);
        pmPrintString(chain, font, boxX + (boxW - w2) / 2, boxY + boxH - 17, foot2, boxX + boxW - 6);
    }

    if (s_state == MCB_RST_CONFIRM) {
        char ln1[48];
        snprintf(ln1, sizeof(ln1), ui->confirmFmt, s_slot + 1);
        mcbDrawConfirmModal(chain, font, ui, ui->rstTitle, ln1, ui->areYouSure);
    } else if (s_state == MCB_DEL_CONFIRM && s_saves && s_saveSel < s_saveCount) {
        mcbDrawConfirmModal(chain, font, ui, ui->delTitle, s_saves[s_saveSel], ui->areYouSure);
    }
    return true;
}
