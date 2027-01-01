#include "pm_sputest.h"

#include <stdio.h>
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_ui.h"
#include "controller.h"
#include "psxproject/spu.h"
#include "psxproject/delay.h"
#include "ps1/registers.h"

#define SPUTEST_CH_MASK    0x000003FCu /* ch 2..9 (preserva ch 0=click e ch 1=slide) */
#define SPUTEST_CH_BASE    2
#define SPUTEST_NUM_VOICES 8
#define SPUTEST_ITEM_COUNT 5

/* Senoide ADPCM steady-state (2 blocos = 56 amostras = 32 B, loop continuo). */
static const uint8_t s_sineAdpcm[32] __attribute__((aligned(4))) = {
    0x13, 0x06, 0x44, 0x55, 0x55, 0x54, 0x45, 0x44,
    0x34, 0x23, 0x12, 0x00, 0xF0, 0xEE, 0xDE, 0xDC,
    0x13, 0x03, 0xBC, 0xBC, 0xBB, 0xBB, 0xBC, 0xCC,
    0xDD, 0xED, 0xFE, 0x0F, 0x11, 0x21, 0x33, 0x43
};

static const uint16_t s_toneHz[5]    = { 220u, 440u, 880u, 1000u, 2000u };
static const uint16_t s_tonePitch[5] = { 0x0478u, 0x08F1u, 0x11E1u, 0x1451u, 0x28A3u };
static const uint16_t s_chordPitch[8] = {
    0x0551u, 0x06B4u, 0x07F8u, 0x0AA0u,
    0x0D65u, 0x0FF0u, 0x1540u, 0x1AC8u
};

static uint32_t s_savedAllocPtr;
static uint16_t s_savedSpuCtrl;
static uint16_t s_savedMasterL;
static uint16_t s_savedMasterR;
static uint32_t s_sineAddr;

static uint8_t  s_cursor;
static uint8_t  s_activeRow;    /* 0..4 linha ativada */
static uint8_t  s_panMode;      /* 0=L, 1=R, 2=L+R, 3=Alt L/R */
static uint8_t  s_toneIdx;      /* 0..4 */
static uint8_t  s_noiseClk;     /* 0x18..0x3F */
static uint8_t  s_playing;
static uint8_t  s_playMode;     /* 0=tone, 1=sweep, 2=noise, 3=chord */
static uint8_t  s_altSide;      /* 0=L, 1=R */
static uint8_t  s_chordRelease;
static uint16_t s_sweepHz;      /* 110..2000 Hz */
static uint16_t s_altFrames;
static uint16_t s_chordFrames;

static inline RgbColor stRgb(uint8_t r, uint8_t g, uint8_t b) {
    RgbColor c = { r, g, b };
    return c;
}

typedef struct {
    const char *hdrOn;
    const char *hdrOff;
    const char *colTest;
    const char *colParam;
    const char *names[SPUTEST_ITEM_COUNT];
    const char *shortNames[SPUTEST_ITEM_COUNT];
    const char *desc[SPUTEST_ITEM_COUNT];
    const char *pan[4];
    const char *activePrefix;
    const char *stoppedWord;
    const char *arpeggioWord;
    const char *releaseWord;
    const char *statFmt;
    const char *playThis;
    const char *stopThis;
    const char *adjustRow;
    const char *muteAll;
    const char *backWord;
} SpuUiStrings;

static const SpuUiStrings s_ui[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        .hdrOn        = "TOCANDO",
        .hdrOff       = "PARADO",
        .colTest      = "TESTES INDEPENDENTES",
        .colParam     = "PAR\xc2""METRO",
        .names        = {
            "Teste de Canais L/R",
            "Tom Senoidal",
            "Varredura (Sweep)",
            "Ru\xed""do Branco",
            "ADSR + 8 Vozes"
        },
        .shortNames   = {
            "Canais L/R",
            "Tom Senoidal",
            "Varredura",
            "Ru\xed""do Branco",
            "ADSR 8 Vozes"
        },
        .desc         = {
            "Isola L, R, Est\xe9""reo ou alterna L/R",
            "Gera tom cont\xed""nuo na frequ\xea""ncia escolhida",
            "Varre continuamente de 110 Hz a 2000 Hz",
            "Ru\xed""do branco SPU (ajuste o clock \x88 \x89)",
            "Arpejo ADSR em 8 vozes com pan L \x87 R"
        },
        .pan          = { "Esq. (L)", "Dir. (R)", "Est\xe9""reo", "Alt. L/R" },
        .activePrefix = "Ativo: ",
        .stoppedWord  = "Parado",
        .arpeggioWord = "Arpejo",
        .releaseWord  = "Release",
        .statFmt      = "Sa\xed""da: %-3s  Vozes: %d/8  STAT: 0x%04X",
        .playThis     = "Tocar este teste",
        .stopThis     = "Parar este teste",
        .adjustRow    = "Ajustar linha",
        .muteAll      = "Silenciar tudo",
        .backWord     = "Voltar"
    },
    /* 1: EN */
    {
        .hdrOn        = "PLAYING",
        .hdrOff       = "STOPPED",
        .colTest      = "INDEPENDENT TESTS",
        .colParam     = "PARAM",
        .names        = {
            "L/R Channel Test",
            "Sine Tone",
            "Freq. Sweep",
            "White Noise",
            "ADSR + 8 Voices"
        },
        .shortNames   = {
            "L/R Channels",
            "Sine Tone",
            "Sweep",
            "White Noise",
            "ADSR 8 Voices"
        },
        .desc         = {
            "Isolates L, R, Stereo or alternates L/R",
            "Generates a continuous sine wave tone",
            "Continuously sweeps 110 Hz to 2000 Hz",
            "SPU white noise (adjust clock \x88 \x89)",
            "8-voice ADSR arpeggio panning L \x87 R"
        },
        .pan          = { "Left (L)", "Right (R)", "Stereo", "Alt L/R" },
        .activePrefix = "Active: ",
        .stoppedWord  = "Stopped",
        .arpeggioWord = "Arpeggio",
        .releaseWord  = "Release",
        .statFmt      = "Out: %-3s   Voices: %d/8  STAT: 0x%04X",
        .playThis     = "Play this test",
        .stopThis     = "Stop this test",
        .adjustRow    = "Adjust row",
        .muteAll      = "Mute all",
        .backWord     = "Back"
    },
    /* 2: DE */
    {
        .hdrOn        = "AKTIV",
        .hdrOff       = "GESTOPPT",
        .colTest      = "EINZELTESTS",
        .colParam     = "WERT",
        .names        = {
            "L/R-Kanaltest",
            "Sinuston",
            "Frequenz-Sweep",
            "Wei\xdf""es Rauschen",
            "ADSR + 8 Stimmen"
        },
        .shortNames   = {
            "L/R-Kan\xe4""le",
            "Sinuston",
            "Sweep",
            "Rauschen",
            "ADSR 8 St."
        },
        .desc         = {
            "Isoliert L, R, Stereo oder wechselt L/R",
            "Erzeugt einen dauerhaften Sinuston",
            "Durchl\xe4""uft 110 Hz bis 2000 Hz stetig",
            "SPU-Rauschen (Takt mit \x88 \x89 \xe4""ndern)",
            "8-Stimmen-ADSR-Arpeggio von L nach R"
        },
        .pan          = { "Links (L)", "Rechts (R)", "Stereo", "Alt L/R" },
        .activePrefix = "Aktiv: ",
        .stoppedWord  = "Gestoppt",
        .arpeggioWord = "Arpeggio",
        .releaseWord  = "Release",
        .statFmt      = "Ausg: %-3s  Stimmen: %d/8  STAT: 0x%04X",
        .playThis     = "Test starten",
        .stopThis     = "Test stoppen",
        .adjustRow    = "Zeile \xe4""ndern",
        .muteAll      = "Alles stumm",
        .backWord     = "Zur\xfc""ck"
    },
    /* 3: ES */
    {
        .hdrOn        = "ACTIVO",
        .hdrOff       = "PARADO",
        .colTest      = "PRUEBAS INDEPENDIENTES",
        .colParam     = "PAR\xc1""METRO",
        .names        = {
            "Prueba Canales L/R",
            "Tono Senoidal",
            "Barrido (Sweep)",
            "Ruido Blanco",
            "ADSR + 8 Voces"
        },
        .shortNames   = {
            "Canales L/R",
            "Tono Senoidal",
            "Barrido",
            "Ruido Blanco",
            "ADSR 8 Voces"
        },
        .desc         = {
            "A\xed""sla L, R, Est\xe9""reo o alterna L/R",
            "Genera un tono senoidal continuo",
            "Barre continuamente de 110 a 2000 Hz",
            "Ruido blanco SPU (ajusta reloj \x88 \x89)",
            "Arpegio ADSR de 8 voces de L a R"
        },
        .pan          = { "Izq. (L)", "Der. (R)", "Est\xe9""reo", "Alt. L/R" },
        .activePrefix = "Activo: ",
        .stoppedWord  = "Parado",
        .arpeggioWord = "Arpegio",
        .releaseWord  = "Release",
        .statFmt      = "Sal: %-3s   Voces: %d/8  STAT: 0x%04X",
        .playThis     = "Probar este",
        .stopThis     = "Parar prueba",
        .adjustRow    = "Ajustar l\xed""nea",
        .muteAll      = "Silenciar todo",
        .backWord     = "Volver"
    },
    /* 4: FR */
    {
        .hdrOn        = "ACTIF",
        .hdrOff       = "ARR\xca""T\xc9",
        .colTest      = "TESTS IND\xc9""PENDANTS",
        .colParam     = "PARAM",
        .names        = {
            "Test Canaux L/R",
            "Onde Sinuso\xef""dale",
            "Balayage (Sweep)",
            "Bruit Blanc",
            "ADSR + 8 Voix"
        },
        .shortNames   = {
            "Canaux L/R",
            "Sinuso\xef""dale",
            "Balayage",
            "Bruit Blanc",
            "ADSR 8 Voix"
        },
        .desc         = {
            "Isole G, D, St\xe9""r\xe9""o ou alterne L/R",
            "G\xe9""n\xe8""re un ton sinuso\xef""dal continu",
            "Balayage continu de 110 \xe0 2000 Hz",
            "Bruit blanc SPU (horloge \x88 \x89)",
            "Arp\xe8""ge ADSR 8 voix en pan L \x87 R"
        },
        .pan          = { "Gauche(L)", "Droite(R)", "St\xe9""r\xe9""o", "Alt L/R" },
        .activePrefix = "Actif: ",
        .stoppedWord  = "Arr\xea""t\xe9",
        .arpeggioWord = "Arp\xe8""ge",
        .releaseWord  = "Release",
        .statFmt      = "Sort: %-3s  Voix: %d/8  STAT: 0x%04X",
        .playThis     = "Lancer ce test",
        .stopThis     = "Arr\xea""ter ce test",
        .adjustRow    = "R\xe9""gler ligne",
        .muteAll      = "Tout couper",
        .backWord     = "Retour"
    },
    /* 5: IT */
    {
        .hdrOn        = "ATTIVO",
        .hdrOff       = "FERMO",
        .colTest      = "TEST INDIPENDENTI",
        .colParam     = "PARAM",
        .names        = {
            "Test Canali L/R",
            "Tono Sinusoidale",
            "Sweep Frequenza",
            "Rumore Bianco",
            "ADSR + 8 Voci"
        },
        .shortNames   = {
            "Canali L/R",
            "Sinusoidale",
            "Sweep",
            "Rum. Bianco",
            "ADSR 8 Voci"
        },
        .desc         = {
            "Isola L, R, Stereo o alterna L/R",
            "Genera un tono sinusoidale continuo",
            "Sweep continuo da 110 Hz a 2000 Hz",
            "Rumore bianco SPU (clock \x88 \x89)",
            "Arpeggio ADSR 8 voci con pan L \x87 R"
        },
        .pan          = { "Sin. (L)", "Des. (R)", "Stereo", "Alt L/R" },
        .activePrefix = "Attivo: ",
        .stoppedWord  = "Fermo",
        .arpeggioWord = "Arpeggio",
        .releaseWord  = "Release",
        .statFmt      = "Usc: %-3s   Voci: %d/8  STAT: 0x%04X",
        .playThis     = "Avvia test",
        .stopThis     = "Ferma test",
        .adjustRow    = "Regola riga",
        .muteAll      = "Silenzia tutto",
        .backWord     = "Indietro"
    },
    /* 6: NL */
    {
        .hdrOn        = "SPEELT",
        .hdrOff       = "GESTOPT",
        .colTest      = "LOSSE TESTS",
        .colParam     = "PARAM",
        .names        = {
            "Kanaaltest L/R",
            "Sinustoon",
            "Frequentiesweep",
            "Witte ruis",
            "ADSR + 8 stemmen"
        },
        .shortNames   = {
            "Kanalen L/R",
            "Sinustoon",
            "Sweep",
            "Witte ruis",
            "ADSR 8 stemmen"
        },
        .desc         = {
            "Links, rechts, stereo of afwisselend",
            "Doorlopende sinustoon",
            "Herhaalde sweep van 110 tot 2000 Hz",
            "Witte ruis via SPU (klok \x88 \x89)",
            "8-stemmig ADSR-arpeggio van L \x87 R"
        },
        .pan          = { "Links (L)", "Rechts (R)", "Stereo", "Om en om" },
        .activePrefix = "Actief: ",
        .stoppedWord  = "Gestopt",
        .arpeggioWord = "Arpeggio",
        .releaseWord  = "Release",
        .statFmt      = "Uit: %-3s   Stemmen: %d/8  STAT: 0x%04X",
        .playThis     = "Start test",
        .stopThis     = "Stop test",
        .adjustRow    = "Rij wijzigen",
        .muteAll      = "Alles dempen",
        .backWord     = "Terug"
    }
};

static void stPrintCol(DMAChain *chain, const TextureInfo *font,
                       int x, int y, const char *str, int maxX, RgbColor col) {
    RgbColor prev = g_cfg.text;
    g_cfg.text = col;
    pmPrintString(chain, font, x, y, str, maxX);
    g_cfg.text = prev;
}

static uint16_t hzToPitch(uint32_t hz) {
    return (uint16_t)((hz * 56u * 4096u + 22050u) / 44100u);
}

static void spuKeyOn(uint32_t mask) {
    SPU_FLAG_ON1 = (uint16_t)(mask & 0xFFFFu);
    SPU_FLAG_ON2 = (uint16_t)((mask >> 16) & 0xFFFFu);
    delayMicroseconds(50); /* > 2 ciclos de 44.1 kHz para captura segura do KEY_ON */
}

static void spuKeyOff(uint32_t mask) {
    SPU_FLAG_OFF1 = (uint16_t)(mask & 0xFFFFu);
    SPU_FLAG_OFF2 = (uint16_t)((mask >> 16) & 0xFFFFu);
}

static void spuApplyNoiseClk(uint8_t clk) {
    uint16_t ctrl = SPU_CTRL & ~(uint16_t)(SPU_CTRL_XFER_BITMASK | (0x3Fu << 8));
    SPU_CTRL = (uint16_t)(ctrl | ((uint16_t)(clk & 0x3Fu) << 8) |
                          SPU_CTRL_ENABLE | SPU_CTRL_UNMUTE);
}

static void spuSetPan(int ch, int pan) {
    uint16_t vol = (uint16_t)(MAX_VOLUME & 0x3FFFu);
    uint16_t l = vol;
    uint16_t r = vol;
    if (pan == 0)      { l = vol; r = 0; }
    else if (pan == 1) { l = 0;   r = vol; }
    SPU_CH_VOL_L(ch) = l;
    SPU_CH_VOL_R(ch) = r;
}

static void spuStopTestVoices(void) {
    SPU_FLAG_NOISE1 &= (uint16_t)~SPUTEST_CH_MASK;
    SPU_FLAG_FM1    &= (uint16_t)~SPUTEST_CH_MASK;
    SPU_FLAG_REVERB1 &= (uint16_t)~SPUTEST_CH_MASK;
    stopChannels(SPUTEST_CH_MASK);
    delayMicroseconds(150);
    s_playing = 0;
    s_chordRelease = 0;
    s_chordFrames = 0;
}

static void spuStartTone(void) {
    int ch = SPUTEST_CH_BASE;
    uint16_t addr8 = (uint16_t)(s_sineAddr / 8u);
    spuStopTestVoices();
    SPU_CH_ADDR(ch)      = addr8;
    SPU_CH_LOOP_ADDR(ch) = addr8;
    SPU_CH_FREQ(ch)      = s_tonePitch[s_toneIdx];
    SPU_CH_ADSR1(ch)     = 0x00FFu;
    SPU_CH_ADSR2(ch)     = 0x0008u;
    s_altSide = 0;
    s_altFrames = 0;
    spuSetPan(ch, (s_panMode == 3) ? 0 : s_panMode);
    spuKeyOn(1u << ch);
    s_playing = 1;
    s_playMode = 0;
}

static void spuStartSweep(void) {
    int ch = SPUTEST_CH_BASE;
    uint16_t addr8 = (uint16_t)(s_sineAddr / 8u);
    spuStopTestVoices();
    s_sweepHz = 110u;
    SPU_CH_ADDR(ch)      = addr8;
    SPU_CH_LOOP_ADDR(ch) = addr8;
    SPU_CH_FREQ(ch)      = hzToPitch(s_sweepHz);
    SPU_CH_ADSR1(ch)     = 0x00FFu;
    SPU_CH_ADSR2(ch)     = 0x0008u;
    s_altSide = 0;
    s_altFrames = 0;
    spuSetPan(ch, (s_panMode == 3) ? 0 : s_panMode);
    spuKeyOn(1u << ch);
    s_playing = 1;
    s_playMode = 1;
}

static void spuStartNoise(void) {
    int ch = SPUTEST_CH_BASE;
    uint16_t addr8 = (uint16_t)(s_sineAddr / 8u);
    spuStopTestVoices();
    /* Carregar endereco ADPCM valido antes do KEY_ON evita End+Mute em PU-8 early. */
    SPU_CH_ADDR(ch)      = addr8;
    SPU_CH_LOOP_ADDR(ch) = addr8;
    SPU_CH_FREQ(ch)      = 0x1000u;
    SPU_CH_ADSR1(ch)     = 0x00FFu;
    SPU_CH_ADSR2(ch)     = 0x0008u;
    s_altSide = 0;
    s_altFrames = 0;
    spuSetPan(ch, (s_panMode == 3) ? 0 : s_panMode);
    spuApplyNoiseClk(s_noiseClk);
    SPU_FLAG_NOISE1 |= (uint16_t)(1u << ch);
    spuKeyOn(1u << ch);
    s_playing = 1;
    s_playMode = 2;
}

static void spuStartChord(void) {
    uint16_t addr8 = (uint16_t)(s_sineAddr / 8u);
    spuStopTestVoices();
    s_chordFrames = 0;
    s_chordRelease = 0;
    /* Dispara a primeira voz imediatamente; as demais entram escalonadas em arpejo. */
    for (int i = 0; i < SPUTEST_NUM_VOICES; i++) {
        int ch = SPUTEST_CH_BASE + i;
        uint16_t l = (uint16_t)(((uint32_t)(MAX_VOLUME & 0x3FFFu) * (uint32_t)(7 - i)) / 7u);
        uint16_t r = (uint16_t)(((uint32_t)(MAX_VOLUME & 0x3FFFu) * (uint32_t)i) / 7u);
        SPU_CH_ADDR(ch)      = addr8;
        SPU_CH_LOOP_ADDR(ch) = addr8;
        SPU_CH_FREQ(ch)      = s_chordPitch[i];
        SPU_CH_ADSR1(ch)     = 0x2458u;
        SPU_CH_ADSR2(ch)     = 0x4E2Au;
        SPU_CH_VOL_L(ch)     = l;
        SPU_CH_VOL_R(ch)     = r;
    }
    spuKeyOn(1u << SPUTEST_CH_BASE);
    s_playing = 1;
    s_playMode = 3;
}

static void spuUpdatePlayback(void) {
    if (!s_playing) return;

    if (s_playMode != 3 && s_panMode == 3) {
        if (++s_altFrames >= 60u) {
            s_altFrames = 0;
            s_altSide ^= 1u;
            spuSetPan(SPUTEST_CH_BASE, s_altSide);
        }
    }
    if (s_playMode == 1) {
        s_sweepHz = (uint16_t)(s_sweepHz + 12u);
        if (s_sweepHz > 2000u) s_sweepHz = 110u;
        SPU_CH_FREQ(SPUTEST_CH_BASE) = hzToPitch(s_sweepHz);
    } else if (s_playMode == 3) {
        s_chordFrames++;
        /* Arpejo: 1 nova voz a cada 8 frames ate completar as 8 vozes. */
        if (!s_chordRelease && s_chordFrames < 64u && (s_chordFrames % 8u) == 0u) {
            int idx = (int)(s_chordFrames / 8u);
            if (idx >= 1 && idx < SPUTEST_NUM_VOICES) {
                spuKeyOn(1u << (SPUTEST_CH_BASE + idx));
            }
        }
        if (!s_chordRelease && s_chordFrames >= 90u) {
            spuKeyOff(SPUTEST_CH_MASK);
            s_chordRelease = 1;
        }
        if (s_chordRelease && s_chordFrames >= 165u) {
            spuStopTestVoices();
        }
    }
}

void pmSpuTestEnter(void) {
    s_savedAllocPtr = spuAllocPtr;
    s_savedSpuCtrl  = SPU_CTRL;
    s_savedMasterL  = SPU_MASTER_VOL_L;
    s_savedMasterR  = SPU_MASTER_VOL_R;

    s_sineAddr = (spuAllocPtr + 15u) & ~15u;
    upload(s_sineAddr, s_sineAdpcm, sizeof(s_sineAdpcm), true);
    delayMicroseconds(100);
    SPU_CTRL = (uint16_t)((SPU_CTRL & ~(uint16_t)SPU_CTRL_XFER_BITMASK) |
                          SPU_CTRL_ENABLE | SPU_CTRL_UNMUTE);
    for (int i = 0; i < 1000; i++) {
        if ((SPU_STAT & SPU_STAT_XFER_BITMASK) == 0u) break;
        delayMicroseconds(10);
    }
    spuAllocPtr = s_sineAddr + sizeof(s_sineAdpcm);

    SPU_MASTER_VOL_L = (uint16_t)(MAX_VOLUME & 0x3FFFu);
    SPU_MASTER_VOL_R = (uint16_t)(MAX_VOLUME & 0x3FFFu);

    s_cursor = 0;
    s_activeRow = 0;
    s_panMode = 2;
    s_toneIdx = 1;
    s_noiseClk = 0x2Cu;
    s_playing = 0;
    s_playMode = 0;
    s_altSide = 0;
    s_altFrames = 0;
    s_sweepHz = 110u;
    s_chordFrames = 0;
    s_chordRelease = 0;
}

void pmSpuTestLeave(void) {
    stopChannels(SPUTEST_CH_MASK);
    delayMicroseconds(150);

    SPU_FLAG_NOISE1  = 0;
    SPU_FLAG_NOISE2  = 0;
    SPU_FLAG_FM1     = 0;
    SPU_FLAG_FM2     = 0;
    SPU_FLAG_REVERB1 = 0;
    SPU_FLAG_REVERB2 = 0;

    uint16_t target = (uint16_t)((s_savedSpuCtrl & ~(uint16_t)SPU_CTRL_XFER_BITMASK) |
                                 SPU_CTRL_ENABLE | SPU_CTRL_UNMUTE);
    SPU_CTRL = target;
    for (int i = 0; i < 1000; i++) {
        if ((SPU_STAT & 0x3Fu) == (target & 0x3Fu)) break;
        delayMicroseconds(10);
    }

    SPU_MASTER_VOL_L = s_savedMasterL;
    SPU_MASTER_VOL_R = s_savedMasterR;
    spuAllocPtr = s_savedAllocPtr;
    s_playing = 0;
}

bool pmSpuTestIsPlaying(void) {
    return s_playing != 0;
}

static void drawPanel(DMAChain *chain, const TextureInfo *font) {
    const int boxX = 14;
    const int boxY = 10;
    const int boxW = 292;
    const int boxH = 220;
    const SpuUiStrings *ui = &s_ui[pmLangIndex6()];

    bool lightBg = ((uint16_t)g_cfg.filelist.r +
                    (uint16_t)g_cfg.filelist.g +
                    (uint16_t)g_cfg.filelist.b) > 384u;
    RgbColor badgeOnBg    = lightBg ? stRgb(24, 136, 56)  : stRgb(32, 168, 72);
    RgbColor badgeOnFg    = stRgb(255, 255, 255);
    RgbColor badgeOffBg   = lightBg ? stRgb(158, 160, 154): stRgb(36, 42, 72);
    RgbColor badgeOffFg   = lightBg ? stRgb(48, 50, 48)   : stRgb(176, 184, 212);
    RgbColor rowOnTint    = lightBg ? stRgb(166, 206, 174): stRgb(20, 68, 42);
    RgbColor subTextCol   = lightBg ? stRgb(68, 72, 68)   : stRgb(172, 192, 232);
    RgbColor descBg       = lightBg ? stRgb(176, 178, 172): stRgb(16, 20, 46);
    RgbColor activeTxtCol = lightBg ? stRgb(16, 108, 44)  : stRgb(112, 240, 144);
    RgbColor barBg        = lightBg ? stRgb(148, 150, 144): stRgb(20, 20, 28);
    RgbColor barFg        = lightBg ? stRgb(28, 144, 62)  : stRgb(64, 216, 96);

    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);

    /* Cabecalho com titulo e pilula global de status */
    pmPrintString(chain, font, boxX + 8, boxY + 4, g_lang->spuTest, boxX + 210);
    const char *hdrBadge = s_playing ? ui->hdrOn : ui->hdrOff;
    int htw = pmMeasureString(hdrBadge);
    int hbw = htw + 8;
    int hbx = boxX + boxW - hbw - 8;
    pmDrawSolidRect(chain, hbx, boxY + 3, hbw, 12, s_playing ? badgeOnBg : badgeOffBg);
    stPrintCol(chain, font, hbx + 4, boxY + 4, hdrBadge, hbx + hbw,
               s_playing ? badgeOnFg : badgeOffFg);
    pmDrawSolidRect(chain, boxX + 6, 28, boxW - 12, 1, g_cfg.frame);

    /* Cabecalho das colunas */
    stPrintCol(chain, font, boxX + 10, 31, ui->colTest, boxX + 200, subTextCol);
    int cpw = pmMeasureString(ui->colParam);
    stPrintCol(chain, font, boxX + boxW - cpw - 10, 31, ui->colParam,
               boxX + boxW - 6, subTextCol);

    /* 5 testes independentes com badge [ON] na linha que esta tocando */
    char valBuf[32];
    int onW = pmMeasureString("ON");
    for (int i = 0; i < SPUTEST_ITEM_COUNT; i++) {
        int rowY = 44 + i * 15;
        bool isActive = (s_playing != 0) && (s_activeRow == (uint8_t)i);
        bool isCursor = (s_cursor == (uint8_t)i);

        if (isCursor) {
            pmStepCursorAnimation();
            pmDrawSolidRect(chain, boxX + 6, rowY - 1, boxW - 12, 13, g_cfg.cursor);
        } else if (isActive) {
            pmDrawSolidRect(chain, boxX + 6, rowY - 1, boxW - 12, 13, rowOnTint);
        }

        if (isActive) {
            pmDrawSolidRect(chain, boxX + 6, rowY - 1, 2, 13, badgeOnBg);
            pmDrawSolidRect(chain, boxX + 10, rowY, 20, 11, badgeOnBg);
            stPrintCol(chain, font, boxX + 10 + (20 - onW) / 2, rowY,
                       "ON", boxX + 32, badgeOnFg);
        } else {
            pmDrawSolidRect(chain, boxX + 19, rowY + 4, 3, 3, g_cfg.frame);
        }

        pmPrintString(chain, font, boxX + 34, rowY, ui->names[i], boxX + 188);

        valBuf[0] = '\0';
        if (i == 0) {
            snprintf(valBuf, sizeof(valBuf), "\x88 %s \x89", ui->pan[s_panMode]);
        } else if (i == 1) {
            snprintf(valBuf, sizeof(valBuf), "\x88 %u Hz \x89", (unsigned)s_toneHz[s_toneIdx]);
        } else if (i == 2) {
            if (s_playing && s_playMode == 1) {
                snprintf(valBuf, sizeof(valBuf), "%u Hz", (unsigned)s_sweepHz);
            } else {
                snprintf(valBuf, sizeof(valBuf), "110-2000 Hz");
            }
        } else if (i == 3) {
            snprintf(valBuf, sizeof(valBuf), "\x88 0x%02X \x89", (unsigned)s_noiseClk);
        } else if (i == 4) {
            if (s_playing && s_playMode == 3) {
                snprintf(valBuf, sizeof(valBuf), "%s",
                         s_chordRelease ? ui->releaseWord : ui->arpeggioWord);
            } else {
                snprintf(valBuf, sizeof(valBuf), "Ch 2..9");
            }
        }
        if (valBuf[0]) {
            int vw = pmMeasureString(valBuf);
            pmPrintString(chain, font, boxX + boxW - vw - 10, rowY, valBuf, boxX + boxW - 6);
        }
    }

    /* Faixa de descricao contextual (1 linha) do teste sob o cursor */
    pmDrawSolidRect(chain, boxX + 6, 120, boxW - 12, 15, descBg);
    stPrintCol(chain, font, boxX + 10, 122, ui->desc[s_cursor], boxX + boxW - 8, subTextCol);

    /* Divisoria e bloco de status / telemetria */
    pmDrawSolidRect(chain, boxX + 6, 138, boxW - 12, 1, g_cfg.frame);

    int activeVoices = 0;
    for (int i = 0; i < SPUTEST_NUM_VOICES; i++) {
        if (SPU_CH_ADSR_VOL(SPUTEST_CH_BASE + i) > 0) activeVoices++;
    }
    const char *lrActive = (!s_playing) ? "--" :
        (s_playMode == 3) ? "L+R" :
        (s_panMode == 0) ? "L" :
        (s_panMode == 1) ? "R" :
        (s_panMode == 3) ? (s_altSide ? "R" : "L") : "L+R";

    char actLine[64];
    if (!s_playing) {
        snprintf(actLine, sizeof(actLine), "%s%s", ui->activePrefix, ui->stoppedWord);
        stPrintCol(chain, font, boxX + 10, 142, actLine, boxX + boxW - 8, subTextCol);
    } else {
        if (s_activeRow == 0) {
            snprintf(actLine, sizeof(actLine), "%s%s (%s, %u Hz)",
                     ui->activePrefix, ui->shortNames[0],
                     ui->pan[s_panMode], (unsigned)s_toneHz[s_toneIdx]);
        } else if (s_activeRow == 1) {
            snprintf(actLine, sizeof(actLine), "%s%s (%u Hz, %s)",
                     ui->activePrefix, ui->shortNames[1],
                     (unsigned)s_toneHz[s_toneIdx], lrActive);
        } else if (s_activeRow == 2) {
            snprintf(actLine, sizeof(actLine), "%s%s (%u Hz, %s)",
                     ui->activePrefix, ui->shortNames[2],
                     (unsigned)s_sweepHz, lrActive);
        } else if (s_activeRow == 3) {
            snprintf(actLine, sizeof(actLine), "%s%s (0x%02X, %s)",
                     ui->activePrefix, ui->shortNames[3],
                     (unsigned)s_noiseClk, lrActive);
        } else {
            snprintf(actLine, sizeof(actLine), "%s%s (%s)",
                     ui->activePrefix, ui->shortNames[4],
                     s_chordRelease ? ui->releaseWord : ui->arpeggioWord);
        }
        stPrintCol(chain, font, boxX + 10, 142, actLine, boxX + boxW - 8, activeTxtCol);
    }

    char statLine[64];
    snprintf(statLine, sizeof(statLine), ui->statFmt,
             lrActive, activeVoices, (unsigned)SPU_STAT);
    pmPrintString(chain, font, boxX + 10, 155, statLine, boxX + boxW - 8);

    /* 8 barras de envelope ADSR ao vivo */
    int barTop = 169;
    int barH = 16;
    for (int i = 0; i < SPUTEST_NUM_VOICES; i++) {
        int bx = boxX + 18 + i * 32;
        uint16_t raw = SPU_CH_ADSR_VOL(SPUTEST_CH_BASE + i);
        int fill = (int)(((uint32_t)raw * (uint32_t)barH + 0x3FFFu) >> 15);
        if (fill > barH) fill = barH;
        pmDrawSolidRect(chain, bx, barTop, 26, barH, barBg);
        if (fill > 0) {
            pmDrawSolidRect(chain, bx, barTop + barH - fill, 26, fill, barFg);
        }
        char lbl[4];
        snprintf(lbl, sizeof(lbl), "%d", SPUTEST_CH_BASE + i);
        int lw = pmMeasureString(lbl);
        pmPrintString(chain, font, bx + (26 - lw) / 2, barTop + barH + 1, lbl, bx + 28);
    }

    /* Rodape de 2 linhas sem ambiguidade */
    pmDrawSolidRect(chain, boxX + 6, 199, boxW - 12, 1, g_cfg.frame);
    bool cursorIsActive = (s_playing != 0) && (s_cursor == s_activeRow);
    bool hasParam = (s_cursor == 0 || s_cursor == 1 || s_cursor == 3);
    char foot1[80];
    if (hasParam) {
        snprintf(foot1, sizeof(foot1), "%c %s   \x88 \x89 %s",
                 (char)g_cfg.openGlyph,
                 cursorIsActive ? ui->stopThis : ui->playThis,
                 ui->adjustRow);
    } else {
        snprintf(foot1, sizeof(foot1), "%c %s",
                 (char)g_cfg.openGlyph,
                 cursorIsActive ? ui->stopThis : ui->playThis);
    }
    int f1w = pmMeasureString(foot1);
    int f1x = boxX + (boxW - f1w) / 2;
    if (f1x < boxX + 6) f1x = boxX + 6;
    pmPrintString(chain, font, f1x, 202, foot1, boxX + boxW - 6);

    char foot2[64];
    snprintf(foot2, sizeof(foot2), "\x90 %s    %c %s",
             ui->muteAll, (char)g_cfg.backGlyph, ui->backWord);
    int f2w = pmMeasureString(foot2);
    int f2x = boxX + (boxW - f2w) / 2;
    if (f2x < boxX + 6) f2x = boxX + 6;
    pmPrintString(chain, font, f2x, 215, foot2, boxX + boxW - 6);
}

bool pmSpuTestDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                            uint16_t buttons, uint16_t prevButtons,
                            void (*sfxClick)(void), void (*sfxSlide)(void)) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);

    if (pressed & g_cfg.backMask) {
        spuStopTestVoices();
        if (sfxSlide) sfxSlide();
        return false;
    }

    if (pressed & BUTTON_MASK_UP) {
        s_cursor = (uint8_t)((s_cursor + SPUTEST_ITEM_COUNT - 1) % SPUTEST_ITEM_COUNT);
        if (sfxClick) sfxClick();
    } else if (pressed & BUTTON_MASK_DOWN) {
        s_cursor = (uint8_t)((s_cursor + 1) % SPUTEST_ITEM_COUNT);
        if (sfxClick) sfxClick();
    }

    if (pressed & (BUTTON_MASK_LEFT | BUTTON_MASK_RIGHT)) {
        int dir = (pressed & BUTTON_MASK_RIGHT) ? 1 : -1;
        if (s_cursor == 0) {
            s_panMode = (uint8_t)((s_panMode + 4 + dir) % 4);
            if (s_playing && s_playMode != 3) {
                spuSetPan(SPUTEST_CH_BASE, (s_panMode == 3) ? 0 : s_panMode);
                s_altSide = 0;
                s_altFrames = 0;
            } else {
                if (sfxClick) sfxClick();
            }
        } else if (s_cursor == 1) {
            s_toneIdx = (uint8_t)((s_toneIdx + 5 + dir) % 5);
            if (s_playing && s_playMode == 0) {
                SPU_CH_FREQ(SPUTEST_CH_BASE) = s_tonePitch[s_toneIdx];
            }
            if (!s_playing && sfxClick) sfxClick();
        } else if (s_cursor == 3) {
            int next = (int)s_noiseClk + dir;
            if (next < 0x18) next = 0x3F;
            if (next > 0x3F) next = 0x18;
            s_noiseClk = (uint8_t)next;
            if (s_playing && s_playMode == 2) {
                spuApplyNoiseClk(s_noiseClk);
            }
            if (!s_playing && sfxClick) sfxClick();
        }
    }

    if (pressed & BUTTON_MASK_SQUARE) {
        spuStopTestVoices();
        if (sfxClick) sfxClick();
    }

    if (pressed & g_cfg.openMask) {
        if (s_playing && s_activeRow == s_cursor) {
            spuStopTestVoices();
            if (sfxClick) sfxClick();
        } else {
            /* Nao disparar sfxClick() logo apos KEY_ON: sound_playOnChannel()
             * sobrescreve SPU_FLAG_ON1 com (1<<0) e mata o canal de teste! */
            s_activeRow = s_cursor;
            if (s_cursor <= 1)      spuStartTone();
            else if (s_cursor == 2) spuStartSweep();
            else if (s_cursor == 3) spuStartNoise();
            else                    spuStartChord();
        }
    }

    spuUpdatePlayback();
    drawPanel(chain, font);
    return true;
}
