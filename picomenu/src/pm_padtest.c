#include "pm_padtest.h"
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_settings.h"
#include "pm_ui.h"
#include "pp_skin.h"
#include "pu20_skin.h"
#include "controller.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PT_EXIT_FRAMES 45
#define PT_WIN_FRAMES  60
#define PT_MISS_LIMIT  8

typedef struct {
    uint8_t lxMin, lxMax, lyMin, lyMax;
    uint8_t rxMin, rxMax, ryMin, ryMax;
} PadPeaks;

static int  s_activePort = 0;
static bool s_panelFocus = false;
static int  s_actionIdx = 0;

static uint8_t s_motorSmall[2]  = {0, 0};
static uint8_t s_motorLarge[2]  = {0, 0};
static uint8_t s_motorKillFrames = 0;
static uint8_t s_rearmRumbleFrames[2] = {0, 0};
static bool    s_rumbleTried[2] = {false, false};
static bool    s_rumbleOk[2]    = {false, false};

static uint16_t s_prevButtons    = 0xFFFFu;
static uint16_t s_prevOtherBtns  = 0xFFFFu;
static int      s_okCount        = 0;
static int      s_frameInWin     = 0;
static int      s_lastOkRate     = 0;
static int      s_exitHoldFrames = 0;

static PadPeaks    s_peaks[2];
static PadRawState s_cur;
static bool        s_curValid = false;
static uint8_t     s_missCount = 0;
static uint32_t    s_ptFrame = 0;
static bool        s_wakeLatch = false;
static bool        s_hadActivity = false;

static int ptAbsDiff(int a, int b) {
    int d = a - b;
    return (d < 0) ? -d : d;
}

static const Pu20Rgb kWhite  = {255, 255, 255};
static const Pu20Rgb kWarnBg = {232, 160, 32};

static bool ptIsSlim(void) {
    return (g_cfg.theme == PM_THEME_PSONE_SLIM);
}

static void ptSolid(DMAChain *chain, int x, int y, int w, int h, Pu20Rgb c) {
    RgbColor rc = { c.r, c.g, c.b };
    pmDrawSolidRect(chain, x, y, w, h, rc);
}

static void ptText(DMAChain *chain, const TextureInfo *font,
                   int x, int y, const char *str, int maxX, bool forceLight) {
    if (ptIsSlim() && !forceLight) {
        pu20DrawText(chain, font, x, y, str, maxX, (Pu20Rgb){ 32, 34, 32 });
    } else {
        pu20DrawTextShadow(chain, font, x, y, str, maxX, kWhite);
    }
}

static void ptBackground(DMAChain *chain) {
    switch (g_cfg.theme) {
        case PM_THEME_PSONE_SLIM:
            pu20DrawSlimBackground(chain, 320, 240, s_ptFrame);
            break;
        case PM_THEME_MIDNIGHT_OLED:
            ptSolid(chain, 0, 0, 320, 240, (Pu20Rgb){ 0, 0, 0 });
            break;
        case PM_THEME_CUSTOM:
            pmDrawSolidRect(chain, 0, 0, 320, 240, g_cfg.bg);
            break;
        default:
            pu20DrawShellBackground(chain, 320, 240, s_ptFrame);
            break;
    }
    if (g_cfg.snow == PM_SEASON_NEWYEAR || (g_cfg.snow == PM_SEASON_CHRISTMAS && !ptIsSlim())) {
        pmDrawSeasonalBg(chain, s_ptFrame);
    }
}

static void ptPanel(DMAChain *chain, int x, int y, int w, int h, bool active) {
    if (ptIsSlim()) {
        Pu20Rgb top = active ? (Pu20Rgb){ 210, 212, 206 } : (Pu20Rgb){ 194, 196, 190 };
        Pu20Rgb bot = active ? (Pu20Rgb){ 172, 174, 168 } : (Pu20Rgb){ 160, 162, 156 };
        Pu20Rgb hi  = (Pu20Rgb){ 236, 238, 232 };
        Pu20Rgb lo  = (Pu20Rgb){  88,  90,  86 };
        pu20DrawGradientQuad(chain, x, y, x + w, y + h, top, top, bot, bot, false);
        ptSolid(chain, x, y, w, 2, hi);
        ptSolid(chain, x, y, 2, h, hi);
        ptSolid(chain, x, y + h - 2, w, 2, lo);
        ptSolid(chain, x + w - 2, y, 2, h, lo);
    } else {
        pu20DrawGlossPanel(chain, x, y, w, h, active);
    }
}

static void ptTitleBox(DMAChain *chain, int x, int y, int w, int h) {
    if (ptIsSlim()) {
        Pu20Rgb edge = { 148, 150, 144 };
        Pu20Rgb glow = { 216, 218, 212 };
        int midX = x + w / 2;
        pu20DrawGradientQuad(chain, x + 2, y + 2, midX, y + h - 2, edge, glow, edge, glow, false);
        pu20DrawGradientQuad(chain, midX, y + 2, x + w - 2, y + h - 2, glow, edge, glow, edge, false);
        ptSolid(chain, x, y, w, 2, (Pu20Rgb){ 238, 240, 234 });
        ptSolid(chain, x, y, 2, h, (Pu20Rgb){ 238, 240, 234 });
        ptSolid(chain, x, y + h - 2, w, 2, (Pu20Rgb){ 80, 82, 78 });
        ptSolid(chain, x + w - 2, y, 2, h, (Pu20Rgb){ 80, 82, 78 });
    } else {
        pu20DrawTitlePanelRect(chain, x, y, w, h);
    }
}

static void ptBevelButton(DMAChain *chain, int x, int y, int w, int h,
                          bool pressed, bool focused) {
    if (pressed) {
        Pu20Rgb fill = ptIsSlim() ? (Pu20Rgb){ 28, 168, 84 } : (Pu20Rgb){ 40, 216, 108 };
        Pu20Rgb hi   = ptIsSlim() ? (Pu20Rgb){ 120, 224, 156 } : (Pu20Rgb){ 160, 255, 192 };
        Pu20Rgb lo   = (Pu20Rgb){ 12, 86, 40 };
        ptSolid(chain, x, y, w, h, fill);
        ptSolid(chain, x, y, w, 1, hi);
        ptSolid(chain, x, y, 1, h, hi);
        ptSolid(chain, x, y + h - 1, w, 1, lo);
        ptSolid(chain, x + w - 1, y, 1, h, lo);
    } else if (ptIsSlim()) {
        Pu20Rgb fill = focused ? (Pu20Rgb){ 92, 96, 92 } : (Pu20Rgb){ 172, 174, 168 };
        Pu20Rgb hi   = focused ? (Pu20Rgb){ 148, 152, 146 } : (Pu20Rgb){ 228, 230, 224 };
        Pu20Rgb lo   = focused ? (Pu20Rgb){ 38, 40, 38 } : (Pu20Rgb){ 92, 94, 90 };
        ptSolid(chain, x, y, w, h, fill);
        ptSolid(chain, x, y, w, 1, hi);
        ptSolid(chain, x, y, 1, h, hi);
        ptSolid(chain, x, y + h - 1, w, 1, lo);
        ptSolid(chain, x + w - 1, y, 1, h, lo);
    } else {
        pu20DrawShellButton(chain, x, y, w, h, focused);
    }
}

static void resetPeaks(int port) {
    PadPeaks *p = &s_peaks[port];
    p->lxMin = p->lxMax = 128;
    p->lyMin = p->lyMax = 128;
    p->rxMin = p->rxMax = 128;
    p->ryMin = p->ryMax = 128;
}

static bool isAnalogDev(uint8_t devType) {
    return (devType == 0x5 || devType == 0x7);
}

static void updatePeaks(int port, const PadRawState *st) {
    if (!isAnalogDev(st->devType)) return;
    PadPeaks *p = &s_peaks[port];
    if (st->lx < p->lxMin) p->lxMin = st->lx;
    if (st->lx > p->lxMax) p->lxMax = st->lx;
    if (st->ly < p->lyMin) p->lyMin = st->ly;
    if (st->ly > p->lyMax) p->lyMax = st->ly;
    if (st->rx < p->rxMin) p->rxMin = st->rx;
    if (st->rx > p->rxMax) p->rxMax = st->rx;
    if (st->ry < p->ryMin) p->ryMin = st->ry;
    if (st->ry > p->ryMax) p->ryMax = st->ry;
}

static void drawButton(DMAChain *chain, const TextureInfo *font,
                       int x, int y, int w, int h, const char *label,
                       bool pressed) {
    ptBevelButton(chain, x, y, w, h, pressed, false);
    if (label && label[0]) {
        int tw = pmMeasureString(label);
        int tx = x + (w - tw) / 2;
        int ty = y + (h - 12) / 2;
        if (tx < x + 1) tx = x + 1;
        if (ty < y) ty = y;
        ptText(chain, font, tx, ty, label, x + w - 1, pressed);
    }
}

static void drawAnalogBox(DMAChain *chain, int bx, int by,
                          uint8_t ax, uint8_t ay, bool analog) {
    if (ptIsSlim()) {
        ptSolid(chain, bx, by, 42, 42, (Pu20Rgb){ 152, 154, 148 });
        ptSolid(chain, bx, by, 42, 2, (Pu20Rgb){ 80, 82, 78 });
        ptSolid(chain, bx, by, 2, 42, (Pu20Rgb){ 80, 82, 78 });
        ptSolid(chain, bx, by + 40, 42, 2, (Pu20Rgb){ 228, 230, 224 });
        ptSolid(chain, bx + 40, by, 2, 42, (Pu20Rgb){ 228, 230, 224 });
    } else {
        Pu20Rect r = { bx, by, 42, 42 };
        pu20DrawPanel(chain, r, PU20_PANEL_INSET, 2);
    }

    Pu20Rgb crossCol = ptIsSlim() ? (Pu20Rgb){ 92, 94, 90 } : (Pu20Rgb){ 92, 108, 200 };
    Pu20Rgb deadCol  = ptIsSlim() ? (Pu20Rgb){ 116, 118, 112 } : (Pu20Rgb){ 56, 68, 128 };
    ptSolid(chain, bx + 20, by + 4, 1, 34, crossCol);
    ptSolid(chain, bx + 4, by + 20, 34, 1, crossCol);
    ptSolid(chain, bx + 16, by + 16, 10, 10, deadCol);

    int px = bx + 21 + ((int)ax - 128) * 42 / 256;
    int py = by + 21 + ((int)ay - 128) * 42 / 256;
    if (px < bx + 2) px = bx + 2;
    if (px > bx + 39) px = bx + 39;
    if (py < by + 2) py = by + 2;
    if (py > by + 39) py = by + 39;

    int dx = (int)ax - 128;
    int dy = (int)ay - 128;
    bool outside = (dx > 16 || dx < -16 || dy > 16 || dy < -16);
    Pu20Rgb dot = (!analog) ? deadCol
                : outside ? (ptIsSlim() ? (Pu20Rgb){ 28, 168, 84 } : (Pu20Rgb){ 70, 235, 110 })
                          : kWhite;
    ptSolid(chain, px - 1, py - 1, 3, 3, dot);
}

typedef struct {
    const char *title;
    const char *disconnected;
    const char *noPad;
    const char *mouseL;
    const char *mouseR;
    const char *leftStick;
    const char *rightStick;
    const char *analog;
    const char *analogShort;
    const char *portFmt;
    const char *smallLbl;
    const char *smallShort;
    const char *largeLbl;
    const char *largeShort;
    const char *freeFmt;
    const char *reset;
    const char *activateFmt;
    const char *backFmt;
    const char *motorsAct;
    const char *motorsShort;
    const char *holdExit;
} PadTestStrings;

static const PadTestStrings s_ptUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        "CONTROLES", "Desconectado", "Sem controle", "Esq", "Dir",
        "Esquerdo", "Direito", "Anal\xf3""gico", "Anal\xf3""g", "Porta %d",
        "Pequeno", "Peq", "Grande", "Gde",
        "Livre | Porta %d | Pequeno:%s  Grande:%u",
        "Zerar", "%c Ativar", "%c Voltar",
        "\x8d+\x8e Motores/A\xe7\xf5""es", "\x8d+\x8e Motores", "Segure \x8c+\x96 Sair"
    },
    /* 1: EN */
    {
        "CONTROLS", "Disconnected", "No controller", "L", "R",
        "Left", "Right", "Analog", "Analog", "Port %d",
        "Small", "Sml", "Large", "Lrg",
        "Free | Port %d | Small:%s  Large:%u",
        "Reset", "%c Toggle", "%c Back",
        "\x8d+\x8e Motors/Actions", "\x8d+\x8e Motors", "Hold \x8c+\x96 Exit"
    },
    /* 2: DE */
    {
        "CONTROLLER", "Getrennt", "Kein Controller", "L", "R",
        "Links", "Rechts", "Analog", "Analog", "Port %d",
        "Klein", "Kln", "Gro\xdf""", "Gr.",
        "Frei | Port %d | Klein:%s  Gro\xdf"":%u",
        "Reset", "%c Aktiv.", "%c Zur\xfc""ck",
        "\x8d+\x8e Motoren/Aktion", "\x8d+\x8e Motoren", "Halte \x8c+\x96 Ende"
    },
    /* 3: ES */
    {
        "MANDOS", "Desconectado", "Sin mando", "Izq", "Der",
        "Izquierdo", "Derecho", "Anal\xf3""gico", "Anal\xf3""g", "Puerto %d",
        "Peque\xf1""o", "Peq", "Grande", "Gde",
        "Libre | Puerto %d | Peq:%s  Gde:%u",
        "Cero", "%c Activar", "%c Volver",
        "\x8d+\x8e Motores/Acci\xf3""n", "\x8d+\x8e Motores", "Mant\xe9""n \x8c+\x96 Salir"
    },
    /* 4: FR */
    {
        "MANETTES", "D\xe9""connect\xe9""", "Sans manette", "G", "D",
        "Gauche", "Droite", "Analog.", "Analog", "Port %d",
        "Petit", "Pet", "Grand", "Grd",
        "Libre | Port %d | Petit:%s  Grand:%u",
        "RAZ", "%c Activer", "%c Retour",
        "\x8d+\x8e Moteurs/Action", "\x8d+\x8e Moteurs", "Maint. \x8c+\x96 Quitter"
    },
    /* 5: IT */
    {
        "CONTROLLER", "Scollegato", "Nessun pad", "Sin", "Des",
        "Sinistro", "Destro", "Analogico", "Analog", "Porta %d",
        "Piccolo", "Pic", "Grande", "Grd",
        "Libero | Porta %d | Pic:%s  Grd:%u",
        "Reset", "%c Attiva", "%c Indietro",
        "\x8d+\x8e Motori/Azioni", "\x8d+\x8e Motori", "Tieni \x8c+\x96 Esci"
    },
    /* 6: NL */
    {
        "BEDIENING", "Losgekoppeld", "Geen controller", "L", "R",
        "Links", "Rechts", "Analoog", "Analoog", "Poort %d",
        "Klein", "Kl.", "Groot", "Gr.",
        "Vrij | Poort %d | Klein:%s  Groot:%u",
        "Reset", "%c Wissel", "%c Terug",
        "\x8d+\x8e Motoren/acties", "\x8d+\x8e Motoren", "Houd \x8c+\x96 vast: uit"
    }
};

static const PadTestStrings *ptLang(void) {
    return &s_ptUi[pmLangIndex6()];
}

static void drawMouse(DMAChain *chain, const TextureInfo *font,
                      const PadRawState *st) {
    ptPanel(chain, 106, 36, 108, 60, false);
    bool lb = (st->buttons & BUTTON_MASK_X) != 0;
    bool rb = (st->buttons & BUTTON_MASK_CIRCLE) != 0;
    drawButton(chain, font, 112, 41, 44, 16, ptLang()->mouseL, lb);
    drawButton(chain, font, 164, 41, 44, 16, ptLang()->mouseR, rb);
    char buf[40];
    snprintf(buf, sizeof(buf), "dX:%d  dY:%d", (int)st->mouseDx, (int)st->mouseDy);
    ptText(chain, font, 114, 72, buf, 210, false);
}

static void drawSelectStartButton(DMAChain *chain, const TextureInfo *font,
                                  int x, int y, int w, int h,
                                  const char *label, bool isStart, bool pressed) {
    Pu20Rgb iconCol = pressed ? (Pu20Rgb){ 16, 44, 22 }
                    : ptIsSlim() ? (Pu20Rgb){ 32, 34, 32 } : kWhite;
    ptBevelButton(chain, x, y, w, h, pressed, false);

    if (!isStart) {
        /* Retangulo do Select */
        ptSolid(chain, x + 5, y + 5, 7, 5, iconCol);
    } else {
        /* Triangulo apontando para a direita (Start) */
        for (int i = 0; i < 5; i++) {
            int ch = 9 - 2 * i;
            ptSolid(chain, x + 5 + i, y + 3 + i, 1, ch, iconCol);
        }
    }

    int ty = y + (h - 12) / 2;
    if (ty < y) ty = y;
    ptText(chain, font, x + 15, ty, label, x + w - 2, pressed);
}

static void drawControllerDiagram(DMAChain *chain, const TextureInfo *font,
                                  const PadRawState *st) {
    uint16_t b = st->buttons;
    bool analog = isAnalogDev(st->devType);

    /* Ombros */
    drawButton(chain, font, 34, 30, 36, 12, "L2", (b & BUTTON_MASK_L2) != 0);
    drawButton(chain, font, 34, 44, 36, 12, "L1", (b & BUTTON_MASK_L1) != 0);
    drawButton(chain, font, 250, 30, 36, 12, "R2", (b & BUTTON_MASK_R2) != 0);
    drawButton(chain, font, 250, 44, 36, 12, "R1", (b & BUTTON_MASK_R1) != 0);

    /* D-Pad em cruz (mesma altura e tamanho dos face buttons, 6 px abaixo de L1) */
    drawButton(chain, font, 61, 62, 13, 13, "", (b & BUTTON_MASK_UP) != 0);
    drawButton(chain, font, 48, 75, 13, 13, "", (b & BUTTON_MASK_LEFT) != 0);
    drawButton(chain, font, 74, 75, 13, 13, "", (b & BUTTON_MASK_RIGHT) != 0);
    drawButton(chain, font, 61, 88, 13, 13, "", (b & BUTTON_MASK_DOWN) != 0);

    /* Centro: LED de modo, Select/Start com simbolos e L3/R3 */
    if (analog) {
        ptSolid(chain, 122, 38, 76, 14, (Pu20Rgb){ 216, 48, 56 });
        ptSolid(chain, 122, 38, 76, 1, (Pu20Rgb){ 255, 150, 156 });
        ptSolid(chain, 122, 51, 76, 1, (Pu20Rgb){ 110, 16, 22 });
    } else {
        ptBevelButton(chain, 122, 38, 76, 14, false, false);
    }
    const char *modeLbl = analog ? ptLang()->analog : (pmLangCurrent() == PM_LANG_NL ? "Digitaal" : "Digital");
    int mw = pmMeasureString(modeLbl);
    ptText(chain, font, 122 + (76 - mw) / 2, 39, modeLbl, 196, analog);

    drawSelectStartButton(chain, font, 102, 58, 56, 15, "Select", false, (b & BUTTON_MASK_SELECT) != 0);
    drawSelectStartButton(chain, font, 162, 58, 56, 15, "Start",  true,  (b & BUTTON_MASK_START) != 0);

    drawButton(chain, font, 116, 79, 36, 14, "L3", (b & BUTTON_MASK_L3) != 0);
    drawButton(chain, font, 168, 79, 36, 14, "R3", (b & BUTTON_MASK_R3) != 0);

    /* Face buttons em losango (mesma altura e tamanho do D-Pad, 6 px abaixo de R1) */
    drawButton(chain, font, 244, 62, 13, 13, "\x95", (b & BUTTON_MASK_TRIANGLE) != 0);
    drawButton(chain, font, 231, 75, 13, 13, "\x90", (b & BUTTON_MASK_SQUARE) != 0);
    drawButton(chain, font, 257, 75, 13, 13, "\x94", (b & BUTTON_MASK_CIRCLE) != 0);
    drawButton(chain, font, 244, 88, 13, 13, "\x91", (b & BUTTON_MASK_X) != 0);
}

static const char *devTypeLabel(uint8_t devType, uint8_t idByte, char *buf, size_t sz) {
    switch (devType) {
        case 0x1: return (pmLangCurrent() == PM_LANG_NL ? "Muis 0x12" : "Mouse 0x12");
        case 0x2: return "NeGcon 0x23";
        case 0x4: return (pmLangCurrent() == PM_LANG_NL ? "Digitaal 0x41" : "Digital 0x41");
        case 0x5: return "DualAnalog 0x53";
        case 0x7: return "DualShock 0x73";
        default:
            snprintf(buf, sz, "ID 0x%02X", (unsigned)idByte);
            return buf;
    }
}

static void drawHeader(DMAChain *chain, const TextureInfo *font,
                       const PadRawState *st, bool connected) {
    const PadTestStrings *ui = ptLang();
    ptTitleBox(chain, 8, 4, 84, 20);
    ptText(chain, font, 8 + (84 - pmMeasureString(ui->title)) / 2, 7, ui->title, 90, false);

    ptBevelButton(chain, 96, 5, 26, 18, false, s_activePort == 0);
    ptText(chain, font, 102, 7, "P1", 120, s_activePort == 0);
    ptBevelButton(chain, 125, 5, 26, 18, false, s_activePort == 1);
    ptText(chain, font, 131, 7, "P2", 149, s_activePort == 1);

    ptPanel(chain, 155, 4, 157, 20, false);
    char buf[24];
    const char *lbl = connected ? devTypeLabel(st->devType, st->idByte, buf, sizeof(buf))
                                : ui->disconnected;
    ptText(chain, font, 162, 7, lbl, 308, false);
}

static void drawBody(DMAChain *chain, const TextureInfo *font,
                     const PadRawState *st, bool connected) {
    const PadTestStrings *ui = ptLang();
    ptPanel(chain, 8, 26, 304, 140, false);

    if (connected && st->devType == 0x1) {
        drawMouse(chain, font, st);
    } else if (connected) {
        drawControllerDiagram(chain, font, st);
    } else {
        const char *msg = ui->noPad;
        int mw = pmMeasureString(msg);
        ptText(chain, font, 160 - mw / 2, 60, msg, 304, false);
    }

    ptSolid(chain, 14, 104, 292, 1,
            ptIsSlim() ? (Pu20Rgb){ 100, 102, 98 } : (Pu20Rgb){ 96, 112, 210 });

    bool analog = connected && isAnalogDev(st->devType);
    uint8_t lx = analog ? st->lx : 128;
    uint8_t ly = analog ? st->ly : 128;
    uint8_t rx = analog ? st->rx : 128;
    uint8_t ry = analog ? st->ry : 128;

    ptText(chain, font, 18, 106, ui->leftStick, 110, false);
    ptText(chain, font, 172, 106, ui->rightStick, 264, false);

    drawAnalogBox(chain, 18, 120, lx, ly, analog);
    drawAnalogBox(chain, 172, 120, rx, ry, analog);

    char buf[40];
    PadPeaks *p = &s_peaks[s_activePort];

    snprintf(buf, sizeof(buf), "X:%3u Y:%3u", (unsigned)lx, (unsigned)ly);
    ptText(chain, font, 66, 118, buf, 166, false);
    snprintf(buf, sizeof(buf), "Min:%3u / %3u", (unsigned)p->lxMin, (unsigned)p->lyMin);
    ptText(chain, font, 66, 130, buf, 166, false);
    snprintf(buf, sizeof(buf), "Max:%3u / %3u", (unsigned)p->lxMax, (unsigned)p->lyMax);
    ptText(chain, font, 66, 142, buf, 166, false);
    snprintf(buf, sizeof(buf), "Drift:%+d/%+d", (int)lx - 128, (int)ly - 128);
    ptText(chain, font, 66, 154, buf, 166, false);

    snprintf(buf, sizeof(buf), "X:%3u Y:%3u", (unsigned)rx, (unsigned)ry);
    ptText(chain, font, 220, 118, buf, 308, false);
    snprintf(buf, sizeof(buf), "Min:%3u / %3u", (unsigned)p->rxMin, (unsigned)p->ryMin);
    ptText(chain, font, 220, 130, buf, 308, false);
    snprintf(buf, sizeof(buf), "Max:%3u / %3u", (unsigned)p->rxMax, (unsigned)p->ryMax);
    ptText(chain, font, 220, 142, buf, 308, false);
    snprintf(buf, sizeof(buf), "Drift:%+d/%+d", (int)rx - 128, (int)ry - 128);
    ptText(chain, font, 220, 154, buf, 308, false);
}

static void drawActionPanel(DMAChain *chain, const TextureInfo *font,
                            bool connected) {
    const char *motorState = pmLangCurrent() == PM_LANG_NL
        ? (s_motorSmall[s_activePort] ? "AAN" : "UIT")
        : (s_motorSmall[s_activePort] ? "ON" : "OFF");
    const PadTestStrings *ui = ptLang();
    ptPanel(chain, 8, 168, 304, 30, s_panelFocus);

    if (!s_panelFocus) {
        char buf[80];
        snprintf(buf, sizeof(buf), ui->freeFmt,
                 s_activePort + 1,
                 motorState,
                 (unsigned)s_motorLarge[s_activePort]);
        int tw = pmMeasureString(buf);
        int tx = 8 + (304 - tw) / 2;
        if (tx < 12) tx = 12;
        ptText(chain, font, tx, 177, buf, 308, false);
        return;
    }

    char items[5][20];
    bool analog = connected && isAnalogDev(s_cur.devType);
    snprintf(items[0], sizeof(items[0]), ui->portFmt, s_activePort + 1);
    snprintf(items[1], sizeof(items[1]), "%s", analog ? ui->analog : (pmLangCurrent() == PM_LANG_NL ? "Digitaal" : "Digital"));
    snprintf(items[2], sizeof(items[2]), "%s:%s", ui->smallLbl, motorState);
    snprintf(items[3], sizeof(items[3]), "%s:%u", ui->largeLbl, (unsigned)s_motorLarge[s_activePort]);
    snprintf(items[4], sizeof(items[4]), "%s", ui->reset);

    int widths[5];
    int totalW = 0;
    for (int i = 0; i < 5; i++) {
        widths[i] = pmMeasureString(items[i]) + 4;
        totalW += widths[i];
    }
    int gap = 2;
    if (totalW + 8 > 300) {
        snprintf(items[0], sizeof(items[0]), "P%d", s_activePort + 1);
        snprintf(items[1], sizeof(items[1]), "%s", analog ? ui->analogShort : (pmLangCurrent() == PM_LANG_NL ? "Digitaal" : "Digital"));
        snprintf(items[2], sizeof(items[2]), "%s:%s", ui->smallShort, motorState);
        snprintf(items[3], sizeof(items[3]), "%s:%u", ui->largeShort, (unsigned)s_motorLarge[s_activePort]);
        totalW = 0;
        for (int i = 0; i < 5; i++) {
            widths[i] = pmMeasureString(items[i]) + 6;
            totalW += widths[i];
        }
    }
    int rem = 298 - totalW;
    if (rem > 4) {
        gap = rem / 4;
        if (gap > 8) gap = 8;
    }
    if (gap < 3) gap = 3;
    int packW = totalW + gap * 4;
    int x = 8 + (304 - packW) / 2;
    if (x < 10) x = 10;

    int selX = x;
    int selW = widths[0];
    for (int i = 0; i < 5; i++) {
        int w = widths[i];
        bool sel = (i == s_actionIdx);
        if (sel) {
            selX = x;
            selW = w;
        }
        ptBevelButton(chain, x, 175, w, 16, false, sel);
        int tw = pmMeasureString(items[i]);
        int tx = x + (w - tw) / 2;
        if (tx < x + 1) tx = x + 1;
        ptText(chain, font, tx, 177, items[i], x + w - 1, sel);
        x += w + gap;
    }
    {
        int ax = selX + selW - 8;
        if (ax > 302) ax = 302;
        pu20DrawArrow(chain, ax, 188, s_ptFrame);
    }
}

static void drawFooter(DMAChain *chain, const TextureInfo *font,
                       const PadRawState *st, bool connected) {
    char buf[80];
    int n = 0;
    int len = (int)st->respLen;
    (void)connected;
    if (len > 8) len = 8;
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "RAW:");
    for (int i = 0; i < len && n < (int)sizeof(buf) - 12; i++) {
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, " %02X", (unsigned)st->raw[i]);
    }
    if (len == 0) {
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, " --");
    }
    snprintf(buf + n, sizeof(buf) - (size_t)n, "  OK:%d  V:%s",
             s_lastOkRate, s_rumbleOk[s_activePort] ? "OK" : "--");
    ptText(chain, font, 10, 200, buf, 310, false);

    if (s_exitHoldFrames > 0) {
        ptSolid(chain, 8, 215, 304, 10,
                ptIsSlim() ? (Pu20Rgb){ 136, 138, 132 } : (Pu20Rgb){ 14, 18, 44 });
        int fillW = (304 - 4) * s_exitHoldFrames / PT_EXIT_FRAMES;
        if (fillW > 0) {
            ptSolid(chain, 10, 217, fillW, 6, kWarnBg);
        }
    } else if (s_panelFocus) {
        const PadTestStrings *ui = ptLang();
        char actBuf[24];
        char backBuf[24];
        snprintf(actBuf, sizeof(actBuf), ui->activateFmt, (char)g_cfg.openGlyph);
        snprintf(backBuf, sizeof(backBuf), ui->backFmt, (char)g_cfg.backGlyph);
        const char *items[3] = { "\x88 \x89 Item", actBuf, backBuf };
        int widths[3];
        int totalW = 0;
        for (int i = 0; i < 3; i++) {
            widths[i] = pmMeasureString(items[i]);
            totalW += widths[i];
        }
        int span = (320 - 12) - totalW;
        int gap = (span > 0) ? (span / 2) : 2;
        int curX = 6;
        for (int i = 0; i < 3; i++) {
            pmPrintString(chain, font, curX, 215, items[i], 318);
            curX += widths[i] + gap;
        }
    } else {
        const PadTestStrings *ui = ptLang();
        const char *left = ui->motorsAct;
        const char *right = ui->holdExit;
        int wL = pmMeasureString(left);
        int wR = pmMeasureString(right);
        if (wL + wR > 304) {
            left = ui->motorsShort;
            wL = pmMeasureString(left);
        }
        int span = (320 - 12) - (wL + wR);
        int gap = (span > 0) ? span : 2;
        pmPrintString(chain, font, 6, 215, left, 318);
        pmPrintString(chain, font, 6 + wL + gap, 215, right, 318);
    }
}

void pmPadTestEnter(void) {
    s_activePort = 0;
    s_panelFocus = false;
    s_actionIdx = 0;
    s_motorSmall[0] = s_motorSmall[1] = 0;
    s_motorLarge[0] = s_motorLarge[1] = 0;
    s_motorKillFrames = 0;
    s_rearmRumbleFrames[0] = s_rearmRumbleFrames[1] = 0;
    s_rumbleTried[0] = s_rumbleTried[1] = false;
    s_rumbleOk[0] = s_rumbleOk[1] = false;
    s_prevButtons = 0xFFFFu;
    s_prevOtherBtns = 0xFFFFu;
    s_okCount = 0;
    s_frameInWin = 0;
    s_lastOkRate = 0;
    s_exitHoldFrames = 0;
    resetPeaks(0);
    resetPeaks(1);
    memset(&s_cur, 0, sizeof(s_cur));
    s_curValid = false;
    s_missCount = 0;
    s_ptFrame = 0;
    s_wakeLatch = false;
    s_hadActivity = false;
}

void pmPadTestLeave(void) {
    padStopMotors(0);
    padStopMotors(1);
}

bool pmPadTestHasActivity(void) {
    return s_hadActivity ||
           s_motorSmall[0] || s_motorSmall[1] ||
           s_motorLarge[0] || s_motorLarge[1];
}

bool pmPadTestPollAnyWake(void) {
    PadRawState st;
    memset(&st, 0, sizeof(st));
    if (padPollRaw(0, 0, 0, &st) && st.connected && st.buttons != 0) {
        return true;
    }
    delayMicroseconds(200);
    memset(&st, 0, sizeof(st));
    if (padPollRaw(1, 0, 0, &st) && st.connected && st.buttons != 0) {
        return true;
    }
    return false;
}

void pmPadTestOnScreensaverWake(void) {
    s_wakeLatch = true;
    s_prevButtons = 0xFFFFu;
    s_prevOtherBtns = 0xFFFFu;
    s_exitHoldFrames = 0;
    s_hadActivity = true;
}

static void switchPort(int newPort, void (*sfxSlide)(void)) {
    if (newPort == s_activePort) return;
    int old = s_activePort;
    padStopMotors(old);
    s_motorSmall[old] = 0;
    s_motorLarge[old] = 0;
    s_motorKillFrames = 0;
    s_rearmRumbleFrames[old] = 0;
    s_rearmRumbleFrames[newPort] = 0;
    s_activePort = newPort;
    resetPeaks(newPort);
    s_prevButtons = 0xFFFFu;
    s_prevOtherBtns = 0xFFFFu;
    s_curValid = false;
    s_missCount = 0;
    if (sfxSlide) sfxSlide();
}

static void cycleLarge(uint8_t *v, int dir) {
    static const uint8_t steps[] = {0, 64, 96, 128, 160, 192, 224, 255};
    const int n = (int)(sizeof(steps) / sizeof(steps[0]));
    int idx = 0;
    for (int i = 0; i < n; i++) {
        if (steps[i] == *v) { idx = i; break; }
    }
    idx += dir;
    if (idx < 0) idx = n - 1;
    if (idx >= n) idx = 0;
    *v = steps[idx];
}

bool pmPadTestDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                            void (*sfxClick)(void), void (*sfxSlide)(void)) {
    uint8_t sendSmall = s_motorSmall[s_activePort];
    uint8_t sendLarge = s_motorLarge[s_activePort];
    if (s_rearmRumbleFrames[s_activePort] > 0) {
        sendSmall = 0;
        sendLarge = 0;
    } else if (s_motorKillFrames > 0) {
        s_motorKillFrames--;
        sendLarge = 0;
    }

    PadRawState st;
    memset(&st, 0, sizeof(st));
    bool ok = padPollRaw(s_activePort, sendSmall,
                         sendLarge, &st);

    s_frameInWin++;
    if (ok) s_okCount++;
    if (s_frameInWin >= PT_WIN_FRAMES) {
        s_lastOkRate = s_okCount;
        s_okCount = 0;
        s_frameInWin = 0;
    }

    if (ok && st.connected) {
        bool modeChanged = s_curValid && (st.devType != s_cur.devType);
        s_missCount = 0;
        s_cur = st;
        s_curValid = true;
        if (modeChanged) {
            s_rumbleTried[s_activePort] = false;
            s_rumbleOk[s_activePort] = false;
            if ((st.devType == 0x4 || st.devType == 0x7) &&
                (s_motorSmall[s_activePort] || s_motorLarge[s_activePort])) {
                s_rearmRumbleFrames[s_activePort] = 3;
            } else {
                s_rearmRumbleFrames[s_activePort] = 0;
            }
        }
        if (isAnalogDev(st.devType)) {
            updatePeaks(s_activePort, &st);
        }
        if (s_rearmRumbleFrames[s_activePort] > 0) {
            s_rearmRumbleFrames[s_activePort]--;
            if (s_rearmRumbleFrames[s_activePort] == 0 &&
                (s_cur.devType == 0x4 || s_cur.devType == 0x7) &&
                (s_motorSmall[s_activePort] || s_motorLarge[s_activePort]) &&
                !s_rumbleOk[s_activePort]) {
                s_rumbleTried[s_activePort] = true;
                s_rumbleOk[s_activePort] = padEnableRumble(s_activePort);
            }
        }
    } else if (s_curValid && s_missCount < PT_MISS_LIMIT) {
        /* Debounce transient SIO0 misses on original Sony controllers */
        s_missCount++;
    } else {
        s_cur = st;
        s_curValid = false;
        s_rumbleTried[s_activePort] = false;
        s_rumbleOk[s_activePort] = false;
        s_motorSmall[s_activePort] = 0;
        s_motorLarge[s_activePort] = 0;
    }

    uint16_t cur = s_curValid ? s_cur.buttons : 0;
    uint16_t prev = s_prevButtons;
    uint16_t pressed = (uint16_t)(cur & ~prev);
    bool switched = false;
    uint16_t oCur = 0;

    /* Se a porta ativa estiver vazia, permite voltar usando a outra porta. */
    uint16_t exitBtns = cur;
    if (!s_curValid) {
        PadRawState other;
        int otherPort = (s_activePort == 0) ? 1 : 0;
        delayMicroseconds(250);
        if (padPollRaw(otherPort, 0, 0, &other) && other.connected) {
            oCur = other.buttons;
            uint16_t oPressed = (uint16_t)(oCur & ~s_prevOtherBtns);
            s_prevOtherBtns = oCur;
            exitBtns = oCur;
            if (!s_wakeLatch && (oPressed & (BUTTON_MASK_L1 | BUTTON_MASK_R1 | g_cfg.openMask))) {
                switchPort(otherPort, sfxSlide);
                switched = true;
            }
        } else {
            s_prevOtherBtns = 0;
        }
    }

    bool analogMoved = false;
    if (s_curValid && isAnalogDev(s_cur.devType)) {
        analogMoved = (ptAbsDiff((int)s_cur.lx, 128) > 20) ||
                      (ptAbsDiff((int)s_cur.ly, 128) > 20) ||
                      (ptAbsDiff((int)s_cur.rx, 128) > 20) ||
                      (ptAbsDiff((int)s_cur.ry, 128) > 20);
    }
    s_hadActivity = (cur != 0) || analogMoved || (oCur != 0) ||
                    s_motorSmall[0] || s_motorSmall[1] ||
                    s_motorLarge[0] || s_motorLarge[1];

    if (s_wakeLatch) {
        s_exitHoldFrames = 0;
        if (cur == 0 && oCur == 0) {
            s_wakeLatch = false;
            s_prevButtons = 0;
            s_prevOtherBtns = 0;
        }
        s_ptFrame++;
        ptBackground(chain);
        drawHeader(chain, font, &s_cur, s_curValid);
        drawBody(chain, font, &s_cur, s_curValid);
        drawActionPanel(chain, font, s_curValid);
        drawFooter(chain, font, &s_cur, s_curValid);
        if (g_cfg.snow == PM_SEASON_CHRISTMAS && ptIsSlim()) {
            pmDrawSeasonalBg(chain, s_ptFrame);
        }
        return true;
    }

    /* Saida: SELECT+START segurado por ~0.75s (45 frames) */
    uint16_t exitMask = (uint16_t)(BUTTON_MASK_SELECT | BUTTON_MASK_START);
    if ((exitBtns & exitMask) == exitMask) {
        s_exitHoldFrames++;
    } else {
        s_exitHoldFrames = 0;
    }

    if (!switched) {
        uint16_t panelMask = (uint16_t)(BUTTON_MASK_L1 | BUTTON_MASK_R1);
        bool panelCombo = ((cur & panelMask) == panelMask);
        bool panelComboPrev = ((prev & panelMask) == panelMask);
        if (s_curValid && panelCombo && !panelComboPrev && (cur & exitMask) != exitMask) {
            s_panelFocus = !s_panelFocus;
            s_actionIdx = 0;
            if (sfxClick) sfxClick();
        } else if (s_panelFocus) {
            if (pressed & BUTTON_MASK_LEFT) {
                if (s_actionIdx > 0) s_actionIdx--;
                if (sfxClick) sfxClick();
            }
            if (pressed & BUTTON_MASK_RIGHT) {
                if (s_actionIdx < 4) s_actionIdx++;
                if (sfxClick) sfxClick();
            }

            bool activate = (pressed & g_cfg.openMask) != 0;
            bool up = (pressed & BUTTON_MASK_UP) != 0;
            bool down = (pressed & BUTTON_MASK_DOWN) != 0;

            if (activate || up || down) {
                int dir = (down && !up && !activate) ? -1 : 1;
                switch (s_actionIdx) {
                    case 0:
                        switchPort((s_activePort == 0) ? 1 : 0, sfxSlide);
                        switched = true;
                        break;
                    case 1: {
                        bool analog = isAnalogDev(s_cur.devType);
                        (void)padSetAnalogMode(s_activePort, !analog, false);
                        s_rumbleTried[s_activePort] = false;
                        s_rumbleOk[s_activePort] = false;
                        s_missCount = 0;
                        if (s_motorSmall[s_activePort] || s_motorLarge[s_activePort]) {
                            s_rearmRumbleFrames[s_activePort] = 3;
                        } else {
                            s_rearmRumbleFrames[s_activePort] = 0;
                        }
                        if (sfxClick) sfxClick();
                        break;
                    }
                    case 2:
                        if (s_curValid) {
                            if ((s_cur.devType == 0x4 || s_cur.devType == 0x7) && !s_rumbleOk[s_activePort]) {
                                s_rumbleTried[s_activePort] = true;
                                s_rumbleOk[s_activePort] = padEnableRumble(s_activePort);
                            }
                            s_motorSmall[s_activePort] = s_motorSmall[s_activePort] ? 0 : 1;
                            if (sfxClick) sfxClick();
                        }
                        break;
                    case 3:
                        if (s_curValid) {
                            if ((s_cur.devType == 0x4 || s_cur.devType == 0x7) && !s_rumbleOk[s_activePort]) {
                                s_rumbleTried[s_activePort] = true;
                                s_rumbleOk[s_activePort] = padEnableRumble(s_activePort);
                            }
                            cycleLarge(&s_motorLarge[s_activePort], dir);
                            if (s_motorLarge[s_activePort] > 0) {
                                s_motorKillFrames = 2;
                            } else {
                                s_motorKillFrames = 0;
                            }
                            if (sfxClick) sfxClick();
                        }
                        break;
                    case 4:
                        resetPeaks(s_activePort);
                        if (sfxClick) sfxClick();
                        break;
                    default:
                        break;
                }
            }

            if (!switched && (pressed & g_cfg.backMask)) {
                s_panelFocus = false;
                if (sfxSlide) sfxSlide();
            }
        }
    }

    s_ptFrame++;
    ptBackground(chain);
    drawHeader(chain, font, &s_cur, s_curValid);
    drawBody(chain, font, &s_cur, s_curValid);
    drawActionPanel(chain, font, s_curValid);
    drawFooter(chain, font, &s_cur, s_curValid);
    if (g_cfg.snow == PM_SEASON_CHRISTMAS && ptIsSlim()) {
        pmDrawSeasonalBg(chain, s_ptFrame);
    }

    if (!switched) {
        s_prevButtons = cur;
    }

    return (s_exitHoldFrames < PT_EXIT_FRAMES);
}
