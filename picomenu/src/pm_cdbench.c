#include "pm_cdbench.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pm_config.h"
#include "pm_lang.h"
#include "pm_ui.h"
#include "controller.h"
#include "psxproject/cdrom.h"
#include "psxproject/irq.h"
#include "psxproject/system.h"
#include "ps1/cdrom.h"
#include "ps1/registers.h"

#define BENCH_TIMER_HZ          4233600ULL
#define BENCH_SECTOR_SIZE       2048u
#define BENCH_SEQ1X_SECTORS     75u
#define BENCH_SEQ2X_SECTORS     150u
#define BENCH_STREAM_TIMEOUT_VB 240u
#define BENCH_SEEK_ITERS        8u

typedef enum {
    ST_IDLE = 0,
    ST_PVD,
    ST_SEQ1X,
    ST_SEQ2X,
    ST_SEEK_SHORT,
    ST_SEEK_LONG,
    ST_DONE
} BenchState;

static uint8_t   *s_buf = NULL;
static BenchState s_state = ST_IDLE;
static bool       s_fullMode = true;
static bool       s_memError = false;
static bool       s_hasResult = false;
static bool       s_timerActive = false;
static uint16_t   s_savedIrqMask = 0;

static uint32_t s_volSectors = 0;
static uint32_t s_maxSafeLba = 200u;

static uint32_t s_sub = 0;
static uint32_t s_streamTargetCur = 1u;
static uint32_t s_totalReads = 0;
static uint32_t s_errReads = 0;

static uint64_t s_ticks1x = 0;
static uint64_t s_bytes1x = 0;
static uint64_t s_ticks2x = 0;
static uint64_t s_bytes2x = 0;

static volatile bool     s_streamActive = false;
static volatile uint32_t s_streamTarget = 0;
static volatile uint32_t s_streamGot = 0;
static volatile uint64_t s_streamT0 = 0;
static volatile uint64_t s_streamT1 = 0;
static uint32_t          s_streamStartVb = 0;

static uint32_t s_seekShort[BENCH_SEEK_ITERS];
static uint32_t s_seekLong[BENCH_SEEK_ITERS];
static uint32_t s_seekShortCount = 0;
static uint32_t s_seekLongCount = 0;

static uint32_t s_kb1x = 0;
static uint32_t s_kb2x = 0;
static uint32_t s_shortAvg = 0, s_shortMin = 0, s_shortMax = 0;
static uint32_t s_longAvg = 0, s_longMin = 0, s_longMax = 0;

static inline RgbColor cbRgb(uint8_t r, uint8_t g, uint8_t b) {
    RgbColor c = { r, g, b };
    return c;
}

typedef struct {
    const char *outOfHeap;
    const char *isoBadgeFmt;
    const char *ready;
    const char *modeLbl;
    const char *modeFull;
    const char *modeQuick;
    const char *read1xFmt;
    const char *read1xDash;
    const char *read2xFmt;
    const char *seekShortFmt;
    const char *seekIsoFmt;
    const char *bufStream;
    const char *integrityOkFmt;
    const char *errorsFmt;
    const char *statusFail;
    const char *statusOk;
    const char *statusWarn;
    const char *statusReady;
    const char *refLine1;
    const char *refLine2;
    const char *runningFmt;
    const char *footIdleFmt;
} CdBenchStrings;

static const CdBenchStrings s_cbUi[PM_LANG_COUNT] = {
    /* 0: PT-BR */
    {
        "Mem\xf3""ria insuficiente (heap)", "ISO: %u set.", "Pronto",
        "Modo", "Completo (1x+2x+Seek)", "R\xe1""pido (2x+Seek)",
        "Leitura 1x: %3u KB/s (%u%%)", "Leitura 1x: --", "Leitura 2x: %3u KB/s (%u%%)",
        "Seek Curto (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "Seek ISO (16\x86\x87""fim): %u.%u ms (%u.%u/%u.%u)",
        "Buffer: 2 KB (streaming cont\xed""nuo)",
        "Integridade: OK (%u/%u)", "ERROS: %u/%u",
        "Status: Falha de leitura", "Status: OK / Saud\xe1""vel",
        "Status: Aten\xe7\xe3""o (abaixo do nominal)", "Status: Pronto para testar",
        "Ref. OK: 1x ~150 (>=140) | 2x ~300 (>=280) KB/s",
        "Seek: <=350 ms (ODE ~210-280 ms) | Erros: 0",
        "Testando... %u%%", "%c Iniciar   \x90 Modo   %c Voltar"
    },
    /* 1: EN */
    {
        "Out of heap memory", "ISO: %u sec.", "Ready",
        "Mode", "Full (1x+2x+Seek)", "Quick (2x+Seek)",
        "Read 1x: %3u KB/s (%u%%)", "Read 1x: --", "Read 2x: %3u KB/s (%u%%)",
        "Short Seek (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "ISO Seek (16\x86\x87""end): %u.%u ms (%u.%u/%u.%u)",
        "Buffer: 2 KB (continuous stream)",
        "Integrity: OK (%u/%u)", "ERRORS: %u/%u",
        "Status: Read failure", "Status: OK / Healthy",
        "Status: Warning (below nominal)", "Status: Ready to test",
        "Ref OK: 1x ~150 (>=140) | 2x ~300 (>=280) KB/s",
        "Seek: <=350 ms (ODE ~210-280 ms) | Errors: 0",
        "Running... %u%%", "%c Start     \x90 Mode   %c Back"
    },
    /* 2: DE */
    {
        "Zu wenig Heap-Speicher", "ISO: %u Sek.", "Bereit",
        "Modus", "Komplett (1x+2x+Seek)", "Schnell (2x+Seek)",
        "Lesen 1x: %3u KB/s (%u%%)", "Lesen 1x: --", "Lesen 2x: %3u KB/s (%u%%)",
        "Kurz-Seek (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "ISO-Seek (16\x86\x87""Ende): %u.%u ms (%u.%u/%u.%u)",
        "Puffer: 2 KB (Dauerstream)",
        "Integrit\xe4""t: OK (%u/%u)", "FEHLER: %u/%u",
        "Status: Lesefehler", "Status: OK / Gesund",
        "Status: Warnung (unter Sollwert)", "Status: Bereit zum Test",
        "Ref. OK: 1x ~150 (>=140) | 2x ~300 (>=280) KB/s",
        "Seek: <=350 ms (ODE ~210-280 ms) | Fehler: 0",
        "Teste... %u%%", "%c Start     \x90 Modus  %c Zur\xfc""ck"
    },
    /* 3: ES */
    {
        "Memoria heap insuficiente", "ISO: %u sec.", "Listo",
        "Modo", "Completo (1x+2x+Seek)", "R\xe1""pido (2x+Seek)",
        "Lectura 1x: %3u KB/s (%u%%)", "Lectura 1x: --", "Lectura 2x: %3u KB/s (%u%%)",
        "Seek Corto (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "Seek ISO (16\x86\x87""fin): %u.%u ms (%u.%u/%u.%u)",
        "B\xfa""fer: 2 KB (stream continuo)",
        "Integridad: OK (%u/%u)", "ERRORES: %u/%u",
        "Estado: Fallo de lectura", "Estado: OK / Saludable",
        "Estado: Aviso (bajo lo nominal)", "Estado: Listo para probar",
        "Ref. OK: 1x ~150 (>=140) | 2x ~300 (>=280) KB/s",
        "Seek: <=350 ms (ODE ~210-280 ms) | Errores: 0",
        "Probando... %u%%", "%c Iniciar   \x90 Modo   %c Volver"
    },
    /* 4: FR */
    {
        "M\xe9""moire heap insuffisante", "ISO: %u sec.", "Pr\xea""t",
        "Mode", "Complet (1x+2x+Seek)", "Rapide (2x+Seek)",
        "Lecture 1x: %3u Ko/s (%u%%)", "Lecture 1x: --", "Lecture 2x: %3u Ko/s (%u%%)",
        "Seek Court (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "Seek ISO (16\x86\x87""fin): %u.%u ms (%u.%u/%u.%u)",
        "Tampon: 2 Ko (flux continu)",
        "Int\xe9""grit\xe9"": OK (%u/%u)", "ERREURS: %u/%u",
        "Statut: \xc9""chec lecture", "Statut: OK / Sain",
        "Statut: Alerte (sous nominal)", "Statut: Pr\xea""t au test",
        "R\xe9""f. OK: 1x ~150 (>=140) | 2x ~300 (>=280) Ko/s",
        "Seek: <=350 ms (ODE ~210-280 ms) | Erreurs: 0",
        "Test... %u%%", "%c D\xe9""marrer  \x90 Mode   %c Retour"
    },
    /* 5: IT */
    {
        "Memoria heap insufficiente", "ISO: %u set.", "Pronto",
        "Modo", "Completo (1x+2x+Seek)", "Rapido (2x+Seek)",
        "Lettura 1x: %3u KB/s (%u%%)", "Lettura 1x: --", "Lettura 2x: %3u KB/s (%u%%)",
        "Seek Breve (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "Seek ISO (16\x86\x87""fine): %u.%u ms (%u.%u/%u.%u)",
        "Buffer: 2 KB (stream continuo)",
        "Integrit\xe0"": OK (%u/%u)", "ERRORI: %u/%u",
        "Stato: Errore lettura", "Stato: OK / Sano",
        "Stato: Avviso (sotto nominale)", "Stato: Pronto al test",
        "Rif. OK: 1x ~150 (>=140) | 2x ~300 (>=280) KB/s",
        "Seek: <=350 ms (ODE ~210-280 ms) | Errori: 0",
        "Test... %u%%", "%c Avvia     \x90 Modo   %c Indietro"
    },
    /* 6: NL */
    {
        "Te weinig geheugen", "ISO: %u sect.", "Gereed",
        "Modus", "Volledig (1x+2x+zoek)", "Snel (2x+zoek)",
        "Lezen 1x: %3u KB/s (%u%%)", "Lezen 1x: --", "Lezen 2x: %3u KB/s (%u%%)",
        "Kort (16\x86\x87""48): %u.%u ms (%u.%u/%u.%u)",
        "ISO (16\x86\x87""eind): %u.%u ms (%u.%u/%u.%u)",
        "Buffer: 2 KB (continu)",
        "Controle: OK (%u/%u)", "FOUTEN: %u/%u",
        "Status: leesfout", "Status: OK",
        "Let op: te langzaam", "Klaar voor de test",
        "Ref.: 1x ~150 (>=140) | 2x ~300 (>=280) KB/s",
        "Zoeken: <=350 ms (ODE ~210-280 ms) | Fouten: 0",
        "Bezig... %u%%", "%c Start     \x90 Modus   %c Terug"
    }
};

static const CdBenchStrings *cbLang(void) {
    return &s_cbUi[pmLangIndex6()];
}

static void cbPrintCol(DMAChain *chain, const TextureInfo *font,
                       int x, int y, const char *str, int maxX, RgbColor col) {
    RgbColor prev = g_cfg.text;
    g_cfg.text = col;
    pmPrintString(chain, font, x, y, str, maxX);
    g_cfg.text = prev;
}

static void benchTimerStart(void) {
    bool ie = disableInterrupts();
    s_savedIrqMask = IRQ_MASK;
    g_timer2Ext = 0;
    TIMER_VALUE(2) = 0;
    TIMER_CTRL(2) = TIMER_CTRL_PRESCALE | TIMER_CTRL_IRQ_ON_OVERFLOW;
    IRQ_MASK |= (uint16_t)(1u << IRQ_TIMER2);
    s_timerActive = true;
    if (ie) enableInterrupts();
}

static void benchTimerStop(void) {
    if (!s_timerActive) return;
    bool ie = disableInterrupts();
    IRQ_MASK = (uint16_t)((IRQ_MASK & ~(uint16_t)(1u << IRQ_TIMER2)) |
                          (s_savedIrqMask & (uint16_t)(1u << IRQ_TIMER2)));
    TIMER_CTRL(2) = 0;
    s_timerActive = false;
    if (ie) enableInterrupts();
}

static uint64_t benchTimerTicks(void) {
    uint32_t e1, e2;
    uint16_t lo;
    do {
        e1 = g_timer2Ext;
        lo = TIMER_VALUE(2);
        e2 = g_timer2Ext;
    } while (e1 != e2);
    return ((uint64_t)e1 << 16) | (uint64_t)lo;
}

static uint64_t benchTimerTicksIsr(void) {
    uint32_t ext = g_timer2Ext;
    uint16_t lo = TIMER_VALUE(2);
    if ((IRQ_STAT & (1u << IRQ_TIMER2)) && lo < 0x8000u) {
        ext++;
    }
    return ((uint64_t)ext << 16) | (uint64_t)lo;
}

static void benchDiscardInt1(void) {
    CDROM_ADDRESS = 0;
    CDROM_HCHPCTL = 0;
}

static void benchOnInt1(void) {
    if (!s_streamActive || s_buf == NULL || s_streamGot > s_streamTarget) {
        CDROM_ADDRESS = 0;
        CDROM_HCHPCTL = 0;
        return;
    }

    DMA_MADR(DMA_CDROM) = (uint32_t)s_buf;
    DMA_BCR(DMA_CDROM)  = BENCH_SECTOR_SIZE / 4u;
    DMA_CHCR(DMA_CDROM) = DMA_CHCR_ENABLE | DMA_CHCR_TRIGGER;
    for (int t = 0; (DMA_CHCR(DMA_CDROM) & DMA_CHCR_ENABLE) && t < 200000; t++) {
        __asm__ volatile("");
    }

    uint64_t now = benchTimerTicksIsr();
    if (s_streamGot == 0u) {
        /* 1o INT1 marca o fim do seek e inicio exato da janela de streaming */
        s_streamT0 = now;
        s_streamT1 = now;
        s_streamGot = 1u;
    } else {
        s_streamT1 = now;
        s_streamGot++;
    }
}

static void benchStreamStop(void) {
    bool ie = disableInterrupts();
    s_streamActive = false;
    g_cdromInt1Hook = benchDiscardInt1;
    CDROM_ADDRESS = 0;
    CDROM_HCHPCTL = 0;
    if (ie) enableInterrupts();

    issueCDROMCommand(CDROM_CMD_PAUSE, NULL, 0);
    waitForINT3();
    waitForINT2();

    ie = disableInterrupts();
    g_cdromInt1Hook = NULL;
    if (ie) enableInterrupts();
    cdromBusy = false;
}

static bool benchStreamStart(uint32_t startLba, uint32_t measureSectors, bool doubleSpeed) {
    uint8_t mode = doubleSpeed ? CDROM_MODE_SPEED_2X : 0u;
    CDROMMSF msf;
    cdrom_convertLBAToMSF(&msf, startLba);
    cdromBusy = true;

    issueCDROMCommand(CDROM_CMD_SETMODE, &mode, 1);
    waitForINT3();
    if (!waitingForInt5) {
        cdromBusy = false;
        s_errReads++;
        return false;
    }

    issueCDROMCommand(CDROM_CMD_SETLOC, (const uint8_t *)&msf, sizeof(msf));
    waitForINT3();
    if (!waitingForInt5) {
        cdromBusy = false;
        s_errReads++;
        return false;
    }

    bool ie = disableInterrupts();
    s_streamTarget = measureSectors;
    s_streamGot = 0;
    s_streamT0 = 0;
    s_streamT1 = 0;
    s_streamActive = true;
    g_cdromInt1Hook = benchOnInt1;
    if (ie) enableInterrupts();

    issueCDROMCommand(CDROM_CMD_READ_N, NULL, 0);
    waitForINT3();
    if (!waitingForInt5) {
        benchStreamStop();
        s_errReads++;
        return false;
    }

    s_streamStartVb = g_vblankCounter;
    return true;
}

static void cdRestore2xPaused(void) {
    uint8_t mode = CDROM_MODE_SPEED_2X;
    issueCDROMCommand(CDROM_CMD_SETMODE, &mode, 1);
    waitForINT3();
    issueCDROMCommand(CDROM_CMD_PAUSE, NULL, 0);
    waitForINT3();
    waitForINT2();
}

static void benchResetResults(void) {
    s_sub = 0;
    s_streamTargetCur = 1u;
    s_totalReads = 0;
    s_errReads = 0;
    s_ticks1x = 0;
    s_bytes1x = 0;
    s_ticks2x = 0;
    s_bytes2x = 0;
    s_seekShortCount = 0;
    s_seekLongCount = 0;
    s_kb1x = 0;
    s_kb2x = 0;
    s_shortAvg = s_shortMin = s_shortMax = 0;
    s_longAvg = s_longMin = s_longMax = 0;
    s_hasResult = false;
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t calcKbRate(uint32_t sectors, uint64_t ticks) {
    if (sectors == 0u || ticks == 0ULL) return 0u;
    return (uint32_t)(((uint64_t)sectors * 2ULL * BENCH_TIMER_HZ + (ticks / 2ULL)) / ticks);
}

static bool doRead(uint32_t lba, size_t sectors, bool dbl, uint64_t *ticksOut) {
    uint64_t t0 = benchTimerTicks();
    startCDROMRead(lba, s_buf, sectors, BENCH_SECTOR_SIZE, dbl, true);
    uint64_t t1 = benchTimerTicks();
    if (ticksOut) *ticksOut = (t1 >= t0) ? (t1 - t0) : 0ULL;
    s_totalReads++;
    if (!waitingForInt5) {
        s_errReads++;
        return false;
    }
    return true;
}

static void stepPvd(void) {
    if (doRead(16u, 1u, true, NULL) &&
        s_buf[1] == 'C' && s_buf[2] == 'D' && s_buf[3] == '0' &&
        s_buf[4] == '0' && s_buf[5] == '1') {
        s_volSectors = le32(&s_buf[80]);
        if (s_volSectors >= 64u && s_volSectors <= 450000u) {
            s_maxSafeLba = s_volSectors - 20u;
        } else {
            s_maxSafeLba = 200u;
        }
    } else {
        s_volSectors = 0;
        s_maxSafeLba = 200u;
    }
    s_sub = 0;
    s_state = s_fullMode ? ST_SEQ1X : ST_SEQ2X;
}

static void stepStreamPhase(bool dbl, uint32_t maxTarget,
                            uint64_t *ticksOut, uint64_t *bytesOut, uint32_t *kbOut,
                            BenchState nextState) {
    uint32_t avail = (s_maxSafeLba > 17u) ? (s_maxSafeLba - 17u) : 32u;
    uint32_t target = (avail < maxTarget) ? avail : maxTarget;
    if (target == 0u) target = 1u;
    s_streamTargetCur = target;

    if (!s_streamActive) {
        if (!benchStreamStart(16u, target, dbl)) {
            s_sub = 0;
            s_state = nextState;
        }
        return;
    }

    bool ie = disableInterrupts();
    uint32_t got = s_streamGot;
    uint64_t t0  = s_streamT0;
    uint64_t t1  = s_streamT1;
    if (ie) enableInterrupts();

    if (got > 1u) {
        uint32_t measured = got - 1u;
        if (measured > target) measured = target;
        if (t1 > t0) {
            *kbOut = calcKbRate(measured, t1 - t0);
        }
        s_sub = measured;
    } else {
        s_sub = 0;
    }

    bool done = (got > target);
    bool failed = (!waitingForInt5) ||
                  ((uint32_t)(g_vblankCounter - s_streamStartVb) >= BENCH_STREAM_TIMEOUT_VB);
    if (done || failed) {
        benchStreamStop();
        uint32_t gotSnap = s_streamGot;
        t0 = s_streamT0;
        t1 = s_streamT1;

        uint32_t measured = (gotSnap > 1u) ? (gotSnap - 1u) : 0u;
        if (measured > target) measured = target;
        s_totalReads += measured;
        if (failed || measured < target) {
            s_errReads++;
        }
        if (measured > 0u && t1 > t0) {
            uint64_t dt = t1 - t0;
            *ticksOut = dt;
            *bytesOut = (uint64_t)measured * BENCH_SECTOR_SIZE;
            *kbOut = calcKbRate(measured, dt);
        }
        s_sub = 0;
        s_state = nextState;
    }
}

static void stepSeekShort(void) {
    uint32_t lba = (s_sub & 1u) ? 48u : 16u;
    uint64_t ticks = 0;
    if (doRead(lba, 1u, true, &ticks) && s_seekShortCount < BENCH_SEEK_ITERS) {
        s_seekShort[s_seekShortCount++] =
            (uint32_t)((ticks * 10000ULL) / BENCH_TIMER_HZ);
    }
    s_sub++;
    if (s_sub >= BENCH_SEEK_ITERS) {
        s_sub = 0;
        s_state = ST_SEEK_LONG;
    }
}

static void stepSeekLong(void) {
    uint32_t lba = (s_sub & 1u) ? s_maxSafeLba : 16u;
    uint64_t ticks = 0;
    if (doRead(lba, 1u, true, &ticks) && s_seekLongCount < BENCH_SEEK_ITERS) {
        s_seekLong[s_seekLongCount++] =
            (uint32_t)((ticks * 10000ULL) / BENCH_TIMER_HZ);
    }
    s_sub++;
    if (s_sub >= BENCH_SEEK_ITERS) {
        s_sub = 0;
        s_state = ST_DONE;
    }
}

static void calcSeekStats(const uint32_t *arr, uint32_t n,
                          uint32_t *avgOut, uint32_t *minOut, uint32_t *maxOut) {
    if (n == 0) {
        *avgOut = *minOut = *maxOut = 0;
        return;
    }
    uint32_t sum = 0, mn = 0xFFFFFFFFu, mx = 0;
    for (uint32_t i = 0; i < n; i++) {
        sum += arr[i];
        if (arr[i] < mn) mn = arr[i];
        if (arr[i] > mx) mx = arr[i];
    }
    *avgOut = sum / n;
    *minOut = mn;
    *maxOut = mx;
}

static void computeStats(void) {
    s_kb1x = (s_ticks1x > 0ULL)
        ? (uint32_t)((s_bytes1x * BENCH_TIMER_HZ + (s_ticks1x * 512ULL)) / (s_ticks1x * 1024ULL))
        : 0u;
    s_kb2x = (s_ticks2x > 0ULL)
        ? (uint32_t)((s_bytes2x * BENCH_TIMER_HZ + (s_ticks2x * 512ULL)) / (s_ticks2x * 1024ULL))
        : 0u;
    calcSeekStats(s_seekShort, s_seekShortCount, &s_shortAvg, &s_shortMin, &s_shortMax);
    calcSeekStats(s_seekLong, s_seekLongCount, &s_longAvg, &s_longMin, &s_longMax);
    s_hasResult = true;
}

static void drawBar(DMAChain *chain, int x, int y, int w, int h,
                    uint32_t value, uint32_t nominal, RgbColor bg, RgbColor fill) {
    pmDrawSolidRect(chain, x, y, w, h, bg);
    uint32_t pct = (nominal > 0u) ? (value * 100u / nominal) : 0u;
    if (pct > 100u) pct = 100u;
    int fw = (int)((uint32_t)w * pct / 100u);
    if (fw > 0) pmDrawSolidRect(chain, x, y, fw, h, fill);
}

static RgbColor speedBarColor(uint32_t kb, uint32_t okMin, uint32_t warnMin,
                              RgbColor colOk, RgbColor colWarn, RgbColor colErr) {
    if (kb >= okMin)   return colOk;
    if (kb >= warnMin) return colWarn;
    return colErr;
}

void pmCdBenchEnter(void) {
    benchResetResults();
    s_state = ST_IDLE;
    s_memError = false;
    s_fullMode = true;
    s_volSectors = 0;
    s_maxSafeLba = 200u;

    if (s_buf == NULL) {
        s_buf = (uint8_t *)malloc(BENCH_SECTOR_SIZE);
        if (s_buf == NULL) {
            s_memError = true;
            return;
        }
    }
}

void pmCdBenchLeave(void) {
    if (cdromShellOpenSeen) {
        bool ie = disableInterrupts();
        s_streamActive = false;
        g_cdromInt1Hook = NULL;
        cdromBusy = false;
        if (ie) enableInterrupts();
        benchTimerStop();
        if (s_buf != NULL) {
            free(s_buf);
            s_buf = NULL;
        }
        s_state = ST_IDLE;
        return;
    }
    if (s_streamActive || g_cdromInt1Hook != NULL) {
        benchStreamStop();
    }
    benchTimerStop();
    if (s_buf != NULL) {
        free(s_buf);
        s_buf = NULL;
    }
    cdRestore2xPaused();
    s_state = ST_IDLE;
}

bool pmCdBenchIsRunning(void) {
    return (s_state != ST_IDLE && s_state != ST_DONE);
}

bool pmCdBenchDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                            uint16_t buttons, uint16_t prevButtons,
                            void (*sfxClick)(void), void (*sfxSlide)(void)) {
    uint16_t pressed = (uint16_t)(~prevButtons & buttons);
    const CdBenchStrings *ui = cbLang();
    bool running = pmCdBenchIsRunning();

    const int boxX = 14;
    const int boxY = 10;
    const int boxW = 292;
    const int boxH = 220;

    bool lightBg = ((uint16_t)g_cfg.filelist.r +
                    (uint16_t)g_cfg.filelist.g +
                    (uint16_t)g_cfg.filelist.b) > 384u;
    RgbColor barBg      = lightBg ? cbRgb(148, 150, 144) : cbRgb(20, 20, 28);
    RgbColor colOk      = lightBg ? cbRgb(24, 136, 56)   : cbRgb(64, 216, 96);
    RgbColor colWarn    = lightBg ? cbRgb(168, 112, 16)  : cbRgb(240, 192, 64);
    RgbColor colErr     = lightBg ? cbRgb(176, 36, 36)   : cbRgb(240, 84, 84);
    RgbColor subTextCol = lightBg ? cbRgb(68, 72, 68)    : cbRgb(172, 192, 232);
    RgbColor refBg      = lightBg ? cbRgb(176, 178, 172) : cbRgb(16, 20, 46);
    RgbColor okTint     = lightBg ? cbRgb(166, 206, 174) : cbRgb(20, 68, 42);
    RgbColor warnTint   = lightBg ? cbRgb(218, 204, 162) : cbRgb(68, 54, 18);
    RgbColor errTint    = lightBg ? cbRgb(218, 172, 172) : cbRgb(74, 24, 28);
    RgbColor okTxt      = lightBg ? cbRgb(16, 108, 44)   : cbRgb(112, 240, 144);
    RgbColor warnTxt    = lightBg ? cbRgb(128, 84, 8)    : cbRgb(248, 208, 96);
    RgbColor errTxt     = lightBg ? cbRgb(152, 24, 24)   : cbRgb(255, 112, 112);

    if (s_memError) {
        if (pressed & g_cfg.backMask) {
            if (sfxSlide) sfxSlide();
            return false;
        }
        pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);
        pmPrintString(chain, font, boxX + 8, boxY + 4, g_lang->cdBench, boxX + boxW - 8);
        pmDrawSolidRect(chain, boxX + 6, 28, boxW - 12, 1, g_cfg.frame);
        const char *msg = ui->outOfHeap;
        int mw = pmMeasureString(msg);
        cbPrintCol(chain, font, boxX + (boxW - mw) / 2, boxY + 96, msg, boxX + boxW - 8, errTxt);
        pmDrawSolidRect(chain, boxX + 6, 200, boxW - 12, 1, g_cfg.frame);
        char foot[32];
        snprintf(foot, sizeof(foot), "%c %s", (char)g_cfg.backGlyph, g_lang->back);
        int fw = pmMeasureString(foot);
        pmPrintString(chain, font, boxX + (boxW - fw) / 2, 207, foot, boxX + boxW - 6);
        return true;
    }

    if (!running) {
        if (pressed & g_cfg.backMask) {
            if (sfxSlide) sfxSlide();
            return false;
        }
        if (pressed & BUTTON_MASK_SQUARE) {
            s_fullMode = !s_fullMode;
            if (sfxClick) sfxClick();
        }
        if (pressed & g_cfg.openMask) {
            benchResetResults();
            benchTimerStart();
            s_state = ST_PVD;
            running = true;
            if (sfxSlide) sfxSlide();
        }
    }

    if (running) {
        switch (s_state) {
            case ST_PVD:        stepPvd(); break;
            case ST_SEQ1X:      stepStreamPhase(false, BENCH_SEQ1X_SECTORS, &s_ticks1x, &s_bytes1x, &s_kb1x, ST_SEQ2X); break;
            case ST_SEQ2X:      stepStreamPhase(true,  BENCH_SEQ2X_SECTORS, &s_ticks2x, &s_bytes2x, &s_kb2x, ST_SEEK_SHORT); break;
            case ST_SEEK_SHORT: stepSeekShort(); break;
            case ST_SEEK_LONG:  stepSeekLong();  break;
            default: break;
        }
        if (s_state == ST_DONE) {
            computeStats();
            benchTimerStop();
            cdRestore2xPaused();
            running = false;
            if (sfxClick) sfxClick();
        }
    }

    /* Renderizacao nativa PicoMenu */
    pmDrawBox(chain, boxX, boxY, boxW, boxH, true, g_cfg.filelist, false);
    pmPrintString(chain, font, boxX + 8, boxY + 4, g_lang->cdBench, boxX + 195);

    char badge[32];
    if (s_volSectors > 0) {
        snprintf(badge, sizeof(badge), ui->isoBadgeFmt, (unsigned)s_volSectors);
    } else {
        snprintf(badge, sizeof(badge), "%s", ui->ready);
    }
    int bw = pmMeasureString(badge);
    pmPrintString(chain, font, boxX + boxW - bw - 8, boxY + 4, badge, boxX + boxW - 6);
    pmDrawSolidRect(chain, boxX + 6, 28, boxW - 12, 1, g_cfg.frame);

    char line[72];
    const char *modeName = s_fullMode ? ui->modeFull : ui->modeQuick;
    snprintf(line, sizeof(line), "%s: %s", ui->modeLbl, modeName);
    pmPrintString(chain, font, boxX + 10, 32, line, boxX + boxW - 8);

    uint32_t pct1x = (s_kb1x * 100u) / 150u;
    uint32_t pct2x = (s_kb2x * 100u) / 300u;

    if (s_fullMode || s_kb1x > 0u) {
        snprintf(line, sizeof(line), ui->read1xFmt, (unsigned)s_kb1x, (unsigned)pct1x);
    } else {
        snprintf(line, sizeof(line), "%s", ui->read1xDash);
    }
    pmPrintString(chain, font, boxX + 10, 46, line, boxX + boxW - 8);
    drawBar(chain, boxX + 10, 59, boxW - 20, 7, s_kb1x, 150u, barBg,
            speedBarColor(s_kb1x, 140u, 110u, colOk, colWarn, colErr));

    snprintf(line, sizeof(line), ui->read2xFmt, (unsigned)s_kb2x, (unsigned)pct2x);
    pmPrintString(chain, font, boxX + 10, 70, line, boxX + boxW - 8);
    drawBar(chain, boxX + 10, 83, boxW - 20, 7, s_kb2x, 300u, barBg,
            speedBarColor(s_kb2x, 280u, 220u, colOk, colWarn, colErr));

    snprintf(line, sizeof(line), ui->seekShortFmt,
             (unsigned)(s_shortAvg / 10u), (unsigned)(s_shortAvg % 10u),
             (unsigned)(s_shortMin / 10u), (unsigned)(s_shortMin % 10u),
             (unsigned)(s_shortMax / 10u), (unsigned)(s_shortMax % 10u));
    pmPrintString(chain, font, boxX + 10, 95, line, boxX + boxW - 8);

    snprintf(line, sizeof(line), ui->seekIsoFmt,
             (unsigned)(s_longAvg / 10u), (unsigned)(s_longAvg % 10u),
             (unsigned)(s_longMin / 10u), (unsigned)(s_longMin % 10u),
             (unsigned)(s_longMax / 10u), (unsigned)(s_longMax % 10u));
    pmPrintString(chain, font, boxX + 10, 109, line, boxX + boxW - 8);

    if (!s_hasResult && !running) {
        snprintf(line, sizeof(line), "%s", ui->bufStream);
        pmPrintString(chain, font, boxX + 10, 123, line, boxX + boxW - 8);
    } else if (s_errReads == 0u) {
        snprintf(line, sizeof(line), ui->integrityOkFmt,
                 (unsigned)(s_totalReads - s_errReads), (unsigned)s_totalReads);
        pmPrintString(chain, font, boxX + 10, 123, line, boxX + boxW - 8);
    } else {
        snprintf(line, sizeof(line), ui->errorsFmt,
                 (unsigned)s_errReads, (unsigned)s_totalReads);
        cbPrintCol(chain, font, boxX + 10, 123, line, boxX + boxW - 8, errTxt);
    }

    uint32_t prog = 0u;
    if (s_state == ST_DONE) {
        prog = 100u;
    } else if (running) {
        switch (s_state) {
            case ST_PVD:        prog = 5u; break;
            case ST_SEQ1X:      prog = 10u + (s_sub * 30u / s_streamTargetCur); break;
            case ST_SEQ2X:      prog = s_fullMode
                                    ? (40u + (s_sub * 30u / s_streamTargetCur))
                                    : (10u + (s_sub * 60u / s_streamTargetCur)); break;
            case ST_SEEK_SHORT: prog = 70u + (s_sub * 15u / BENCH_SEEK_ITERS); break;
            case ST_SEEK_LONG:  prog = 85u + (s_sub * 15u / BENCH_SEEK_ITERS); break;
            default: prog = 0u; break;
        }
    }

    /* Faixa de progresso durante execucao OU veredito claro ao concluir */
    if (running) {
        drawBar(chain, boxX + 10, 142, boxW - 20, 9, prog, 100u, barBg, g_cfg.cursor);
    } else if (s_hasResult) {
        RgbColor vBg, vBar, vTxt;
        const char *vMsg;
        if (s_errReads > 0u || s_kb2x == 0u) {
            vBg = errTint; vBar = colErr; vTxt = errTxt;
            vMsg = ui->statusFail;
        } else if (s_kb2x >= 280u && (!s_fullMode || s_kb1x >= 140u) &&
                   s_shortAvg <= 3500u && s_longAvg <= 3500u) {
            vBg = okTint; vBar = colOk; vTxt = okTxt;
            vMsg = ui->statusOk;
        } else {
            vBg = warnTint; vBar = colWarn; vTxt = warnTxt;
            vMsg = ui->statusWarn;
        }
        pmDrawSolidRect(chain, boxX + 6, 138, boxW - 12, 16, vBg);
        pmDrawSolidRect(chain, boxX + 6, 138, 2, 16, vBar);
        cbPrintCol(chain, font, boxX + 12, 140, vMsg, boxX + boxW - 8, vTxt);
    } else {
        pmDrawSolidRect(chain, boxX + 6, 138, boxW - 12, 16, refBg);
        cbPrintCol(chain, font, boxX + 12, 140, ui->statusReady,
                   boxX + boxW - 8, subTextCol);
    }

    /* Bloco compacto "Referencia OK" */
    pmDrawSolidRect(chain, boxX + 6, 158, boxW - 12, 36, refBg);
    pmDrawSolidRect(chain, boxX + 6, 158, boxW - 12, 1, g_cfg.frame);
    cbPrintCol(chain, font, boxX + 10, 163, ui->refLine1, boxX + boxW - 8, subTextCol);
    cbPrintCol(chain, font, boxX + 10, 178, ui->refLine2, boxX + boxW - 8, subTextCol);

    /* Rodape nativo */
    pmDrawSolidRect(chain, boxX + 6, 200, boxW - 12, 1, g_cfg.frame);
    char footer[72];
    if (running) {
        snprintf(footer, sizeof(footer), ui->runningFmt, (unsigned)prog);
    } else {
        snprintf(footer, sizeof(footer), ui->footIdleFmt,
                 (char)g_cfg.openGlyph, (char)g_cfg.backGlyph);
    }
    int fw = pmMeasureString(footer);
    pmPrintString(chain, font, boxX + (boxW - fw) / 2, 207, footer, boxX + boxW - 6);
    return true;
}
