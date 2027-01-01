#include "pm_settings.h"

#include <stdio.h>
#include <string.h>

#include "pm_config.h"
#include "pm_crc32.h"
#include "pm_memcard.h"
#include "pm_sysinfo.h"
#include "pm_ui.h"
#include "controller.h"
#include "gpu.h"
#include "pm_lang.h"
#include "pm_proto.h"
#include "psxproject/delay.h"

/* ---- themes ---- */
static const RgbColor kThemePs1Fat[5]    = {{0x08,0x08,0x28},{0x31,0x41,0xC5},{0x22,0x26,0x62},{0xFF,0xFF,0xFF},{0x4C,0x5E,0xF0}};
static const RgbColor kThemePsoneSlim[5] = {{0xB2,0xB4,0xAE},{0x5C,0x5E,0x5A},{0xC4,0xC6,0xC0},{0x20,0x22,0x20},{0x80,0x82,0x7C}};
static const RgbColor kThemeMidnight[5]  = {{0x00,0x00,0x00},{0x2A,0x34,0x58},{0x0C,0x0C,0x12},{0xF0,0xF0,0xF0},{0x5A,0x6C,0xFF}};

static RgbColor pmSettingsBaseCursor(void) {
    if (g_cfg.cursorVMax > 0) {
        HsvColor baseHsv = g_cfg.cursorHsv;
        baseHsv.v = g_cfg.cursorVMax;
        RgbColor out;
        pmHsvToRgb(&baseHsv, &out);
        return out;
    }
    return g_cfg.cursor;
}

void pmApplyTheme(uint8_t theme) {
    const RgbColor *pal = NULL;
    switch (theme) {
        case PM_THEME_PSONE_SLIM:      pal = kThemePsoneSlim; break;
        case PM_THEME_MIDNIGHT_OLED:   pal = kThemeMidnight; break;
        case PM_THEME_CUSTOM:          pal = NULL; break; /* keep custom colors */
        default:                        pal = kThemePs1Fat; break;
    }
    if (pal) {
        g_cfg.bg       = pal[0];
        g_cfg.frame    = pal[1];
        g_cfg.filelist = pal[2];
        g_cfg.text     = pal[3];
        g_cfg.cursor   = pal[4];
        pmRgbToHsv(&g_cfg.cursor, &g_cfg.cursorHsv);
        g_cfg.cursorVMax = g_cfg.cursorHsv.v;
        g_cfg.cursorDir = -1;
    }
    g_cfg.theme = theme;
}

static const uint16_t kScreensaverSecs[5] = {0, 30, 60, 120, 300};
void pmScreensaverFromIndex(uint8_t idx, uint16_t *secOut) { *secOut = kScreensaverSecs[idx > 4 ? 4 : idx]; }
uint8_t pmScreensaverToIndex(uint16_t sec) {
    for (uint8_t i = 0; i < 5; i++) if (kScreensaverSecs[i] == sec) return i;
    return 2;
}

static const uint8_t kAutostartSecs[4] = {0, 3, 5, 10};
void pmAutostartFromIndex(uint8_t idx, uint8_t *secOut) { *secOut = kAutostartSecs[idx > 3 ? 3 : idx]; }
uint8_t pmAutostartToIndex(uint8_t sec) {
    for (uint8_t i = 0; i < 4; i++) if (kAutostartSecs[i] == sec) return i;
    return 0;
}

/* ---- canonical ini ---- */
static void putRgb(char *out, int cap, int *n, const char *key, RgbColor c) {
    *n += snprintf(out + *n, (size_t)(cap - *n), "%s=%02X%02X%02X\n", key, c.r, c.g, c.b);
}
int pmCfgCanonicalBody(char *out, int cap) {
    int n = 0;
    out[0] = 0;
    putRgb(out, cap, &n, "background", g_cfg.bg);
    putRgb(out, cap, &n, "frame", g_cfg.frame);
    putRgb(out, cap, &n, "filelist", g_cfg.filelist);
    putRgb(out, cap, &n, "cursor", pmSettingsBaseCursor());
    putRgb(out, cap, &n, "text", g_cfg.text);
    n += snprintf(out + n, (size_t)(cap - n), "style=%u\n", g_cfg.style ? 1u : 0u);
    n += snprintf(out + n, (size_t)(cap - n), "wallpaper=%u\n", g_cfg.wallpaper ? 1u : 0u);
    n += snprintf(out + n, (size_t)(cap - n), "actopen=%u\n", g_cfg.openMask & BUTTON_MASK_X ? 14u :
                                                              (g_cfg.openMask & BUTTON_MASK_CIRCLE ? 13u : 14u));
    n += snprintf(out + n, (size_t)(cap - n), "actback=%u\n", g_cfg.backMask & BUTTON_MASK_CIRCLE ? 13u :
                                                              (g_cfg.backMask & BUTTON_MASK_X ? 14u : 13u));
    n += snprintf(out + n, (size_t)(cap - n), "lang=%d\n", pmLangCurrent());
    n += snprintf(out + n, (size_t)(cap - n), "screensaver=%u\n", (unsigned)g_cfg.screensaverSec);
    n += snprintf(out + n, (size_t)(cap - n), "theme=%u\n", (unsigned)g_cfg.theme);
    n += snprintf(out + n, (size_t)(cap - n), "opt_overclock=%u\n", g_cfg.optOverclock ? 1u : 0u);
    n += snprintf(out + n, (size_t)(cap - n), "opt_edc=%u\n", g_cfg.optEdc ? 1u : 0u);
    n += snprintf(out + n, (size_t)(cap - n), "opt_bootsector=%u\n", g_cfg.optBootsector ? 1u : 0u);
    n += snprintf(out + n, (size_t)(cap - n), "save_target=%u\n", (unsigned)g_cfg.saveTarget);
    n += snprintf(out + n, (size_t)(cap - n), "autostart=%u\n", (unsigned)g_cfg.autostartSec);
    n += snprintf(out + n, (size_t)(cap - n), "ppskin=%u\n", g_cfg.ppSkin ? 1u : 0u);
    if (n > cap) n = cap;
    return n;
}

uint32_t pmCfgComputeCrc32(void) {
    char body[768];
    int n = pmCfgCanonicalBody(body, (int)sizeof(body));
    return pmCrc32((const uint8_t *)body, (size_t)n);
}

int pmCfgToIni(char *out, int cap, uint32_t rev) {
    int n = pmCfgCanonicalBody(out, cap);
    uint32_t crc = pmCrc32((const uint8_t *)out, (size_t)n);
    n += snprintf(out + n, (size_t)(cap - n), "rev=%lu\n", (unsigned long)rev);
    n += snprintf(out + n, (size_t)(cap - n), "crc32=0x%08lX\n", (unsigned long)crc);
    n += snprintf(out + n, (size_t)(cap - n), "snow=%u\n",
                  (unsigned)(g_cfg.snow < PM_SEASON_COUNT ? g_cfg.snow : (PM_SEASON_COUNT - 1)));
    n += snprintf(out + n, (size_t)(cap - n), "latest=%s\n",
                  g_cfg.latest[0] ? g_cfg.latest : PM_SEASON_RELEASE_TAG);
    if (n > cap) n = cap;
    return n;
}

void pmCfgFillPayload(void *payloadOut) {
    PicoCfgPayload *p = (PicoCfgPayload *)payloadOut;
    memset(p, 0, sizeof(*p));
    p->magic = PICO_CFG_MAGIC;
    p->rev = g_cfg.rev;
    p->theme = g_cfg.theme;
    p->style = g_cfg.style ? 1u : 0u;
    p->wallpaper = g_cfg.wallpaper ? 1u : 0u;
    p->screensaverIdx = pmScreensaverToIndex(g_cfg.screensaverSec);
    p->actopen = (g_cfg.openMask & BUTTON_MASK_CIRCLE) ? 13u : 14u;
    p->actback = (g_cfg.backMask & BUTTON_MASK_X) ? 14u : 13u;
    p->optOverclock = g_cfg.optOverclock ? 1u : 0u;
    p->optEdc = g_cfg.optEdc ? 1u : 0u;
    p->optBootsector = g_cfg.optBootsector ? 1u : 0u;
    p->saveTarget = g_cfg.saveTarget;
    p->autostartIdx = pmAutostartToIndex(g_cfg.autostartSec);
    p->ppSkin = g_cfg.ppSkin ? 1u : 0u;
    p->lang = (uint8_t)pmLangCurrent();
    p->bg[0]=g_cfg.bg.r; p->bg[1]=g_cfg.bg.g; p->bg[2]=g_cfg.bg.b;
    p->frame[0]=g_cfg.frame.r; p->frame[1]=g_cfg.frame.g; p->frame[2]=g_cfg.frame.b;
    p->filelist[0]=g_cfg.filelist.r; p->filelist[1]=g_cfg.filelist.g; p->filelist[2]=g_cfg.filelist.b;
    p->text[0]=g_cfg.text.r; p->text[1]=g_cfg.text.g; p->text[2]=g_cfg.text.b;
    { RgbColor bc = pmSettingsBaseCursor(); p->cursor[0]=bc.r; p->cursor[1]=bc.g; p->cursor[2]=bc.b; }
    memcpy(p->gameId, MC_SAVE_GAMEID, sizeof(p->gameId) < 12 ? sizeof(p->gameId) : 12);
    /* crc32 matches SD canonical semantics for sync comparison */
    p->crc32 = pmCfgComputeCrc32();
    /* memcard payload integrity is checked separately in pm_memcard.c over this struct minus crc32;
       re-store transport crc here */
    p->crc32 = pmCrc32((const uint8_t *)p, sizeof(PicoCfgPayload) - sizeof(uint32_t));
}

typedef struct {
    const char *title;
    const char *lblTheme;
    const char *lblPpSkin;
    const char *lblStyle;
    const char *lblWallpaper;
    const char *lblSs;
    const char *lblAs;
    const char *lblBtn;
    const char *lblSaveTarget;
    const char *lblSave;
    const char *themeCustom;
    const char *styleListOnly;
    const char *styleListCover;
    const char *ssOff;
    const char *asOff;
    const char *asSecFmt;
    const char *btnWest;
    const char *btnEast;
    const char *stNoMc;
    const char *stMcErr;
    const char *stSaved;
    const char *stNoSd;
    const char *stSaving;
    const char *stUnsaved;
    const char *exitTitle;
    const char *exitYes;
    const char *exitNo;
    const char *exitCancel;
} SettingsUiStrings;

static const SettingsUiStrings s_setUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        "Configura\xe7\xf5""es", "Tema", "Tema PicoPlayer", "Estilo da lista", "Wallpaper",
        "Protetor de Tela", "Autoin\xed""cio", "Confirmar/Voltar", "Onde salvar", "Salvar",
        "Personalizado", "Apenas Lista", "Lista + Capa", "Desligado (0)", "Desativado",
        "%u seg", "Padr\xe3""o Ocidental (\x91/\x94)", "Padr\xe3""o Oriental (\x94/\x91)",
        "Nenhum Memory Card no Slot 1!", "Erro ao gravar Memory Card!",
        "Configura\xe7\xf5""es salvas!", "Sem cart\xe3""o SD!",
        "Salvando...", "Altera\xe7\xf5""es n\xe3""o salvas",
        "Salvar altera\xe7\xf5""es?", "Sim (Salvar)", "N\xe3""o (Descartar)", "Cancelar"
    },
    /* 1: EN */
    {
        "Settings", "Theme", "PicoPlayer Theme", "List Style", "Wallpaper",
        "Screensaver", "Autostart", "Confirm/Back", "Save Location", "Save",
        "Custom", "List Only", "List + Cover", "Off (0)", "Disabled",
        "%u sec", "Western Layout (\x91/\x94)", "Eastern Layout (\x94/\x91)",
        "No Memory Card in Slot 1!", "Memory Card write error!",
        "Settings saved!", "No SD card!",
        "Saving...", "Unsaved changes",
        "Save changes?", "Yes (Save)", "No (Discard)", "Cancel"
    },
    /* 2: DE */
    {
        "Einstellungen", "Design", "PicoPlayer-Design", "Listenstil", "Hintergrund",
        "Bildschirmschoner", "Autostart", "Best\xe4""t./Zur\xfc""ck", "Speicherort", "Speichern",
        "Benutzerdef.", "Nur Liste", "Liste + Cover", "Aus (0)", "Deaktiviert",
        "%u Sek", "Westlich (\x91/\x94)", "\xd6""stlich (\x94/\x91)",
        "Keine Memory Card in Slot 1!", "Memory Card Schreibfehler!",
        "Einstellungen gespeichert!", "Keine SD-Karte!",
        "Speichere...", "Ungespeicherte \xc4""nderungen",
        "\xc4""nderungen speichern?", "Ja (Speichern)", "Nein (Verwerfen)", "Abbrechen"
    },
    /* 3: ES */
    {
        "Configuraci\xf3""n", "Tema", "Tema PicoPlayer", "Estilo de lista", "Fondo",
        "Salvapantallas", "Autoinicio", "Confirmar/Volver", "Guardar en", "Guardar",
        "Personalizado", "Solo lista", "Lista + Car\xe1""t.", "Apagado (0)", "Desactivado",
        "%u seg", "Occidental (\x91/\x94)", "Oriental (\x94/\x91)",
        "\xa1""Sin Memory Card en Slot 1!", "\xa1""Error al grabar Memory Card!",
        "\xa1""Configuraci\xf3""n guardada!", "\xa1""Sin tarjeta SD!",
        "Guardando...", "Cambios sin guardar",
        "\xbf""Guardar cambios?", "S\xed"" (Guardar)", "No (Descartar)", "Cancelar"
    },
    /* 4: FR */
    {
        "Param\xe8""tres", "Th\xe8""me", "Th\xe8""me PicoPlayer", "Style de liste", "Fond d'\xe9""cran",
        "\xc9""cran de veille", "Auto-lancement", "Valider/Retour", "Enregistrer sur", "Enregistrer",
        "Personnalis\xe9""", "Liste seule", "Liste + Jaq.", "D\xe9""sactiv\xe9"" (0)", "D\xe9""sactiv\xe9""",
        "%u s", "Occidental (\x91/\x94)", "Oriental (\x94/\x91)",
        "Aucune Memory Card Slot 1 !", "Erreur \xe9""criture Memory Card !",
        "Param\xe8""tres enregistr\xe9""s !", "Aucune carte SD !",
        "Enregistrement...", "Modifications non sauv\xe9""es",
        "Enregistrer ?", "Oui (Sauver)", "Non (Ignorer)", "Annuler"
    },
    /* 5: IT */
    {
        "Impostazioni", "Tema", "Tema PicoPlayer", "Stile lista", "Sfondo",
        "Salvaschermo", "Avvio auto", "Conferma/Indietro", "Salva in", "Salva",
        "Personalizz.", "Solo lista", "Lista + Cover", "Spento (0)", "Disattivato",
        "%u sec", "Occidentale (\x91/\x94)", "Orientale (\x94/\x91)",
        "Nessuna Memory Card Slot 1!", "Errore scrittura Memory Card!",
        "Impostazioni salvate!", "Nessuna scheda SD!",
        "Salvataggio...", "Modifiche non salvate",
        "Salvare modifiche?", "S\xec"" (Salva)", "No (Scarta)", "Annulla"
    },
    /* 6: NL */
    {
        "Instellingen", "Thema", "PicoPlayer-thema", "Lijstweergave", "Achtergrond",
        "Screensaver", "Autostart", "Bevestigen/terug", "Opslaan op", "Opslaan",
        "Aangepast", "Alleen lijst", "Lijst met hoes", "Uit (0)", "Uit",
        "%u sec", "Westers (\x91/\x94)", "Oosters (\x94/\x91)",
        "Geen memorycard in slot 1!", "Schrijven naar memorycard mislukt!",
        "Instellingen opgeslagen!", "Geen SD-kaart!",
        "Opslaan...", "Niet opgeslagen",
        "Wijzigingen opslaan?", "Ja (opslaan)", "Nee (verwerpen)", "Annuleren"
    }
};

static const SettingsUiStrings *setLang(void) {
    return &s_setUi[pmLangIndex6()];
}

static const char *s_lastSaveStatus = NULL;

static void pmSendSaveCfgToSd(const char *ini, int iniLen) {
    /* stream canonical config.ini (~350 B) as 16-bit LE words, then atomic commit on RP2040 Core 1 */
    picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)(PICO_EXT_SAVE_CFG << 1));        /* begin */
    for (int i = 0; i < iniLen; i += 2) {
        uint8_t lo = (uint8_t)ini[i];
        uint8_t hi = (uint8_t)((i + 1 < iniLen) ? ini[i + 1] : '\n');
        picoSendCommand(PICO_CMD_IO_DATA, (uint16_t)(lo | ((uint16_t)hi << 8)));
    }
    picoSendCommand(PICO_CMD_EXTENDED, (uint16_t)((PICO_EXT_SAVE_CFG << 1) | 1)); /* commit */
}

bool pmSettingsSave(void) {
    const SettingsUiStrings *ui = setLang();
    uint32_t oldRev = g_cfg.rev;
    uint32_t newRev = oldRev + 1u;

    if (g_cfg.saveTarget == PM_SAVE_MC) {
        bool mcPresent = pmMcPresent();
        if (!mcPresent) {
            s_lastSaveStatus = ui->stNoMc;
            g_cfg.rev = oldRev;
            return false;
        }
        PicoCfgPayload p;
        g_cfg.rev = newRev;
        pmCfgFillPayload(&p);
        p.crc32 = pmCrc32((const uint8_t *)&p, sizeof(PicoCfgPayload) - sizeof(uint32_t));
        bool mcOk = pmMcWriteSave(&p);
        if (!mcOk) {
            s_lastSaveStatus = ui->stMcErr;
            g_cfg.rev = oldRev;
            return false;
        }
        /* Persist save_target=1 in SD:/config.ini so next boot knows to load from MC. */
        if (pmSysInfoIsSdPresent()) {
            char ini[1024];
            int iniLen = pmCfgToIni(ini, (int)sizeof(ini), newRev);
            pmSendSaveCfgToSd(ini, iniLen);
        }
        g_cfg.rev = newRev;
        g_cfg.crc32 = pmCfgComputeCrc32();
        s_lastSaveStatus = ui->stSaved;
        return true;
    }

    /* PM_SAVE_SD */
    pmSysInfoRefreshLive();
    if (!pmSysInfoIsSdPresent()) {
        g_cfg.saveTarget = PM_SAVE_MC;
        s_lastSaveStatus = ui->stNoSd;
        g_cfg.rev = oldRev;
        return false;
    }
    g_cfg.saveTarget = PM_SAVE_SD;
    char ini[1024];
    int iniLen = pmCfgToIni(ini, (int)sizeof(ini), newRev);
    pmSendSaveCfgToSd(ini, iniLen);
    g_cfg.rev = newRev;
    g_cfg.crc32 = pmCfgComputeCrc32();
    s_lastSaveStatus = ui->stSaved;
    return true;
}

bool pmSettingsApplyReleaseSeasonDefault(void) {
    if (strcmp(g_cfg.latest, PM_SEASON_RELEASE_TAG) == 0) {
        return false;
    }
    g_cfg.snow = PM_SEASON_RELEASE_DEFAULT;
    strncpy(g_cfg.latest, PM_SEASON_RELEASE_TAG, sizeof(g_cfg.latest) - 1u);
    g_cfg.latest[sizeof(g_cfg.latest) - 1u] = '\0';
    if (pmSysInfoIsSdPresent()) {
        uint32_t nextRev = g_cfg.rev + 1u;
        char ini[1024];
        int iniLen = pmCfgToIni(ini, (int)sizeof(ini), nextRev);
        pmSendSaveCfgToSd(ini, iniLen);
        g_cfg.rev = nextRev;
        g_cfg.crc32 = pmCfgComputeCrc32();
        /* Wait for RP2040 Core 1 to consume SAVE_CFG before subsequent directory commands. */
        for (int i = 0; i < 80; i++) {
            delayMicroseconds(1000);
        }
    }
    return true;
}

/* ---- Settings screen ---- */
#define SETTINGS_W 300
#define SETTINGS_H 224

static const char *kPpSkinNames[2] = {"PlayStation", "PSone"};
static const char *kSaveNames[2]  = {"SD (config.ini)", "Memory Card (Slot 1)"};
static const char *kSsVals[5]     = {NULL, "30s", "60s", "120s", "300s"};

static void pmSettingsCopyCustomColors(RgbColor dst[5], const MenuConfig *src) {
    dst[0] = src->bg; dst[1] = src->frame; dst[2] = src->filelist; dst[3] = src->text; dst[4] = src->cursor;
}

/* Format an option value with directional indicators matching the clamp input:
 *   count <= 1     -> "Value"          (no arrows)
 *   idx == 0       -> "Value \x89"     (right arrow only)
 *   idx == count-1 -> "\x88 Value"     (left arrow only)
 *   middle         -> "\x88 Value \x89" */
static const char *pmSettingsFormatValue(char *out, size_t outSize,
                                         int idx, int count, const char *value) {
    if (count <= 1) {
        snprintf(out, outSize, "%s", value);
    } else if (idx <= 0) {
        snprintf(out, outSize, "%s \x89", value);
    } else if (idx >= count - 1) {
        snprintf(out, outSize, "\x88 %s", value);
    } else {
        snprintf(out, outSize, "\x88 %s \x89", value);
    }
    return out;
}

/* Advance an option index using only LEFT/RIGHT, clamping at the ends (no wrap,
 * no change). The confirm button does not alter option values; it is reserved
 * for Salvar/Voltar and modal confirmation. Returns true only on change. */
static bool pmSettingsStepIndex(int *idx, int count,
                                bool leftPressed, bool rightPressed) {
    if (count <= 1) return false;
    int cur = *idx;
    if (cur < 0) cur = 0;
    if (cur >= count) cur = count - 1;
    int next = cur;
    if (leftPressed) {
        if (cur > 0) next = cur - 1;
    } else if (rightPressed) {
        if (cur < count - 1) next = cur + 1;
    }
    if (next == cur) {
        *idx = cur;
        return false;
    }
    *idx = next;
    return true;
}

bool pmSettingsDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                              uint16_t buttons, uint16_t prevButtons,
                              void (*sfxClick)(void), void (*sfxSlide)(void)) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    const SettingsUiStrings *ui = setLang();
    static int sel = 0;
    static bool init = false;
    static bool s_dirty = false;
    static bool s_confirmExit = false;
    static int  s_confirmSel = 0;
    static bool s_ignoreBackUntilRelease = false;
    static MenuConfig s_snap;
    static int savedLang;
    static const int langIds[PM_LANG_COUNT] = {8, 0, 1, 2, 3, 5, PM_LANG_NL};
    static const char *langNames[PM_LANG_COUNT] = {
        "Portugu\xea""s (BR)", "English", "Deutsch", "Espa\xf1ol", "Fran\xe7""ais", "Italiano", "Nederlands"
    };
    static const char *langLabels[PM_LANG_COUNT] = {
        "Idioma", "Language", "Sprache", "Idioma", "Langue", "Lingua", "Taal"
    };
    int langIdx = pmLangIndex6();
    static RgbColor s_customPal[5];
    static const char *s_statusMsg = NULL;
    static bool s_pendingSave = false;
    static bool s_pendingExitAfterSave = false;
    static bool s_wallProbed = false; /* probe de wallpaper adiada do boot */

    if (!init) {
        sel = 0;
        s_dirty = false;
        s_confirmExit = false;
        s_confirmSel = 0;
        s_ignoreBackUntilRelease = false;
        pmSysInfoRefreshLive();
        if (!pmSysInfoIsSdPresent()) {
            g_cfg.saveTarget = PM_SAVE_MC;
            g_cfg.wallpaperAvailable = false;
            g_cfg.hasWallpaperTex = false;
            s_wallProbed = false;
        } else {
            s_wallProbed = false;
        }
        s_snap = g_cfg;
        savedLang = pmLangCurrent();
        s_snap.cursor = pmSettingsBaseCursor();
        pmSettingsCopyCustomColors(s_customPal, &s_snap);
        s_statusMsg = NULL;
        s_pendingSave = false;
        s_pendingExitAfterSave = false;
        init = true;
    }

    if (s_pendingSave) {
        s_pendingSave = false;
        bool savedOk = pmSettingsSave();
        s_statusMsg = s_lastSaveStatus ? s_lastSaveStatus
                                       : (savedOk ? ui->stSaved : ui->stMcErr);
        if (savedOk) {
            s_snap = g_cfg;
            savedLang = pmLangCurrent();
            s_snap.cursor = pmSettingsBaseCursor();
            s_dirty = false;
            if (s_pendingExitAfterSave) {
                s_pendingExitAfterSave = false;
                init = false;
                return false;
            }
        } else {
            s_pendingExitAfterSave = false;
        }
    }

    if (!s_wallProbed) {
        pmDetectWallpaper();
        s_wallProbed = true;
    }
    bool wallpaperOpt = g_cfg.wallpaperAvailable;
    bool showOc = pmSysInfoIsOverclockBuild();

    /* Dynamic row indices:
     * language, theme, ppskin, snow, style, [wallpaper], screensaver, autostart, btn, [overclock], edc, bootsector, save_target, save, back */
    int r = 0;
    int idxLang = r++;
    int idxTheme  = r++;
    int idxPpSkin = r++;
    int idxSnow   = r++;
    int idxStyle  = r++;
    int idxWall  = wallpaperOpt ? r++ : -1;
    int idxSs    = r++;
    int idxAs    = r++;
    int idxBtn   = r++;
    int idxOc    = showOc ? r++ : -1;
    int idxEdc   = r++;
    int idxBs    = r++;
    int idxSaveTarget = r++;
    int idxSave  = r++;
    int idxBack  = r++;
    int rowCount = r;

    if (sel >= rowCount) sel = rowCount - 1;
    if (sel < 0) sel = 0;

    int boxX = 10, boxY = 8;
    pmDrawBox(chain, boxX, boxY, SETTINGS_W, SETTINGS_H, true, g_cfg.filelist, false);
    pmPrintString(chain, font, boxX + 6, boxY + 4, ui->title, boxX + SETTINGS_W - 4);

    if (s_ignoreBackUntilRelease) {
        if ((buttons & g_cfg.backMask) == 0u) {
            s_ignoreBackUntilRelease = false;
        }
    }
    bool openPressed  = (pressed & g_cfg.openMask) != 0;
    bool leftPressed  = (pressed & BUTTON_MASK_LEFT) != 0;
    bool rightPressed = (pressed & BUTTON_MASK_RIGHT) != 0;
    bool backPressed = !s_ignoreBackUntilRelease &&
                       ((g_cfg.backMask & buttons) == 0u) && ((g_cfg.backMask & prevButtons) != 0u);

    if (s_confirmExit) {
        if (pressed & BUTTON_MASK_DOWN) {
            s_confirmSel = (s_confirmSel + 1) % 3;
            if (sfxClick) sfxClick();
        } else if (pressed & BUTTON_MASK_UP) {
            s_confirmSel = (s_confirmSel > 0) ? s_confirmSel - 1 : 2;
            if (sfxClick) sfxClick();
        } else if (backPressed) {
            if (sfxSlide) sfxSlide();
            s_confirmExit = false;
        } else if (openPressed) {
            if (sfxSlide) sfxSlide();
            if (s_confirmSel == 0) {
                s_confirmExit = false;
                s_statusMsg = ui->stSaving;
                s_pendingSave = true;
                s_pendingExitAfterSave = true;
            } else if (s_confirmSel == 1) {
                g_cfg = s_snap;
                pmLangSelect(savedLang);
                pmRgbToHsv(&g_cfg.cursor, &g_cfg.cursorHsv);
                g_cfg.cursorVMax = g_cfg.cursorHsv.v;
                g_cfg.cursorDir = -1;
                s_dirty = false;
                init = false;
                return false;
            } else {
                s_confirmExit = false;
            }
        }
    } else {
        /* input */
        if (pressed & BUTTON_MASK_DOWN) { sel = (sel + 1) % rowCount; if (sfxClick) sfxClick(); }
        else if (pressed & BUTTON_MASK_UP) { sel = (sel > 0) ? sel - 1 : rowCount - 1; if (sfxClick) sfxClick(); }

        if (backPressed) {
            if (sfxSlide) sfxSlide();
            if (s_dirty) {
                s_confirmExit = true;
                s_confirmSel = 0;
            } else {
                init = false;
                return false;
            }
        } else if (openPressed || leftPressed || rightPressed) {
            bool changed = false;
            if (sel == idxLang) {
                if (pmSettingsStepIndex(&langIdx, PM_LANG_COUNT, leftPressed, rightPressed)) {
                    pmLangSelect(langIds[langIdx]);
                    ui = setLang();
                    changed = true;
                }
            } else if (sel == idxTheme) {
                int next = (int)(g_cfg.theme & 3u);
                if (pmSettingsStepIndex(&next, 4, leftPressed, rightPressed)) {
                    if (g_cfg.theme == PM_THEME_CUSTOM) pmSettingsCopyCustomColors(s_customPal, &g_cfg);
                    if (next == PM_THEME_CUSTOM) {
                        g_cfg.bg = s_customPal[0]; g_cfg.frame = s_customPal[1];
                        g_cfg.filelist = s_customPal[2]; g_cfg.text = s_customPal[3]; g_cfg.cursor = s_customPal[4];
                        pmRgbToHsv(&g_cfg.cursor, &g_cfg.cursorHsv);
                        g_cfg.cursorVMax = g_cfg.cursorHsv.v; g_cfg.cursorDir = -1;
                    }
                    pmApplyTheme((uint8_t)next);
                    changed = true;
                }
            } else if (sel == idxPpSkin) {
                int next = g_cfg.ppSkin ? 1 : 0;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    g_cfg.ppSkin = (uint8_t)next;
                    changed = true;
                }
            } else if (sel == idxSnow) {
                int next = (int)(g_cfg.snow < PM_SEASON_COUNT ? g_cfg.snow : (PM_SEASON_COUNT - 1));
                if (pmSettingsStepIndex(&next, PM_SEASON_COUNT, leftPressed, rightPressed)) {
                    g_cfg.snow = (uint8_t)next;
                    changed = true;
                }
            } else if (sel == idxStyle) {
                int next = g_cfg.style ? 1 : 0;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    g_cfg.style = (uint8_t)next;
                    changed = true;
                }
            } else if (wallpaperOpt && sel == idxWall) {
                int next = g_cfg.wallpaper ? 1 : 0;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    bool nv = (next != 0);
                    g_cfg.wallpaper = nv;
                    if (nv && !g_cfg.hasWallpaperTex) {
                        waitForDMADone();
                        waitForGP0Ready();
                        pmWallpaperLoad();
                    }
                    changed = true;
                }
            } else if (sel == idxSs) {
                int next = (int)pmScreensaverToIndex(g_cfg.screensaverSec);
                if (pmSettingsStepIndex(&next, 5, leftPressed, rightPressed)) {
                    pmScreensaverFromIndex((uint8_t)next, &g_cfg.screensaverSec);
                    changed = true;
                }
            } else if (sel == idxAs) {
                int next = (int)pmAutostartToIndex(g_cfg.autostartSec);
                if (pmSettingsStepIndex(&next, 4, leftPressed, rightPressed)) {
                    pmAutostartFromIndex((uint8_t)next, &g_cfg.autostartSec);
                    changed = true;
                }
            } else if (sel == idxBtn) {
                int next = ((g_cfg.openMask & BUTTON_MASK_X) != 0) ? 0 : 1;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    if (next == 0) {
                        g_cfg.openMask = BUTTON_MASK_X;      g_cfg.backMask = BUTTON_MASK_CIRCLE;
                        g_cfg.openGlyph = 0x91; g_cfg.backGlyph = 0x94;
                    } else {
                        g_cfg.openMask = BUTTON_MASK_CIRCLE; g_cfg.backMask = BUTTON_MASK_X;
                        g_cfg.openGlyph = 0x94; g_cfg.backGlyph = 0x91;
                    }
                    s_ignoreBackUntilRelease = true;
                    changed = true;
                }
            } else if (showOc && sel == idxOc) {
                int next = g_cfg.optOverclock ? 1 : 0;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    g_cfg.optOverclock = (next != 0);
                    changed = true;
                }
            } else if (sel == idxEdc) {
                int next = g_cfg.optEdc ? 1 : 0;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    g_cfg.optEdc = (next != 0);
                    changed = true;
                }
            } else if (sel == idxBs) {
                int next = g_cfg.optBootsector ? 1 : 0;
                if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                    g_cfg.optBootsector = (next != 0);
                    changed = true;
                }
            } else if (sel == idxSaveTarget) {
                if (pmSysInfoIsSdPresent()) {
                    int next = (g_cfg.saveTarget == PM_SAVE_MC) ? 1 : 0;
                    if (pmSettingsStepIndex(&next, 2, leftPressed, rightPressed)) {
                        g_cfg.saveTarget = (next != 0) ? PM_SAVE_MC : PM_SAVE_SD;
                        changed = true;
                    }
                }
            } else if (sel == idxSave && openPressed) {
                if (sfxSlide) sfxSlide();
                s_statusMsg = ui->stSaving;
                s_pendingSave = true;
                s_pendingExitAfterSave = false;
            } else if (sel == idxBack && openPressed) {
                if (sfxSlide) sfxSlide();
                if (s_dirty) {
                    s_confirmExit = true;
                    s_confirmSel = 0;
                } else {
                    init = false;
                    return false;
                }
            }
            if (changed) {
                s_dirty = true;
                s_statusMsg = NULL;
                if (sfxClick) sfxClick();
            }
        }
    }

    /* draw rows (aligned config | valor two-column layout) */
    int rowStep = (rowCount >= 15) ? 12 : ((rowCount >= 13) ? 13 : 14);
    int y = boxY + ((rowCount >= 15) ? 16 : ((rowCount >= 13) ? 17 : 20));
    int colDivX = boxX + 144;
    int tableTopY = y - 1;
    /* Column width check (pmMeasureString):
     * left  boxX+8..colDivX-4 = 18..150: widest label "Correção Bootsector" = 110 px
     * right colDivX+6..boxX+SETTINGS_W-4 = 160..306: widest value
     *       "Padrão Ocidental (\x91/\x94) \x89" = 136 px -> fits with 10 px margin. */
    bool confirmX = (g_cfg.openMask & BUTTON_MASK_X) != 0;
    bool sdPresent = pmSysInfoIsSdPresent();
    int themeIdx   = (int)(g_cfg.theme & 3u);
    int ppSkinIdx  = g_cfg.ppSkin ? 1 : 0;
    int snowIdx    = (int)(g_cfg.snow < PM_SEASON_COUNT ? g_cfg.snow : (PM_SEASON_COUNT - 1));
    const char *seasonNames[PM_SEASON_COUNT] = {
        g_lang->seasonOff,
        g_lang->seasonChristmas,
        g_lang->seasonNewYear
    };
    int styleIdx   = g_cfg.style ? 1 : 0;
    int wallIdx    = g_cfg.wallpaper ? 1 : 0;
    int ssIdx      = (int)pmScreensaverToIndex(g_cfg.screensaverSec);
    int asIdx      = (int)pmAutostartToIndex(g_cfg.autostartSec);
    int btnIdx     = confirmX ? 0 : 1;
    int ocIdx      = g_cfg.optOverclock ? 1 : 0;
    int edcIdx     = g_cfg.optEdc ? 1 : 0;
    int bsIdx      = g_cfg.optBootsector ? 1 : 0;
    int saveIdx    = sdPresent ? ((g_cfg.saveTarget == PM_SAVE_MC) ? 1 : 0) : 1;
    int saveCount  = sdPresent ? 2 : 1;
    char rowVal[80];

    #define ROW(idx, label, valIdx, valCount, valStr) do { \
        if (idx == sel) pmDrawSolidRect(chain, boxX+4, y-1, SETTINGS_W-8, rowStep-1, g_cfg.cursor); \
        pmPrintString(chain, font, boxX+8, y, label, colDivX-4); \
        pmPrintString(chain, font, colDivX+6, y, \
                      pmSettingsFormatValue(rowVal, sizeof(rowVal), valIdx, valCount, valStr), \
                      boxX+SETTINGS_W-4); \
        y += rowStep; } while(0)

    const char *themeNames[4] = {"PlayStation", "PSone", "Midnight/OLED", ui->themeCustom};
    const char *ssName = (ssIdx == 0) ? ui->ssOff : kSsVals[ssIdx];
    char asBuf[20];
    const char *asName;
    if (asIdx == 0) {
        asName = ui->asOff;
    } else {
        snprintf(asBuf, sizeof(asBuf), ui->asSecFmt, (unsigned)kAutostartSecs[asIdx]);
        asName = asBuf;
    }
    ROW(idxLang, langLabels[langIdx], langIdx, PM_LANG_COUNT, langNames[langIdx]);
    ROW(idxTheme, ui->lblTheme, themeIdx, 4, themeNames[themeIdx]);
    ROW(idxPpSkin, ui->lblPpSkin, ppSkinIdx, 2, kPpSkinNames[ppSkinIdx]);
    ROW(idxSnow, g_lang->seasonalEvents, snowIdx, PM_SEASON_COUNT, seasonNames[snowIdx]);
    ROW(idxStyle, ui->lblStyle, styleIdx, 2, g_cfg.style ? ui->styleListOnly : ui->styleListCover);
    const char *on = pmLangCurrent() == PM_LANG_NL ? "Aan" : "ON";
    const char *off = pmLangCurrent() == PM_LANG_NL ? "Uit" : "OFF";
    if (wallpaperOpt) { ROW(idxWall, ui->lblWallpaper, wallIdx, 2, wallIdx ? on : off); }
    ROW(idxSs, ui->lblSs, ssIdx, 5, ssName);
    ROW(idxAs, ui->lblAs, asIdx, 4, asName);
    ROW(idxBtn, ui->lblBtn, btnIdx, 2, confirmX ? ui->btnWest : ui->btnEast);
    if (showOc) { ROW(idxOc, g_lang->overclock, ocIdx, 2, ocIdx ? on : off); }
    ROW(idxEdc, g_lang->edcCorrection, edcIdx, 2, edcIdx ? on : off);
    ROW(idxBs, g_lang->bootsectorFix, bsIdx, 2, bsIdx ? on : off);
    ROW(idxSaveTarget, ui->lblSaveTarget, saveIdx, saveCount,
        saveIdx && pmLangCurrent() == PM_LANG_NL ? "Memorycard (slot 1)" : kSaveNames[saveIdx]);
    pmDrawSolidRect(chain, colDivX, tableTopY, 1, (y - 1) - tableTopY, g_cfg.frame);
    pmDrawSolidRect(chain, boxX + 6, y + 1, SETTINGS_W - 12, 1, g_cfg.frame);
    y += 4;
    if (idxSave == sel) pmDrawSolidRect(chain, boxX+4, y-1, SETTINGS_W-8, rowStep-1, g_cfg.cursor);
    pmPrintString(chain, font, boxX+8, y, ui->lblSave, boxX+SETTINGS_W-4); y += rowStep;
    if (idxBack == sel) pmDrawSolidRect(chain, boxX+4, y-1, SETTINGS_W-8, rowStep-1, g_cfg.cursor);
    pmPrintString(chain, font, boxX+8, y, g_lang->back, boxX+SETTINGS_W-4); y += rowStep;
    #undef ROW

    {
        if (s_statusMsg) {
            pmPrintString(chain, font, boxX+8, boxY+SETTINGS_H-15, s_statusMsg, boxX+SETTINGS_W-4);
        } else if (s_dirty) {
            pmPrintString(chain, font, boxX+8, boxY+SETTINGS_H-15, ui->stUnsaved, boxX+SETTINGS_W-4);
        }
    }

    if (s_confirmExit) {
        const char *confirmOpts[3] = {
            ui->exitYes,
            ui->exitNo,
            ui->exitCancel
        };
        int cw = 188, ch = 76;
        int cx = (320 - cw) / 2;
        int cy = (240 - ch) / 2;
        pmDrawBox(chain, cx, cy, cw, ch, true, g_cfg.bg, false);
        pmPrintString(chain, font, cx + 10, cy + 6, ui->exitTitle, cx + cw - 6);
        for (int i = 0; i < 3; i++) {
            int oy = cy + 24 + i * 15;
            if (i == s_confirmSel) {
                pmDrawSolidRect(chain, cx + 6, oy - 1, cw - 12, 13, g_cfg.cursor);
            }
            pmPrintString(chain, font, cx + 12, oy, confirmOpts[i], cx + cw - 6);
        }
    }
    return true;
}

bool pmSettingsSyncOnBoot(DMAChain *chain, const TextureInfo *font, uint16_t buttons, uint16_t prevButtons) {
    (void)chain; (void)font; (void)buttons; (void)prevButtons;
    /* When save_target == PM_SAVE_MC (or no SD/config.ini), load Memory Card.
     * If SD config.ini was also present, arbitrate by revision: never let a stale
     * MC save overwrite a newer rev written on SD (e.g. from PicoManager). */
    PicoCfgPayload mc;
    if (pmMcReadSave(&mc)) {
        if (mc.magic == PICO_CFG_MAGIC) {
            if (g_cfg.sdConfigFound && mc.rev < g_cfg.rev) {
                return false;
            }
            /* adopt MC settings while keeping save_target=PM_SAVE_MC */
            g_cfg.rev = mc.rev;
            g_cfg.theme = mc.theme; if (g_cfg.theme > 3) g_cfg.theme = 0;
            g_cfg.style = mc.style ? 1u : 0u;
            g_cfg.wallpaper = mc.wallpaper ? true : false;
            uint16_t ss; pmScreensaverFromIndex(mc.screensaverIdx, &ss); g_cfg.screensaverSec = ss;
            g_cfg.openMask = (mc.actopen == 13u) ? BUTTON_MASK_CIRCLE : BUTTON_MASK_X;
            g_cfg.backMask = (mc.actback == 14u) ? BUTTON_MASK_X : BUTTON_MASK_CIRCLE;
            g_cfg.openGlyph = (g_cfg.openMask == BUTTON_MASK_X) ? 0x91 : 0x94;
            g_cfg.backGlyph = (g_cfg.backMask == BUTTON_MASK_CIRCLE) ? 0x94 : 0x91;
            g_cfg.optOverclock = mc.optOverclock != 0;
            g_cfg.optEdc = mc.optEdc != 0;
            g_cfg.optBootsector = mc.optBootsector != 0;
            g_cfg.saveTarget = PM_SAVE_MC;
            { uint8_t as = 0; pmAutostartFromIndex(mc.autostartIdx, &as); g_cfg.autostartSec = as; }
            g_cfg.ppSkin = mc.ppSkin ? 1u : 0u;
            pmLangSelect((int)mc.lang);
            g_cfg.bg = (RgbColor){mc.bg[0],mc.bg[1],mc.bg[2]};
            g_cfg.frame = (RgbColor){mc.frame[0],mc.frame[1],mc.frame[2]};
            g_cfg.filelist = (RgbColor){mc.filelist[0],mc.filelist[1],mc.filelist[2]};
            g_cfg.text = (RgbColor){mc.text[0],mc.text[1],mc.text[2]};
            g_cfg.cursor = (RgbColor){mc.cursor[0],mc.cursor[1],mc.cursor[2]};
            pmApplyTheme(g_cfg.theme);
            return true;
        }
    }
    if (!pmSysInfoIsSdPresent()) {
        g_cfg.saveTarget = PM_SAVE_MC;
    }
    return false;
}
