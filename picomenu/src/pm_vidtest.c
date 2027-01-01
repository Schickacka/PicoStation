#include "pm_vidtest.h"

#include <stdio.h>
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_ui.h"
#include "controller.h"
#include "ps1/gpucmd.h"
#include "ps1/registers.h"

/* VRAM scratch livre para os 4 tiles 16x16 15bpp de checkerboard
 * (regiao 768..831 x 64..79, fora de s_fontSmall em 896,256 e dos icones MC em y=0..51). */
#define VT_TILE_VRAM_X1 768
#define VT_TILE_VRAM_Y  64

#define VT_PAT_COUNT     6
#define VT_HUD_AUTO_FR 180u

#define VT_FLAG_SCROLL_PAUSED (1u << 0)
#define VT_FLAG_SCROLL_HORIZ  (1u << 1)
#define VT_FLAG_OBJ_MANUAL    (1u << 2)
#define VT_FLAG_GRID_GRAY     (1u << 3)
#define VT_FLAG_ALT60         (1u << 4)

/* ===== Estado (.bss minimo: < 40 bytes) ===== */
static uint8_t  s_active;
static uint8_t  s_palRangePending;
static uint8_t  s_palRangeActive;
static uint8_t  s_cursor;
static uint8_t  s_pattern;
static uint8_t  s_sub;
static uint8_t  s_hudMode;    /* 0=auto, 1=fixo, 2=oculto */
static uint16_t s_hudTimer;
static uint8_t  s_ovT, s_ovB, s_ovL, s_ovR;
static uint8_t  s_ovEdge;     /* 0=Topo, 1=Base, 2=Esq, 3=Dir */
static uint8_t  s_ovHold;     /* contador de auto-repeat no Overscan */
static uint8_t  s_convColor;  /* 0..6: W, C, Y, M, R, G, B */
static uint8_t  s_colorIdx;
static uint8_t  s_scrollV;
static uint8_t  s_flags;
static int16_t  s_scrollPos;
static int16_t  s_objX, s_objY;
static int8_t   s_objDx, s_objDy;
static uint32_t s_frame;

static inline RgbColor vtRgb(uint8_t r, uint8_t g, uint8_t b) {
    RgbColor c = { r, g, b };
    return c;
}

static inline bool vtIsPal(void) {
    return (GPU_GP1 & GP1_STAT_FB_MODE_BITMASK) == GP1_STAT_FB_MODE_PAL;
}

static inline int vtScreenH(void) {
    return vtIsPal() ? 256 : 240;
}

static inline const char *vtHzStr(void) {
    return vtIsPal() ? "50Hz" : "60Hz";
}

typedef struct {
    const char *patName[6];
    const char *patDesc[6];
    const char *patDesc4Pal;
    const char *gridSub0;
    const char *barsSub2;
    const char *graySub1;
    const char *sharpSub2;
    const char *sharpSub3;
    const char *sharpSub4;
    const char *motionSub1;
    const char *motionSub2;
    const char *solid[6];
    const char *conv[7];
    const char *ovEdge[4];
    const char *ovHintFmt;
    const char *stGray;
    const char *stBlack;
    const char *stStatic;
    const char *stPause;
    const char *hudGrid;
    const char *hudOverscan;
    const char *hudSubMode;
    const char *hudToggleHz;
    const char *hudConvColor;
    const char *hudMotion;
    const char *hudScroll;
    const char *hudNextColor;
    const char *hudGlobalFmt;
} VidTestStrings;

static const VidTestStrings s_vtUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        { "Grade e Overscan", "Barras de Cor", "Escala de Cinza e PLUGE",
          "Nitidez e Checkerboard", "Drop Shadow e Movimento", "Cores S\xf3""lidas" },
        { "Geometria, borda segura e corte da TV", "SMPTE 75%, EBU 75% e barras 100%",
          "Brilho (PLUGE) e 32 degraus RGB555", "Checker 1x1/2x2, listras e converg\xea""ncia",
          "Sombra 60Hz, sprite listrado e scroll", "Uniformidade de cor e pixels mortos" },
        "Sombra 50Hz, sprite listrado e scroll",
        "Grade 16x16", "100% + Cinza", "Rampa 32 degraus",
        "Listras H 1px", "Listras V 1px", "Converg\xea""ncia / Foco",
        "Sprite Listrado", "Scroll Grade",
        { "Branco", "Vermelho", "Verde", "Azul", "Preto", "Cinza 50%" },
        { "Branco", "Ciano", "Amarelo", "Magenta", "Vermelho", "Verde", "Azul" },
        { "Topo", "Base", "Esq.", "Dir." },
        "\x88 \x89 +/-   %c Zerar",
        "Cinza", "Preto", "Fixo", " Pausa",
        "%c Fundo (Preto/Cinza)",
        "\x84 \x85 Borda  \x88 \x89 +/-  %c Zerar",
        "\x90/%c Trocar sub-modo",
        "%c Alternar %s / Fixo",
        "%c Trocar cor (W/C/Y/M/R/G/B)",
        "D-Pad Mover  %c Auto/Manual",
        "\x84 \x85 Vel  \x88 \x89 Eixo  %c Pausa",
        "\x90/%c Pr\xf3""xima cor",
        "\x8d \x8e Padr\xe3""o  \x90 Modo  \x95/\x8c HUD  %c Menu"
    },
    /* 1: EN */
    {
        { "Grid & Overscan", "Color Bars", "Gray Scale & PLUGE",
          "Sharpness & Checkerboard", "Drop Shadow & Motion", "Solid Colors" },
        { "Geometry, safe area and TV overscan", "SMPTE 75%, EBU 75% and 100% bars",
          "Black level (PLUGE) and 32 RGB555 steps", "Checker 1x1/2x2, stripes and convergence",
          "60Hz shadow, striped sprite and scroll", "Color uniformity and dead pixels" },
        "50Hz shadow, striped sprite and scroll",
        "Grid 16x16", "100% + Gray", "32-step Ramp",
        "1px H Stripes", "1px V Stripes", "Convergence / Focus",
        "Striped Sprite", "Grid Scroll",
        { "White", "Red", "Green", "Blue", "Black", "Gray 50%" },
        { "White", "Cyan", "Yellow", "Magenta", "Red", "Green", "Blue" },
        { "Top", "Bottom", "Left", "Right" },
        "\x88 \x89 +/-   %c Reset",
        "Gray", "Black", "Static", " Pause",
        "%c Bg (Black/Gray)",
        "\x84 \x85 Edge  \x88 \x89 +/-  %c Reset",
        "\x90/%c Next sub-mode",
        "%c Toggle %s / Static",
        "%c Color (W/C/Y/M/R/G/B)",
        "D-Pad Move   %c Auto/Manual",
        "\x84 \x85 Speed  \x88 \x89 Axis  %c Pause",
        "\x90/%c Next color",
        "\x8d \x8e Pattern  \x90 Mode  \x95/\x8c HUD  %c Menu"
    },
    /* 2: DE */
    {
        { "Gitter & Overscan", "Farbbalken", "Graustufen & PLUGE",
          "Sch\xe4""rfe & Schachbrett", "Schatten & Bewegung", "Vollfarben" },
        { "Geometrie, sicherer Bereich & Overscan", "SMPTE 75%, EBU 75% und 100%-Balken",
          "Schwarzwert (PLUGE) & 32 RGB555-Stufen", "Schachbrett 1x1/2x2, Streifen & Fokus",
          "60Hz-Schatten, Sprite & Gitter-Scroll", "Farbgleichheit und Pixelfehler" },
        "50Hz-Schatten, Sprite & Gitter-Scroll",
        "Gitter 16x16", "100% + Grau", "32-Stufen-Rampe",
        "1px H-Streifen", "1px V-Streifen", "Konvergenz / Fokus",
        "Streifen-Sprite", "Gitter-Scroll",
        { "Wei\xdf""", "Rot", "Gr\xfc""n", "Blau", "Schwarz", "Grau 50%" },
        { "Wei\xdf""", "Cyan", "Gelb", "Magenta", "Rot", "Gr\xfc""n", "Blau" },
        { "Oben", "Unten", "Links", "Rechts" },
        "\x88 \x89 +/-   %c Reset",
        "Grau", "Schwarz", "Fest", " Pause",
        "%c Hintergr. (Schwarz/Grau)",
        "\x84 \x85 Rand  \x88 \x89 +/-  %c Reset",
        "\x90/%c N\xe4""chster Modus",
        "%c Umschalten %s / Fest",
        "%c Farbe (W/C/Y/M/R/G/B)",
        "D-Pad Bewegen  %c Auto/Manuell",
        "\x84 \x85 Tempo  \x88 \x89 Achse  %c Pause",
        "\x90/%c N\xe4""chste Farbe",
        "\x8d \x8e Muster  \x90 Modus  \x95/\x8c HUD  %c Men\xfc"""
    },
    /* 3: ES */
    {
        { "Rejilla y Overscan", "Barras de Color", "Escala de Grises y PLUGE",
          "Nitidez y Damero", "Sombra y Movimiento", "Colores S\xf3""lidos" },
        { "Geometr\xed""a, borde seguro y overscan", "SMPTE 75%, EBU 75% y barras 100%",
          "Nivel de negro (PLUGE) y 32 pasos", "Damero 1x1/2x2, rayas y convergencia",
          "Sombra 60Hz, sprite y scroll rejilla", "Uniformidad de color y p\xed""xeles muertos" },
        "Sombra 50Hz, sprite y scroll rejilla",
        "Rejilla 16x16", "100% + Gris", "Rampa 32 pasos",
        "Rayas H 1px", "Rayas V 1px", "Convergencia / Foco",
        "Sprite Rayado", "Scroll Rejilla",
        { "Blanco", "Rojo", "Verde", "Azul", "Negro", "Gris 50%" },
        { "Blanco", "Cian", "Amarillo", "Magenta", "Rojo", "Verde", "Azul" },
        { "Arr.", "Abajo", "Izq.", "Der." },
        "\x88 \x89 +/-   %c Cero",
        "Gris", "Negro", "Fijo", " Pausa",
        "%c Fondo (Negro/Gris)",
        "\x84 \x85 Borde  \x88 \x89 +/-  %c Cero",
        "\x90/%c Cambiar sub-modo",
        "%c Alternar %s / Fijo",
        "%c Color (W/C/Y/M/R/G/B)",
        "D-Pad Mover  %c Auto/Manual",
        "\x84 \x85 Vel  \x88 \x89 Eje  %c Pausa",
        "\x90/%c Siguiente color",
        "\x8d \x8e Patr\xf3""n  \x90 Modo  \x95/\x8c HUD  %c Men\xfa"""
    },
    /* 4: FR */
    {
        { "Grille & Overscan", "Barres de Couleur", "\xc9""chelle de Gris & PLUGE",
          "Nettet\xe9"" & Damier", "Ombre & Mouvement", "Couleurs Unies" },
        { "G\xe9""om\xe9""trie, zone s\xfb""re et overscan", "SMPTE 75%, EBU 75% et barres 100%",
          "Niveau noir (PLUGE) et 32 paliers", "Damier 1x1/2x2, lignes et convergence",
          "Ombre 60Hz, sprite ray\xe9"" et d\xe9""filement", "Uniformit\xe9"" et pixels morts" },
        "Ombre 50Hz, sprite ray\xe9"" et d\xe9""filement",
        "Grille 16x16", "100% + Gris", "Rampe 32 paliers",
        "Lignes H 1px", "Lignes V 1px", "Convergence / Focus",
        "Sprite Ray\xe9""", "Scroll Grille",
        { "Blanc", "Rouge", "Vert", "Bleu", "Noir", "Gris 50%" },
        { "Blanc", "Cyan", "Jaune", "Magenta", "Rouge", "Vert", "Bleu" },
        { "Haut", "Bas", "Gau.", "Dro." },
        "\x88 \x89 +/-   %c RAZ",
        "Gris", "Noir", "Fixe", " Pause",
        "%c Fond (Noir/Gris)",
        "\x84 \x85 Bord  \x88 \x89 +/-  %c RAZ",
        "\x90/%c Mode suivant",
        "%c Basculer %s / Fixe",
        "%c Couleur (W/C/Y/M/R/G/B)",
        "D-Pad Bouger  %c Auto/Manuel",
        "\x84 \x85 Vit  \x88 \x89 Axe  %c Pause",
        "\x90/%c Couleur suiv.",
        "\x8d \x8e Mire  \x90 Mode  \x95/\x8c HUD  %c Menu"
    },
    /* 5: IT */
    {
        { "Griglia e Overscan", "Barre Colore", "Scala Grigi e PLUGE",
          "Nitidezza e Scacchiera", "Ombra e Movimento", "Colori Pieni" },
        { "Geometria, area sicura e overscan", "SMPTE 75%, EBU 75% e barre 100%",
          "Livello nero (PLUGE) e 32 gradi", "Scacchiera 1x1/2x2, righe e fuoco",
          "Ombra 60Hz, sprite rigato e scroll", "Uniformit\xe0"" colore e pixel morti" },
        "Ombra 50Hz, sprite rigato e scroll",
        "Griglia 16x16", "100% + Grigio", "Rampa 32 gradi",
        "Righe H 1px", "Righe V 1px", "Convergenza / Fuoco",
        "Sprite Rigato", "Scroll Griglia",
        { "Bianco", "Rosso", "Verde", "Blu", "Nero", "Grigio 50%" },
        { "Bianco", "Ciano", "Giallo", "Magenta", "Rosso", "Verde", "Blu" },
        { "Alto", "Basso", "Sin.", "Des." },
        "\x88 \x89 +/-   %c Reset",
        "Grigio", "Nero", "Fisso", " Pausa",
        "%c Sfondo (Nero/Grigio)",
        "\x84 \x85 Bordo  \x88 \x89 +/-  %c Reset",
        "\x90/%c Cambia sub-modo",
        "%c Alterna %s / Fisso",
        "%c Colore (W/C/Y/M/R/G/B)",
        "D-Pad Muovi  %c Auto/Manuale",
        "\x84 \x85 Vel  \x88 \x89 Asse  %c Pausa",
        "\x90/%c Colore succ.",
        "\x8d \x8e Pattern  \x90 Modo  \x95/\x8c HUD  %c Menu"
    },
    /* 6: NL */
    {
        { "Raster en overscan", "Kleurbalken", "Grijstinten en PLUGE",
          "Scherpte", "Beweging", "Effen kleuren" },
        { "Geometrie, veilige zone en overscan", "SMPTE 75%, EBU 75% en 100%",
          "Zwartniveau (PLUGE) en 32 RGB555-stappen", "Patroon 1x1/2x2, lijnen en convergentie",
          "60 Hz, schaduw, strepen en scrollen", "Kleurverschillen en dode pixels" },
        "50 Hz, schaduw, strepen en scrollen",
        "Raster 16x16", "100% + grijs", "32 tinten",
        "1 px horizontaal", "1 px verticaal", "Convergentie/focus",
        "Gestreepte sprite", "Raster schuiven",
        { "Wit", "Rood", "Groen", "Blauw", "Zwart", "Grijs 50%" },
        { "Wit", "Cyan", "Geel", "Magenta", "Rood", "Groen", "Blauw" },
        { "Boven", "Onder", "Links", "Rechts" },
        "\x88 \x89 +/-   %c Reset",
        "Grijs", "Zwart", "Stil", " Pauze",
        "%c Achtergrond (zwart/grijs)",
        "\x84 \x85 Rand  \x88 \x89 +/-  %c Reset",
        "\x90/%c Volgende stand",
        "%c Wissel %s / stil",
        "%c Volgende kleur",
        "D-pad sturen  %c Auto/handmatig",
        "\x84 \x85 Snelheid  \x88 \x89 As  %c Pauze",
        "\x90/%c Volgende kleur",
        "\x8d \x8e Patroon  \x90 Modus  \x95/\x8c HUD  %c Menu"
    }
};

static const VidTestStrings *vtLang(void) {
    return &s_vtUi[pmLangIndex6()];
}

static int vtSubCount(int p) {
    switch (p) {
        case 0: return 2; /* Grade 16x16 / Overscan */
        case 1: return 3; /* SMPTE 75% / EBU 75% / 100%+Cinza */
        case 2: return 2; /* PLUGE / Rampa 32 degraus */
        case 3: return 5; /* Checker 1x1 / 2x2 / H / V / Convergencia */
        case 4: return 3; /* Drop Shadow / Sprite Listrado / Scroll Grade */
        default: return 6; /* 6 cores solidas */
    }
}

static const char *vtPatName(int p) {
    const VidTestStrings *ui = vtLang();
    if (p < 0 || p > 5) p = 5;
    return ui->patName[p];
}

static const char *vtPatDesc(int p) {
    const VidTestStrings *ui = vtLang();
    if (p == 4 && vtIsPal()) return ui->patDesc4Pal;
    if (p < 0 || p > 5) p = 5;
    return ui->patDesc[p];
}

static const char *vtSubName(int p, int s) {
    const VidTestStrings *ui = vtLang();
    switch (p) {
        case 0: return (s == 0) ? ui->gridSub0 : "Overscan";
        case 1:
            if (s == 0) return "SMPTE 75%";
            if (s == 1) return "EBU 75%";
            return ui->barsSub2;
        case 2: return (s == 0) ? "PLUGE" : ui->graySub1;
        case 3:
            if (s == 0) return pmLangCurrent() == PM_LANG_NL ? "Dambord 1x1" : "Checker 1x1";
            if (s == 1) return pmLangCurrent() == PM_LANG_NL ? "Dambord 2x2" : "Checker 2x2";
            if (s == 2) return ui->sharpSub2;
            if (s == 3) return ui->sharpSub3;
            return ui->sharpSub4;
        case 4:
            if (s == 0 && pmLangCurrent() == PM_LANG_NL) return vtIsPal() ? "Schaduw 50Hz" : "Schaduw 60Hz";
            if (s == 0) return vtIsPal() ? "Drop Shadow 50Hz" : "Drop Shadow 60Hz";
            if (s == 1) return ui->motionSub1;
            return ui->motionSub2;
        default:
            if (s < 0 || s > 5) s = 5;
            return ui->solid[s];
    }
}

/* ===== Padroes em tela cheia (320x240 borda a borda) ===== */

static const char *vtConvName(uint8_t idx) {
    return vtLang()->conv[idx % 7];
}

static void drawGrid(DMAChain *chain) {
    int h = vtScreenH();
    RgbColor bg    = (s_flags & VT_FLAG_GRID_GRAY) ? vtRgb(64, 64, 64) : vtRgb(0, 0, 0);
    RgbColor line  = (s_flags & VT_FLAG_GRID_GRAY) ? vtRgb(200, 200, 200) : vtRgb(120, 120, 120);
    RgbColor white = vtRgb(248, 248, 248);
    RgbColor safe  = vtRgb(248, 0, 0);

    pmDrawSolidRect(chain, 0, 0, 320, h, bg);
    for (int x = 0; x < 320; x += 16) {
        pmDrawSolidRect(chain, x, 0, 1, h, line);
    }
    pmDrawSolidRect(chain, 319, 0, 1, h, line);
    for (int y = 0; y < h; y += 16) {
        pmDrawSolidRect(chain, 0, y, 320, 1, line);
    }
    pmDrawSolidRect(chain, 0, h - 1, 320, 1, line);

    /* Mira central */
    int cy = h / 2;
    pmDrawSolidRect(chain, 152, cy, 17, 1, white);
    pmDrawSolidRect(chain, 160, cy - 8, 1, 17, white);
    pmDrawSolidRect(chain, 156, cy - 4, 9, 1, white);
    pmDrawSolidRect(chain, 156, cy + 4, 9, 1, white);
    pmDrawSolidRect(chain, 156, cy - 4, 1, 9, white);
    pmDrawSolidRect(chain, 164, cy - 4, 1, 9, white);

    /* Borda segura externa de 8 px em vermelho */
    pmDrawSolidRect(chain, 8, 8, 304, 1, safe);
    pmDrawSolidRect(chain, 8, h - 9, 304, 1, safe);
    pmDrawSolidRect(chain, 8, 8, 1, h - 16, safe);
    pmDrawSolidRect(chain, 311, 8, 1, h - 16, safe);
}

static void drawOverscan(DMAChain *chain, const TextureInfo *font) {
    int sh = vtScreenH();
    RgbColor outer = vtRgb(48, 48, 48);
    RgbColor inner = vtRgb(248, 248, 248);
    RgbColor edge  = vtRgb(248, 0, 0);

    pmDrawSolidRect(chain, 0, 0, 320, sh, outer);
    int w = 320 - (int)s_ovL - (int)s_ovR;
    int h = sh - (int)s_ovT - (int)s_ovB;
    if (w > 0 && h > 0) {
        pmDrawSolidRect(chain, s_ovL, s_ovT, w, h, inner);
        pmDrawSolidRect(chain, s_ovL, s_ovT, w, 1, edge);
        pmDrawSolidRect(chain, s_ovL, s_ovT + h - 1, w, 1, edge);
        pmDrawSolidRect(chain, s_ovL, s_ovT, 1, h, edge);
        pmDrawSolidRect(chain, s_ovL + w - 1, s_ovT, 1, h, edge);
    }

    const VidTestStrings *ui = vtLang();
    const int boxX = 86;
    const int boxW = 148;
    const int boxH = 96;
    const int boxY = (sh - boxH) / 2;
    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);

    const uint8_t vals[4] = { s_ovT, s_ovB, s_ovL, s_ovR };

    for (int i = 0; i < 4; i++) {
        int y = boxY + 8 + i * 16;
        if (i == s_ovEdge) {
            pmStepCursorAnimation();
            pmDrawSolidRect(chain, boxX + 6, y - 1, boxW - 12, 14, g_cfg.cursor);
        }
        char row[32];
        snprintf(row, sizeof(row), "%-7s %2u px", ui->ovEdge[i], (unsigned)vals[i]);
        int rw = pmMeasureString(row);
        pmPrintString(chain, font, boxX + (boxW - rw) / 2, y, row, boxX + boxW - 8);
    }

    pmDrawSolidRect(chain, boxX + 6, boxY + 74, boxW - 12, 1, g_cfg.frame);
    char hint[40];
    snprintf(hint, sizeof(hint), ui->ovHintFmt, (char)g_cfg.openGlyph);
    int hw = pmMeasureString(hint);
    pmPrintString(chain, font, boxX + (boxW - hw) / 2, boxY + 78, hint, boxX + boxW - 6);
}

static void drawSmpte(DMAChain *chain) {
    int h = vtScreenH();
    int h1 = (h == 256) ? 170 : 160;
    int h2 = (h == 256) ? 22 : 20;
    int h3 = h - h1 - h2;
    int y2 = h1;
    int y3 = h1 + h2;
    static const uint8_t kBars[7][3] = {
        {192,192,192}, {192,192,0}, {0,192,192}, {0,192,0},
        {192,0,192},   {192,0,0},   {0,0,192}
    };
    static const uint8_t kCast[7][3] = {
        {0,0,192},   {0,0,0}, {192,0,192}, {0,0,0},
        {0,192,192}, {0,0,0}, {192,192,192}
    };
    int bw = 320 / 7;
    for (int i = 0; i < 7; i++) {
        int x = i * bw;
        int w = (i == 6) ? (320 - x) : bw;
        pmDrawSolidRect(chain, x, 0, w, h1, vtRgb(kBars[i][0], kBars[i][1], kBars[i][2]));
        pmDrawSolidRect(chain, x, y2, w, h2, vtRgb(kCast[i][0], kCast[i][1], kCast[i][2]));
    }
    pmDrawSolidRect(chain, 0, y3, 56, h3, vtRgb(0, 32, 72));      /* -I */
    pmDrawSolidRect(chain, 56, y3, 56, h3, vtRgb(248, 248, 248)); /* Branco 100% */
    pmDrawSolidRect(chain, 112, y3, 56, h3, vtRgb(48, 0, 104));   /* +Q */
    pmDrawSolidRect(chain, 168, y3, 152, h3, vtRgb(0, 0, 0));     /* Preto */
    /* Mini-PLUGE (RGB555 distintos: 0, 8, 16) */
    pmDrawSolidRect(chain, 226, y3, 18, h3, vtRgb(0, 0, 0));
    pmDrawSolidRect(chain, 244, y3, 18, h3, vtRgb(8, 8, 8));
    pmDrawSolidRect(chain, 262, y3, 18, h3, vtRgb(16, 16, 16));
}

static void drawEbu(DMAChain *chain) {
    int h = vtScreenH();
    static const uint8_t kBars[8][3] = {
        {192,192,192}, {192,192,0}, {0,192,192}, {0,192,0},
        {192,0,192},   {192,0,0},   {0,0,192},   {0,0,0}
    };
    for (int i = 0; i < 8; i++) {
        pmDrawSolidRect(chain, i * 40, 0, 40, h, vtRgb(kBars[i][0], kBars[i][1], kBars[i][2]));
    }
}

static void drawBars100(DMAChain *chain) {
    int h = vtScreenH();
    int hTop = h / 2;
    int hBot = h - hTop;
    static const uint8_t kBars[8][3] = {
        {248,248,248}, {248,248,0}, {0,248,248}, {0,248,0},
        {248,0,248},   {248,0,0},   {0,0,248},   {0,0,0}
    };
    for (int i = 0; i < 8; i++) {
        pmDrawSolidRect(chain, i * 40, 0, 40, hTop, vtRgb(kBars[i][0], kBars[i][1], kBars[i][2]));
        uint8_t g = (i == 7) ? 248u : (uint8_t)(i * 32u);
        pmDrawSolidRect(chain, i * 40, hTop, 40, hBot, vtRgb(g, g, g));
    }
}

static void drawPluge(DMAChain *chain) {
    int h = vtScreenH();
    pmDrawSolidRect(chain, 0, 0, 320, h, vtRgb(0, 0, 0));

    /* Faixas finas laterais (RGB555 distintos: 8, 16, 24) para calibração de brilho */
    pmDrawSolidRect(chain, 28,  16, 10, h - 32, vtRgb(8, 8, 8));
    pmDrawSolidRect(chain, 46,  16, 10, h - 32, vtRgb(16, 16, 16));
    pmDrawSolidRect(chain, 64,  16, 10, h - 32, vtRgb(24, 24, 24));
    pmDrawSolidRect(chain, 246, 16, 10, h - 32, vtRgb(24, 24, 24));
    pmDrawSolidRect(chain, 264, 16, 10, h - 32, vtRgb(16, 16, 16));
    pmDrawSolidRect(chain, 282, 16, 10, h - 32, vtRgb(8, 8, 8));

    /* 4 barras centrais de referência (16, 48, 96, 192) + topo branco 248 */
    pmDrawSolidRect(chain, 104, 24, 112, 16, vtRgb(248, 248, 248));
    pmDrawSolidRect(chain, 104, 52, 28, h - 76, vtRgb(16, 16, 16));
    pmDrawSolidRect(chain, 132, 52, 28, h - 76, vtRgb(48, 48, 48));
    pmDrawSolidRect(chain, 160, 52, 28, h - 76, vtRgb(96, 96, 96));
    pmDrawSolidRect(chain, 188, 52, 28, h - 76, vtRgb(192, 192, 192));
}

static void drawRamp(DMAChain *chain) {
    int h = vtScreenH();
    int hTop = h / 2;
    int hBot = h - hTop;
    /* 32 niveis exatos nativos 5-bit do DAC do PS1 (0, 8, 16 .. 248), 10px cada = 320px */
    for (int i = 0; i < 32; i++) {
        uint8_t v1 = (uint8_t)(i * 8);
        uint8_t v2 = (uint8_t)((31 - i) * 8);
        pmDrawSolidRect(chain, i * 10, 0, 10, hTop, vtRgb(v1, v1, v1));
        pmDrawSolidRect(chain, i * 10, hTop, 10, hBot, vtRgb(v2, v2, v2));
    }
}

static void drawChecker(DMAChain *chain, unsigned int u, unsigned int v) {
    int h = vtScreenH();
    int rows = h / 16;
    pmDrawSolidRect(chain, 0, 0, 320, h, vtRgb(0, 0, 0));

    uint32_t *p = allocatePacket(chain, 2);
    p[0] = gp0_texwindow(0, 0, 0, 0);
    p[1] = gp0_texpage(gp0_page(VT_TILE_VRAM_X1 / 64, VT_TILE_VRAM_Y / 256,
                                GP0_BLEND_SEMITRANS, GP0_COLOR_16BPP), false, false);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < 20; x++) {
            p = allocatePacket(chain, 3);
            p[0] = gp0_rectangle16x16(true, true, false);
            p[1] = gp0_xy(x * 16, y * 16);
            p[2] = gp0_uv(u, v, 0);
        }
    }
}

static void drawStripesH(DMAChain *chain) {
    int h = vtScreenH();
    pmDrawSolidRect(chain, 0, 0, 320, h, vtRgb(0, 0, 0));
    RgbColor w = vtRgb(248, 248, 248);
    int shift = (s_flags & VT_FLAG_ALT60) ? (int)(s_frame & 1u) : 0;
    for (int y = shift; y < h; y += 2) {
        pmDrawSolidRect(chain, 0, y, 320, 1, w);
    }
}

static void drawStripesV(DMAChain *chain) {
    int h = vtScreenH();
    pmDrawSolidRect(chain, 0, 0, 320, h, vtRgb(0, 0, 0));
    RgbColor w = vtRgb(248, 248, 248);
    int shift = (s_flags & VT_FLAG_ALT60) ? (int)(s_frame & 1u) : 0;
    for (int x = shift; x < 320; x += 2) {
        pmDrawSolidRect(chain, x, 0, 1, h, w);
    }
}

static void drawConvergence(DMAChain *chain) {
    int h = vtScreenH();
    int stepY = (h == 256) ? 54 : 50;
    static const uint8_t kConv[7][3] = {
        {248,248,248}, {0,248,248}, {248,248,0}, {248,0,248},
        {248,0,0},     {0,248,0},   {0,0,248}
    };
    int ci = s_convColor % 7;
    pmDrawSolidRect(chain, 0, 0, 320, h, vtRgb(0, 0, 0));
    RgbColor c = vtRgb(kConv[ci][0], kConv[ci][1], kConv[ci][2]);
    for (int gy = 0; gy < 5; gy++) {
        for (int gx = 0; gx < 7; gx++) {
            int cx = 22 + gx * 46;
            int cy = 20 + gy * stepY;
            pmDrawSolidRect(chain, cx - 6, cy, 13, 1, c);
            pmDrawSolidRect(chain, cx, cy - 6, 1, 13, c);
        }
    }
    /* Pontos RGB nos cantos */
    pmDrawSolidRect(chain, 4, 4, 4, 4, vtRgb(248, 0, 0));
    pmDrawSolidRect(chain, 312, 4, 4, 4, vtRgb(0, 248, 0));
    pmDrawSolidRect(chain, 4, h - 8, 4, 4, vtRgb(0, 0, 248));
    pmDrawSolidRect(chain, 312, h - 8, 4, 4, vtRgb(248, 248, 248));
}

static void updateObjPos(uint16_t buttons) {
    int h = vtScreenH();
    int maxY = h - 40;
    const uint16_t dpad = BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT | BUTTON_MASK_UP | BUTTON_MASK_DOWN;
    if (buttons & dpad) {
        s_flags |= VT_FLAG_OBJ_MANUAL;
        if (buttons & BUTTON_MASK_LEFT)  s_objX -= 2;
        if (buttons & BUTTON_MASK_RIGHT) s_objX += 2;
        if (buttons & BUTTON_MASK_UP)    s_objY -= 2;
        if (buttons & BUTTON_MASK_DOWN)  s_objY += 2;
    } else if (!(s_flags & VT_FLAG_OBJ_MANUAL)) {
        s_objX += s_objDx;
        s_objY += s_objDy;
        if (s_objX <= 8 || s_objX >= 272) s_objDx = (int8_t)(-s_objDx);
        if (s_objY <= 8 || s_objY >= h - 48) s_objDy = (int8_t)(-s_objDy);
    }
    if (s_objX < 0) s_objX = 0;
    if (s_objX > 280) s_objX = 280;
    if (s_objY < 0) s_objY = 0;
    if (s_objY > maxY) s_objY = maxY;
}

static void drawShadow(DMAChain *chain, uint16_t buttons) {
    int h = vtScreenH();
    int hTop = h / 2;
    int hBot = h - hTop;
    /* Duas faixas de contraste para validar sombra alternada em 50Hz/60Hz */
    pmDrawSolidRect(chain, 0, 0, 320, hTop, vtRgb(56, 88, 160));
    pmDrawSolidRect(chain, 0, hTop, 320, hBot, vtRgb(128, 168, 96));
    for (int x = 0; x < 320; x += 32) {
        pmDrawSolidRect(chain, x, hTop, 16, hBot, vtRgb(104, 144, 72));
    }
    updateObjPos(buttons);
    /* Sombra preta desenhada apenas em frames pares (efeito progressivo translucido) */
    if ((s_frame & 1u) == 0u) {
        pmDrawSolidRect(chain, s_objX + 8, s_objY + 8, 32, 32, vtRgb(0, 0, 0));
    }
    pmDrawSolidRect(chain, s_objX, s_objY, 32, 32, vtRgb(248, 224, 32));
    pmDrawSolidRect(chain, s_objX + 2, s_objY + 2, 28, 28, vtRgb(224, 72, 40));
}

static void drawStripedSprite(DMAChain *chain, uint16_t buttons) {
    pmDrawSolidRect(chain, 0, 0, 320, vtScreenH(), vtRgb(16, 16, 24));
    updateObjPos(buttons);
    RgbColor w = vtRgb(248, 248, 248);
    for (int i = 0; i < 36; i += 2) {
        pmDrawSolidRect(chain, s_objX, s_objY + i, 36, 1, w);
    }
}

static void drawScrollGrid(DMAChain *chain, uint16_t pressed) {
    int h = vtScreenH();
    pmDrawSolidRect(chain, 0, 0, 320, h, vtRgb(0, 0, 0));
    if (pressed & BUTTON_MASK_UP) {
        if (s_scrollV < 4) s_scrollV++;
    }
    if (pressed & BUTTON_MASK_DOWN) {
        if (s_scrollV > 1) s_scrollV--;
    }
    if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
        s_flags ^= VT_FLAG_SCROLL_HORIZ;
    }
    if (pressed & g_cfg.openMask) {
        s_flags ^= VT_FLAG_SCROLL_PAUSED;
    }
    if (!(s_flags & VT_FLAG_SCROLL_PAUSED)) {
        s_scrollPos = (int16_t)((s_scrollPos + s_scrollV) & 15);
    }
    RgbColor line = vtRgb(64, 216, 64);
    int offX = (s_flags & VT_FLAG_SCROLL_HORIZ) ? s_scrollPos : 0;
    int offY = (s_flags & VT_FLAG_SCROLL_HORIZ) ? 0 : s_scrollPos;
    for (int x = -16 + offX; x < 320; x += 16) {
        pmDrawSolidRect(chain, x, 0, 1, h, line);
    }
    for (int y = -16 + offY; y < h; y += 16) {
        pmDrawSolidRect(chain, 0, y, 320, 1, line);
    }
}

static void drawSolidColors(DMAChain *chain) {
    static const uint8_t kCols[6][3] = {
        {248,248,248}, {248,0,0}, {0,248,0},
        {0,0,248},     {0,0,0},   {128,128,128}
    };
    int idx = s_colorIdx % 6;
    pmDrawSolidRect(chain, 0, 0, 320, vtScreenH(), vtRgb(kCols[idx][0], kCols[idx][1], kCols[idx][2]));
}

/* ===== HUD ocultavel estilo PicoMenu (3 linhas, ZERO acao escondida) ===== */
static void drawHud(DMAChain *chain, const TextureInfo *font) {
    const VidTestStrings *ui = vtLang();
    char og = (char)g_cfg.openGlyph;
    int hudY = vtScreenH() - 52;
    char line1[72], line2[72], line3[72];

    pmDrawBox(chain, 8, hudY, 304, 44, true, g_cfg.filelist, false);

    /* Linha 1: Padrao - Sub-modo [Estado] */
    if (s_pattern == 0 && s_sub == 0) {
        snprintf(line1, sizeof(line1), "%s - %s [%s]",
                 vtPatName(s_pattern), vtSubName(s_pattern, s_sub),
                 (s_flags & VT_FLAG_GRID_GRAY) ? ui->stGray : ui->stBlack);
    } else if (s_pattern == 3 && s_sub <= 3) {
        snprintf(line1, sizeof(line1), "%s - %s [%s]",
                 vtPatName(s_pattern), vtSubName(s_pattern, s_sub),
                 (s_flags & VT_FLAG_ALT60) ? vtHzStr() : ui->stStatic);
    } else if (s_pattern == 3 && s_sub == 4) {
        snprintf(line1, sizeof(line1), "%s - %s [%s]",
                 vtPatName(s_pattern), vtSubName(s_pattern, s_sub),
                 vtConvName(s_convColor));
    } else if (s_pattern == 4 && s_sub <= 1) {
        snprintf(line1, sizeof(line1), "%s - %s [%s]",
                 vtPatName(s_pattern), vtSubName(s_pattern, s_sub),
                 (s_flags & VT_FLAG_OBJ_MANUAL) ? (pmLangCurrent() == PM_LANG_NL ? "Hand" : "Manual") : "Auto");
    } else if (s_pattern == 4 && s_sub == 2) {
        snprintf(line1, sizeof(line1), "%s - %s [%c v%u%s]",
                 vtPatName(s_pattern), vtSubName(s_pattern, s_sub),
                 (s_flags & VT_FLAG_SCROLL_HORIZ) ? 'H' : 'V',
                 (unsigned)s_scrollV,
                 (s_flags & VT_FLAG_SCROLL_PAUSED) ? ui->stPause : "");
    } else {
        snprintf(line1, sizeof(line1), "%s - %s",
                 vtPatName(s_pattern), vtSubName(s_pattern, s_sub));
    }

    /* Linha 2: Controles especificos do padrao/sub-modo atual */
    if (s_pattern == 0 && s_sub == 0) {
        snprintf(line2, sizeof(line2), ui->hudGrid, og);
    } else if (s_pattern == 0 && s_sub == 1) {
        snprintf(line2, sizeof(line2), ui->hudOverscan, og);
    } else if (s_pattern == 1 || s_pattern == 2) {
        snprintf(line2, sizeof(line2), ui->hudSubMode, og);
    } else if (s_pattern == 3 && s_sub <= 3) {
        snprintf(line2, sizeof(line2), ui->hudToggleHz, og, vtHzStr());
    } else if (s_pattern == 3 && s_sub == 4) {
        snprintf(line2, sizeof(line2), ui->hudConvColor, og);
    } else if (s_pattern == 4 && s_sub <= 1) {
        snprintf(line2, sizeof(line2), ui->hudMotion, og);
    } else if (s_pattern == 4 && s_sub == 2) {
        snprintf(line2, sizeof(line2), ui->hudScroll, og);
    } else {
        snprintf(line2, sizeof(line2), ui->hudNextColor, og);
    }

    /* Linha 3: Navegacao global fixa */
    snprintf(line3, sizeof(line3), ui->hudGlobalFmt, (char)g_cfg.backGlyph);

    pmPrintString(chain, font, 14, hudY + 3, line1, 306);
    pmPrintString(chain, font, 14, hudY + 16, line2, 306);
    pmPrintString(chain, font, 14, hudY + 29, line3, 306);
}

/* ===== Menu seletor nativo PicoMenu ===== */
static void drawMenu(DMAChain *chain, const TextureInfo *font) {
    const int boxX = 18;
    const int boxY = 18;
    const int boxW = 284;
    const int boxH = 204;

    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);

    const char *badge = vtIsPal() ? "256p PAL 50Hz" : "240p NTSC 60Hz";
    int bw = pmMeasureString(badge);
    pmPrintString(chain, font, boxX + 8, boxY + 5, g_lang->videoTest, boxX + boxW - bw - 14);
    pmPrintString(chain, font, boxX + boxW - bw - 8, boxY + 5, badge, boxX + boxW - 6);

    pmDrawSolidRect(chain, boxX + 6, boxY + 21, boxW - 12, 1, g_cfg.frame);

    for (int i = 0; i < VT_PAT_COUNT; i++) {
        int y = boxY + 28 + i * 19;
        if (i == s_cursor) {
            pmStepCursorAnimation();
            pmDrawSolidRect(chain, boxX + 6, y - 2, boxW - 12, 16, g_cfg.cursor);
        }
        pmPrintString(chain, font, boxX + 12, y, vtPatName(i), boxX + boxW - 8);
    }

    pmDrawSolidRect(chain, boxX + 6, boxY + 148, boxW - 12, 1, g_cfg.frame);
    pmPrintString(chain, font, boxX + 10, boxY + 154, vtPatDesc(s_cursor), boxX + boxW - 8);

    pmDrawSolidRect(chain, boxX + 6, boxY + 174, boxW - 12, 1, g_cfg.frame);
    char footer[64];
    snprintf(footer, sizeof(footer), "%c %s      %c %s",
             (char)g_cfg.openGlyph, g_lang->open, (char)g_cfg.backGlyph, g_lang->back);
    int fw = pmMeasureString(footer);
    pmPrintString(chain, font, boxX + (boxW - fw) / 2, boxY + 181, footer, boxX + boxW - 6);
}

/* ===== API publica ===== */
void pmVidTestEnter(void) {
    s_active = 0;
    s_palRangePending = 0;
    s_palRangeActive = 0;
    s_cursor = 0;
    s_pattern = 0;
    s_sub = 0;
    s_hudMode = 0;
    s_hudTimer = 0;
    s_ovT = s_ovB = s_ovL = s_ovR = 0;
    s_ovEdge = 0;
    s_ovHold = 0;
    s_convColor = 0;
    s_colorIdx = 0;
    s_scrollV = 1;
    s_flags = 0;
    s_scrollPos = 0;
    s_objX = 140;
    s_objY = 100;
    s_objDx = 1;
    s_objDy = 1;
    s_frame = 0;

    /* Gera os 4 tiles 16x16 15bpp na stack (512 B reutilizados) e envia para VRAM scratch
     * (VRAM (768, 64), tpage 12: u=0 1x1 normal, u=16 2x2 normal, u=32 1x1 inv, u=48 2x2 inv).
     * 0x8000 = preto opaco (STP=1), 0x7FFF = branco. */
    uint16_t tile[256] __attribute__((aligned(4)));
    for (int t = 0; t < 4; t++) {
        bool is2x2 = (t & 1) != 0;
        bool inv   = (t & 2) != 0;
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                int bit = is2x2 ? (((x >> 1) ^ (y >> 1)) & 1) : ((x ^ y) & 1);
                if (inv) bit ^= 1;
                tile[y * 16 + x] = bit ? 0x7FFFu : 0x8000u;
            }
        }
        sendVRAMData(tile, VT_TILE_VRAM_X1 + t * 16, VT_TILE_VRAM_Y, 16, 16);
        waitForDMADone();
    }
    GPU_GP0 = gp0_flushCache();
}

void pmVidTestLeave(void) {
    if (s_palRangeActive) {
        GPU_GP1 = gp1_fbRangeV(0xa3 - 120, 0xa3 + 120);
        s_palRangeActive = 0;
    }
    s_palRangePending = 0;
    s_active = 0;
}

bool pmVidTestIsFullscreenPattern(void) {
    return s_active != 0;
}

bool pmVidTestDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                            uint16_t buttons, uint16_t prevButtons,
                            void (*sfxClick)(void), void (*sfxSlide)(void)) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    s_frame++;

    if (!s_active) {
        if (pressed & g_cfg.backMask) {
            if (sfxSlide) sfxSlide();
            return false;
        }
        if (pressed & BUTTON_MASK_UP) {
            s_cursor = (uint8_t)((s_cursor + VT_PAT_COUNT - 1) % VT_PAT_COUNT);
            if (sfxClick) sfxClick();
        } else if (pressed & BUTTON_MASK_DOWN) {
            s_cursor = (uint8_t)((s_cursor + 1) % VT_PAT_COUNT);
            if (sfxClick) sfxClick();
        } else if (pressed & g_cfg.openMask) {
            s_active = 1;
            s_pattern = s_cursor;
            s_sub = 0;
            s_hudMode = 0;
            s_hudTimer = VT_HUD_AUTO_FR;
            s_flags &= (uint8_t)~VT_FLAG_OBJ_MANUAL;
            if (vtIsPal()) {
                s_palRangePending = 1;
            }
            if (sfxSlide) sfxSlide();
        }
        drawMenu(chain, font);
        return true;
    }

    if (s_palRangePending) {
        GPU_GP1 = gp1_fbRangeV(0xa3 - 128, 0xa3 + 128);
        s_palRangePending = 0;
        s_palRangeActive = 1;
    }

    /* Fullscreen */
    if (pressed & g_cfg.backMask) {
        if (s_palRangeActive) {
            GPU_GP1 = gp1_fbRangeV(0xa3 - 120, 0xa3 + 120);
            s_palRangeActive = 0;
        }
        s_palRangePending = 0;
        s_active = 0;
        if (sfxSlide) sfxSlide();
        drawMenu(chain, font);
        return true;
    }

    if (pressed & BUTTON_MASK_L1) {
        s_pattern = (uint8_t)((s_pattern + VT_PAT_COUNT - 1) % VT_PAT_COUNT);
        s_sub = (s_pattern == 5) ? s_colorIdx : 0;
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        s_flags &= (uint8_t)~VT_FLAG_OBJ_MANUAL;
        if (sfxClick) sfxClick();
    } else if (pressed & BUTTON_MASK_R1) {
        s_pattern = (uint8_t)((s_pattern + 1) % VT_PAT_COUNT);
        s_sub = (s_pattern == 5) ? s_colorIdx : 0;
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        s_flags &= (uint8_t)~VT_FLAG_OBJ_MANUAL;
        if (sfxClick) sfxClick();
    }

    if (pressed & (BUTTON_MASK_TRIANGLE | BUTTON_MASK_SELECT)) {
        if (s_hudMode == 1 || (s_hudMode == 0 && s_hudTimer > 0)) {
            s_hudMode = 2;
            s_hudTimer = 0;
        } else {
            s_hudMode = 1;
            s_hudTimer = 0;
        }
        if (sfxClick) sfxClick();
    }

    bool xUsedByPattern = (s_pattern == 0 || s_pattern == 3 || s_pattern == 4);
    if ((pressed & BUTTON_MASK_SQUARE) || (!xUsedByPattern && (pressed & g_cfg.openMask))) {
        if (s_pattern == 5) {
            s_colorIdx = (uint8_t)((s_colorIdx + 1) % 6);
            s_sub = s_colorIdx;
        } else {
            int sc = vtSubCount(s_pattern);
            s_sub = (uint8_t)((s_sub + 1) % sc);
        }
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        s_flags &= (uint8_t)~VT_FLAG_OBJ_MANUAL;
        if (sfxClick) sfxClick();
    }

    /* Acoes especificas de openMask (sempre descritas no HUD) */
    if (s_pattern == 0 && s_sub == 0 && (pressed & g_cfg.openMask)) {
        s_flags ^= VT_FLAG_GRID_GRAY;
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        if (sfxClick) sfxClick();
    } else if (s_pattern == 3 && s_sub <= 3 && (pressed & g_cfg.openMask)) {
        s_flags ^= VT_FLAG_ALT60;
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        if (sfxClick) sfxClick();
    } else if (s_pattern == 3 && s_sub == 4 && (pressed & g_cfg.openMask)) {
        s_convColor = (uint8_t)((s_convColor + 1) % 7);
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        if (sfxClick) sfxClick();
    } else if (s_pattern == 4 && s_sub <= 1 && (pressed & g_cfg.openMask)) {
        s_flags ^= VT_FLAG_OBJ_MANUAL;
        s_hudMode = 0;
        s_hudTimer = VT_HUD_AUTO_FR;
        if (sfxClick) sfxClick();
    }

    /* Ajustes especificos do Overscan (por borda, estilo 240pTestSuite) */
    if (s_pattern == 0 && s_sub == 1) {
        if (pressed & BUTTON_MASK_UP) {
            s_ovEdge = (uint8_t)((s_ovEdge + 3) & 3);
            if (sfxClick) sfxClick();
        }
        if (pressed & BUTTON_MASK_DOWN) {
            s_ovEdge = (uint8_t)((s_ovEdge + 1) & 3);
            if (sfxClick) sfxClick();
        }
        bool decHold = (buttons & BUTTON_MASK_LEFT) != 0;
        bool incHold = (buttons & BUTTON_MASK_RIGHT) != 0;
        bool stepDec = (pressed & BUTTON_MASK_LEFT) != 0;
        bool stepInc = (pressed & BUTTON_MASK_RIGHT) != 0;
        if (decHold || incHold) {
            if (s_ovHold < 255) s_ovHold++;
            if (s_ovHold >= 15 && ((s_ovHold - 15) & 3) == 0) {
                if (decHold) stepDec = true;
                if (incHold) stepInc = true;
            }
        } else {
            s_ovHold = 0;
        }
        uint8_t *edgePtr = (s_ovEdge == 0) ? &s_ovT :
                           (s_ovEdge == 1) ? &s_ovB :
                           (s_ovEdge == 2) ? &s_ovL : &s_ovR;
        if (stepInc && *edgePtr < 32) (*edgePtr)++;
        if (stepDec && *edgePtr > 0)  (*edgePtr)--;
        if (pressed & g_cfg.openMask) {
            s_ovT = s_ovB = s_ovL = s_ovR = 0;
            if (sfxClick) sfxClick();
        }
    }

    switch (s_pattern) {
        case 0:
            if (s_sub == 0) drawGrid(chain);
            else            drawOverscan(chain, font);
            break;
        case 1:
            if (s_sub == 0)      drawSmpte(chain);
            else if (s_sub == 1) drawEbu(chain);
            else                 drawBars100(chain);
            break;
        case 2:
            if (s_sub == 0) drawPluge(chain);
            else            drawRamp(chain);
            break;
        case 3:
            if (s_sub == 0) {
                unsigned int u = ((s_flags & VT_FLAG_ALT60) && (s_frame & 1u)) ? 32u : 0u;
                drawChecker(chain, u, VT_TILE_VRAM_Y % 256);
            } else if (s_sub == 1) {
                unsigned int u = ((s_flags & VT_FLAG_ALT60) && (s_frame & 1u)) ? 48u : 16u;
                drawChecker(chain, u, VT_TILE_VRAM_Y % 256);
            } else if (s_sub == 2) {
                drawStripesH(chain);
            } else if (s_sub == 3) {
                drawStripesV(chain);
            } else {
                drawConvergence(chain);
            }
            break;
        case 4:
            if (s_sub == 0)      drawShadow(chain, buttons);
            else if (s_sub == 1) drawStripedSprite(chain, buttons);
            else                 drawScrollGrid(chain, pressed);
            break;
        default:
            drawSolidColors(chain);
            break;
    }

    if (s_hudMode == 0 && s_hudTimer > 0) {
        s_hudTimer--;
    }
    if (s_hudMode == 1 || (s_hudMode == 0 && s_hudTimer > 0)) {
        drawHud(chain, font);
    }

    return true;
}
