#include "pp_iso_scan.h"
#include "pp_mdec.h"

#include <string.h>

#include "psxproject/cdrom.h"

/* ------------------------------------------------------------------------- */
/* Internal constants & scratch structures (all static — tiny stack usage)   */
/* ------------------------------------------------------------------------- */

#define PP_ISO_MAX_DIRS       128
#define PP_ISO_MAX_CANDIDATES 128

typedef struct {
    uint32_t lba;
    uint32_t sectors;
    char     dirName[24];
} IsoDirJob;

typedef struct {
    char     name[36];
    char     dir[32];
    uint32_t lba;
    uint32_t sectors;
    uint8_t  priority; /* 1 = known video ext (.STR/.FMV/.MOV/.BS), 0 = large generic */
} IsoCandidate;

static uint8_t      s_rawSecBuf[2340];
static uint8_t      s_secBuf[2048];
static uint8_t      s_hogHdrBuf[2048];
static IsoDirJob    s_dirQueue[PP_ISO_MAX_DIRS];
static IsoCandidate s_cands[PP_ISO_MAX_CANDIDATES];

typedef enum {
    ISO_READ_ERR   = 0,
    ISO_READ_OK    = 1,
    ISO_READ_FORM2 = 2
} IsoReadStatus;

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

static inline uint16_t rd16le(const uint8_t *p) {
    return (uint16_t) p[0] | ((uint16_t) p[1] << 8);
}

static inline uint32_t rd32le(const uint8_t *p) {
    return (uint32_t) p[0]
         | ((uint32_t) p[1] << 8)
         | ((uint32_t) p[2] << 16)
         | ((uint32_t) p[3] << 24);
}

static char toUpperAscii(char c) {
    if (c >= 'a' && c <= 'z') return (char) (c - ('a' - 'A'));
    return c;
}

static bool endsWithCI(const char *s, const char *suffix) {
    size_t sl = strlen(s);
    size_t xl = strlen(suffix);
    if (sl < xl) return false;
    const char *p = s + (sl - xl);
    for (size_t i = 0; i < xl; i++) {
        if (toUpperAscii(p[i]) != toUpperAscii(suffix[i])) return false;
    }
    return true;
}

static void copyCleanName(char *dst, size_t dstSize, const uint8_t *src, uint8_t len) {
    size_t out = 0;
    for (uint8_t i = 0; i < len && out + 1 < dstSize; i++) {
        char c = (char) src[i];
        if (c == ';') break;
        dst[out++] = toUpperAscii(c);
    }
    while (out > 0 && dst[out - 1] == '.') {
        out--;
    }
    dst[out] = '\0';
}

/* Read 2340-byte whole sector so real PS1 CXD1815Q fires INT1 IMMEDIATELY even
 * on Mode 2 Form 2 (XA audio) sectors instead of silently dropping Form 2 and
 * hanging 2.5 s per sector in 2048-byte Form 1 mode! */
static IsoReadStatus readIsoSectorEx(uint32_t lba, uint8_t *buf) {
    memset(s_rawSecBuf, 0, 24);
    startCDROMRead(lba, s_rawSecBuf, 1, 2340, true, true);
    if (!waitingForInt5) {
        return ISO_READ_ERR;
    }

    uint8_t mode = s_rawSecBuf[3];
    if (mode == 2u) {
        /* Byte 6 of 2340-byte sector == byte 18 of 2352-byte sector (XA Submode).
         * Bit 5 (0x20) == Form 2 (2324-byte XA audio/video, no Form 1 user data). */
        if (s_rawSecBuf[6] & 0x20u) {
            return ISO_READ_FORM2;
        }
        memcpy(buf, s_rawSecBuf + 12, 2048);
        return ISO_READ_OK;
    }
    if (mode == 1u) {
        memcpy(buf, s_rawSecBuf + 4, 2048);
        return ISO_READ_OK;
    }
    return ISO_READ_ERR;
}

static bool readIsoSector(uint32_t lba, uint8_t *buf) {
    return readIsoSectorEx(lba, buf) == ISO_READ_OK;
}

/* Returns:
 *   2 = high-priority video extension (.STR, .FMV, .MOV, .BS, .IKI, .MDEC)
 *   1 = large non-excluded file (>= 256 KB) that might contain raw STR frames
 *   0 = skip */
static int classifyCandidate(const char *name, uint32_t sizeBytes) {
    if (sizeBytes < 32768u) return 0;

    if (endsWithCI(name, ".STR") ||
        endsWithCI(name, ".FMV") ||
        endsWithCI(name, ".MOV") ||
        endsWithCI(name, ".BS")  ||
        endsWithCI(name, ".IKI") ||
        endsWithCI(name, ".MDEC")) {
        return 2;
    }

    /* Eidetic / 989 Studios .HOG movie archive (e.g. Syphon Filter 2 & 3 MOVIE1.HOG) */
    if (endsWithCI(name, ".HOG") && sizeBytes >= 1048576u) {
        return 2;
    }

    /* Skip well-known non-video extensions to keep scanning fast */
    if (endsWithCI(name, ".EXE") ||
        endsWithCI(name, ".CNF") ||
        endsWithCI(name, ".TIM") ||
        endsWithCI(name, ".VAB") ||
        endsWithCI(name, ".VH")  ||
        endsWithCI(name, ".VB")  ||
        endsWithCI(name, ".SEQ") ||
        endsWithCI(name, ".SEP") ||
        endsWithCI(name, ".XAS") ||
        endsWithCI(name, ".XA")  ||
        endsWithCI(name, ".XA1") ||
        endsWithCI(name, ".WAV") ||
        endsWithCI(name, ".DA")  ||
        endsWithCI(name, ".DLL") ||
        endsWithCI(name, ".DOC") ||
        endsWithCI(name, ".TXT")) {
        return 0;
    }

    if (sizeBytes >= 262144u) {
        return 1;
    }
    return 0;
}

/* Validate a 2048-byte Mode2 Form1 sector as one of:
 *   - Standard PS1 STR video chunk (0x0160 / 0x8x01, incl. FF7 +0x28 camera hdr
 *     and Chrono Cross Disc 2 0x8101),
 *   - Polyphony IKI video chunk (0x0160 / 0x5349 "IS": Gran Turismo 1 & 2,
 *     Legend of Dragoon, Legend of Legaia, Omega Boost, Um Jammer Lammy), OR
 *   - Square SMJ\x01 video chunk (Final Fantasy VIII & IX, 320x224 BS v2 + AKAO).
 * If `outFmt` is non-NULL: 0 = STR, 1 = SMJ, 2 = IKI. */
static bool isValidStrSectorEx(const uint8_t *sec, uint16_t *outW, uint16_t *outH,
                               uint16_t *outChunks, uint32_t *outFrameNum,
                               uint8_t *outBsVer, uint8_t *outFmt,
                               bool requireChunkZero) {
    /* 1. Square SMJ\x01 (Final Fantasy VIII / IX):
     *    [0..3] "SMJ\x01", [4] cidx (2..cmax), [5] cmax (3..25), [6..7] frameNum (0-based) */
    if (sec[0] == 'S' && sec[1] == 'M' && sec[2] == 'J' && sec[3] == 0x01u) {
        uint8_t  cidx = sec[4];
        uint8_t  cmax = sec[5];
        uint16_t rawFn = rd16le(sec + 6);
        if (cmax < 3u || cmax > 25u || cidx < 2u || cidx > cmax) return false;
        if (requireChunkZero && cidx != 2u) return false;

        uint8_t ver = 2u;
        if (cidx == 2u) {
            uint16_t bsMagic = rd16le(sec + 10);
            uint16_t bsVer   = rd16le(sec + 14);
            if (bsMagic != 0x3800u || bsVer < 1u || bsVer > 3u) return false;
            ver = (uint8_t) bsVer;
        }
        if (outW)        *outW        = 320u;
        if (outH)        *outH        = 224u;
        if (outChunks)   *outChunks   = (uint16_t) (cmax - 1u);
        if (outFrameNum) *outFrameNum = (uint32_t) rawFn + 1u;
        if (outBsVer)    *outBsVer    = ver;
        if (outFmt)      *outFmt      = 1u;
        return true;
    }

    uint16_t magic   = rd16le(sec + 0);
    uint16_t type    = rd16le(sec + 2);
    uint16_t cidx    = rd16le(sec + 4);
    uint16_t ccnt    = rd16le(sec + 6);
    uint32_t fnum    = rd32le(sec + 8);

    /* 2. Polyphony IKI video chunk (0x0160 / 0x5349 "IS"):
     *    width/height live inside the BS header at +36/+38 on chunk 0! */
    if (magic == 0x0160u && type == 0x5349u) {
        if (ccnt == 0u || ccnt > PP_MDEC_MAX_CHUNKS || cidx >= ccnt || fnum == 0u) return false;
        if (requireChunkZero && cidx != 0u) return false;

        uint16_t iw = 0u, ih = 0u;
        if (cidx == 0u) {
            uint16_t bsMagic = rd16le(sec + 34);
            iw = rd16le(sec + 36);
            ih = rd16le(sec + 38);
            if (bsMagic != 0x3800u) return false;
            if (iw < 16u || iw > 640u || (iw & 15u) != 0u) return false;
            if (ih < 16u || ih > PP_MDEC_MAX_HEIGHT || (ih & 7u) != 0u) return false;
        }
        if (outW)        *outW        = iw;
        if (outH)        *outH        = ih;
        if (outChunks)   *outChunks   = ccnt;
        if (outFrameNum) *outFrameNum = fnum;
        if (outBsVer)    *outBsVer    = 4u; /* IKI */
        if (outFmt)      *outFmt      = 2u;
        return true;
    }

    /* 3. Standard PS1 STR video chunk (0x0160 / 0x8x01) */
    uint16_t width   = rd16le(sec + 16);
    uint16_t height  = rd16le(sec + 18);

    if (magic != 0x0160u || (type & 0xF0FFu) != 0x8001u) return false;
    if (ccnt == 0u || ccnt > PP_MDEC_MAX_CHUNKS || cidx >= ccnt) return false;
    if (requireChunkZero && cidx != 0u) return false;
    if (width < 16u || width > 640u || (width & 15u) != 0u) return false;
    if (height < 16u || height > PP_MDEC_MAX_HEIGHT || (height & 15u) != 0u) return false;

    uint8_t ver = 2u;
    if (cidx == 0u) {
        /* Standard BS header at offset 32 (magic at 34, version at 38),
         * OR Final Fantasy VII 40-byte camera prefix -> BS header at offset 72
         * (magic at 74, version at 78). */
        uint16_t bsMagic = rd16le(sec + 34);
        uint16_t bsVer   = rd16le(sec + 38);
        if (bsMagic != 0x3800u || bsVer < 1u || bsVer > 3u) {
            bsMagic = rd16le(sec + 74);
            bsVer   = rd16le(sec + 78);
        }
        if (bsMagic != 0x3800u) return false;
        if (bsVer < 1u || bsVer > 3u) return false;
        ver = (uint8_t) bsVer;
    }

    if (outW)        *outW        = width;
    if (outH)        *outH        = height;
    if (outChunks)   *outChunks   = ccnt;
    if (outFrameNum) *outFrameNum = fnum;
    if (outBsVer)    *outBsVer    = ver;
    if (outFmt)      *outFmt      = 0u;
    return true;
}

static bool isValidStrSector(const uint8_t *sec, uint16_t *outW, uint16_t *outH,
                             uint16_t *outChunks, uint32_t *outFrameNum,
                             uint8_t *outBsVer, bool requireChunkZero) {
    return isValidStrSectorEx(sec, outW, outH, outChunks, outFrameNum,
                              outBsVer, NULL, requireChunkZero);
}

static uint16_t estimateTotalFrames(uint32_t sectors, uint8_t chunksPerFrame) {
    /* Zero-seek frame count estimate (eliminates 3..8 extra random CD seeks per
     * video, making scanning 3x-4x faster on real PS1 hardware!):
     * Accounts for standard 1/8 XA audio interleave (~7/8 video sectors). */
    uint32_t c = (chunksPerFrame > 0u) ? (uint32_t) chunksPerFrame : 8u;
    uint32_t videoSecs = (sectors * 7u) / 8u;
    if (videoSecs == 0u) videoSecs = sectors;
    uint32_t est = videoSecs / c;
    if (est == 0u) est = 1u;
    if (est > 65000u) est = 65000u;
    return (uint16_t) est;
}

/* Parse an Eidetic / 989 Studios .HOG archive (e.g. Syphon Filter 2/3 MOVIE1.HOG):
 * Sector 0 layout:
 *   [0..3]   timestamp
 *   [4..7]   fileCount (1..128)
 *   [8..11]  offsetsTableOffset (== 20)
 *   [12..15] namesTableOffset   (== 20 + (fileCount + 1) * 4)
 *   [16..19] dataHeaderSize
 *   offsets[0..fileCount] = exact sector offsets relative to (hogLba + 1)! */
static int scanHogArchive(const IsoCandidate *hog, PpVideoEntry *outList,
                          int found, int maxEntries,
                          PpIsoScanProgressCb progressCb) {
    if (hog->sectors < 4u) return found;
    if (readIsoSectorEx(hog->lba, s_hogHdrBuf) != ISO_READ_OK) return found;

    uint32_t count   = rd32le(s_hogHdrBuf + 4);
    uint32_t offTbl  = rd32le(s_hogHdrBuf + 8);
    uint32_t nameTbl = rd32le(s_hogHdrBuf + 12);
    if (count == 0u || count > 128u || offTbl != 20u) return found;
    uint32_t expectNameTbl = 20u + (count + 1u) * 4u;
    if (nameTbl != expectNameTbl || nameTbl >= 2040u) return found;

    uint32_t lastOff = rd32le(s_hogHdrBuf + offTbl + count * 4u);
    if (lastOff == 0u || lastOff > hog->sectors) return found;

    uint32_t namePos = nameTbl;
    if (progressCb) progressCb(0, (int) count, found);

    for (uint32_t j = 0; j < count && found < maxEntries; j++) {
        char entryName[36];
        size_t n = 0;
        while (namePos < 2048u && s_hogHdrBuf[namePos] != 0u) {
            if (n + 1u < sizeof(entryName)) {
                entryName[n++] = toUpperAscii((char) s_hogHdrBuf[namePos]);
            }
            namePos++;
        }
        if (namePos < 2048u) namePos++; /* skip NUL */
        entryName[n] = '\0';

        uint32_t off0 = rd32le(s_hogHdrBuf + offTbl + j * 4u);
        uint32_t off1 = rd32le(s_hogHdrBuf + offTbl + (j + 1u) * 4u);
        if (off1 > off0 && off1 <= hog->sectors) {
            uint32_t entryLba  = hog->lba + 1u + off0;
            uint32_t entrySecs = off1 - off0;
            uint16_t w = 0, h = 0, ccnt = 0;
            uint8_t  bsVer = 2u;
            if (readIsoSectorEx(entryLba, s_secBuf) == ISO_READ_OK &&
                isValidStrSector(s_secBuf, &w, &h, &ccnt, NULL, &bsVer, true)) {
                PpVideoEntry *e = &outList[found++];
                if (entryName[0]) {
                    strncpy(e->name, entryName, sizeof(e->name) - 1u);
                } else {
                    strcpy(e->name, "MOVIE.STR");
                }
                e->name[sizeof(e->name) - 1u] = '\0';
                strncpy(e->dir, hog->name, sizeof(e->dir) - 1u);
                e->dir[sizeof(e->dir) - 1u] = '\0';
                e->lba            = entryLba;
                e->sectors        = entrySecs;
                e->width          = w;
                e->height         = h;
                e->chunksPerFrame = (uint8_t) ((ccnt > 255u) ? 255u : ccnt);
                e->bsVersion      = bsVer;
                e->totalFrames    = estimateTotalFrames(entrySecs, e->chunksPerFrame);
            }
        }
        if (progressCb) progressCb((int) (j + 1u), (int) count, found);
    }
    return found;
}

/* Parse Konami Metal Gear Solid ZMOVIE.STR container:
 * Sector 0 layout:
 *   [0..3]       movieCount (1..32)
 *   [4 + i*8]    u32 id/hash
 *   [8 + i*8]    u32 sectorOffset (relative to container LBA; starts with 1 subtitle
 *                sector 0x0160/0x0001 followed immediately by standard STR video + XA!) */
static int scanZmovieArchive(const IsoCandidate *cand, PpVideoEntry *outList,
                             int found, int maxEntries,
                             PpIsoScanProgressCb progressCb) {
    if (cand->sectors < 64u) return found;
    if (readIsoSectorEx(cand->lba, s_hogHdrBuf) != ISO_READ_OK) return found;

    uint32_t count = rd32le(s_hogHdrBuf + 0);
    if (count == 0u || count > 32u) return found;

    /* Validate strictly ascending in-bounds sector offsets */
    uint32_t prevOff = 0u;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t off = rd32le(s_hogHdrBuf + 8u + i * 8u);
        if (off == 0u || off <= prevOff || off >= cand->sectors) return found;
        prevOff = off;
    }

    if (progressCb) progressCb(0, (int) count, found);

    for (uint32_t i = 0; i < count && found < maxEntries; i++) {
        uint32_t off0 = rd32le(s_hogHdrBuf + 8u + i * 8u);
        uint32_t off1 = (i + 1u < count) ? rd32le(s_hogHdrBuf + 8u + (i + 1u) * 8u)
                                         : cand->sectors;
        if (off1 <= off0) continue;

        uint32_t baseLba   = cand->lba + off0;
        uint32_t entrySecs = off1 - off0;
        uint16_t w = 0, h = 0, ccnt = 0;
        uint8_t  bsVer = 2u;
        bool     matched = false;

        /* MGS places 1 subtitle/meta sector (0x0160/0x0001) at +0 and video chunk 0 at +1 */
        for (uint32_t probe = 0; probe < 3u && probe < entrySecs; probe++) {
            IsoReadStatus st = readIsoSectorEx(baseLba + probe, s_secBuf);
            if (st == ISO_READ_OK &&
                isValidStrSector(s_secBuf, &w, &h, &ccnt, NULL, &bsVer, true)) {
                matched = true;
                break;
            }
        }

        if (matched) {
            PpVideoEntry *e = &outList[found++];
            int num = (int) (i + 1u);
            strcpy(e->name, "ZMOVIE_00.STR");
            e->name[7] = (char) ('0' + ((num / 10) % 10));
            e->name[8] = (char) ('0' + (num % 10));
            strncpy(e->dir, cand->dir, sizeof(e->dir) - 1u);
            e->dir[sizeof(e->dir) - 1u] = '\0';
            e->lba            = baseLba;
            e->sectors        = entrySecs;
            e->width          = w;
            e->height         = h;
            e->chunksPerFrame = (uint8_t) ((ccnt > 255u) ? 255u : ccnt);
            e->bsVersion      = bsVer;
            e->totalFrames    = estimateTotalFrames(entrySecs, e->chunksPerFrame);
        }
        if (progressCb) progressCb((int) (i + 1u), (int) count, found);
    }
    return found;
}

/* Helper for raw-disc fallback scanner: read up to `burst` (1..3) consecutive
 * sectors in ONE single CD-ROM seek/READ_N (3x fewer seeks on real PS1 HC05!). */
static uint8_t s_rawBurstBuf[2340 * 3];

static bool probeRawStrNear(uint32_t lba, uint32_t maxLba, uint32_t burst,
                            uint32_t *outHitLba, uint16_t *outW, uint16_t *outH,
                            uint16_t *outChunks, uint32_t *outFrameNum,
                            uint16_t *outCidx, uint8_t *outBsVer,
                            uint8_t *outFmt, bool requireChunkZero) {
    if (lba >= maxLba) return false;
    if (burst < 1u) burst = 1u;
    if (burst > 3u) burst = 3u;
    if (lba + burst > maxLba) burst = maxLba - lba;

    memset(s_rawBurstBuf, 0, 24);
    startCDROMRead(lba, s_rawBurstBuf, (size_t) burst, 2340, true, true);
    if (!waitingForInt5) return false;

    for (uint32_t o = 0; o < burst; o++) {
        const uint8_t *raw = s_rawBurstBuf + (o * 2340u);
        uint8_t mode = raw[3];
        const uint8_t *pay = NULL;
        if (mode == 2u) {
            if (raw[6] & 0x20u) continue; /* Mode 2 Form 2 XA audio */
            pay = raw + 12;
        } else if (mode == 1u) {
            pay = raw + 4;
        } else {
            continue;
        }
        uint8_t fmt = 0u;
        if (isValidStrSectorEx(pay, outW, outH, outChunks, outFrameNum,
                               outBsVer, &fmt, requireChunkZero)) {
            if (outHitLba) *outHitLba = lba + o;
            if (outCidx)   *outCidx   = (fmt == 1u) ? (uint16_t) pay[4] : rd16le(pay + 4);
            if (outFmt)    *outFmt    = fmt;
            return true;
        }
    }
    return false;
}

/* Raw-disc STR/SMJ/IKI fallback scanner for unindexed discs (Chrono Cross D1/D2,
 * Final Fantasy VIII/IX, Gran Turismo 2 STREAM.DAT, Xenogears, Silent Hill,
 * Tekken 3, R4). Runs ONLY when ISO9660 + .HOG + ZMOVIE scanning found 0 videos!
 * Uses prime step (2557, zero stride-resonance!) + exponential end leaps +
 * 3-sector bursts so a full 700 MB disc scans in ~180 seeks with progress bar. */
static int scanRawDiscFallback(uint32_t volSpaceSectors, PpVideoEntry *outList,
                               int maxEntries, PpIsoScanProgressCb progressCb) {
    if (volSpaceSectors < 4096u) return 0;
    if (volSpaceSectors > 360000u) volSpaceSectors = 360000u;

    const uint32_t step = 2557u; /* Prime stride: never aliases with 6/8/10-sec frames */
    int totalSteps = (int) (volSpaceSectors / step);
    if (totalSteps < 1) totalSteps = 1;

    int found = 0;
    uint32_t lba = 2048u;
    bool backToBackCheck = false;
    if (progressCb) progressCb(0, totalSteps, 0);

    while (lba < volSpaceSectors && found < maxEntries) {
        if (progressCb) {
            int curStep = (int) (lba / step);
            if (curStep > totalSteps) curStep = totalSteps;
            progressCb(curStep, totalSteps, found);
        }

        uint32_t hitLba = 0, fnum = 0;
        uint16_t w = 0, h = 0, ccnt = 0, cidx = 0;
        uint8_t  fmt = 0u;
        uint32_t probeBurst = backToBackCheck ? 3u : 1u;
        backToBackCheck = false;

        if (!probeRawStrNear(lba, volSpaceSectors, probeBurst,
                             &hitLba, &w, &h, &ccnt, &fnum, &cidx, NULL, &fmt, false)) {
            lba += step;
            continue;
        }

        /* 1. Converge backwards to frame 1, chunk 0 in 2-3 guided seeks!
         *    Note: GT2 IKI has fixed 5-sec (112x96/320x192) or 10-sec (640x224)
         *    frame cadence even when individual frames use fewer chunks! */
        uint32_t stride = (fmt == 2u) ? ((ccnt <= 4u) ? 5u : 10u) : ((uint32_t) ccnt + 2u);
        uint32_t curLba = hitLba;
        uint32_t curFn  = (fnum > 0u) ? fnum : 1u;
        uint16_t curCi  = cidx;
        for (int iter = 0; iter < 4 && curFn > 1u; iter++) {
            uint32_t back = (curFn - 1u) * stride + (uint32_t) curCi;
            uint32_t cand = (curLba > back + 18u) ? (curLba - back) : 18u;
            uint32_t nHit = 0, nFn = 0;
            uint16_t nW = 0, nH = 0, nCc = 0, nCi = 0;
            uint8_t  nFmt = 0u;
            bool dimsOk = false;
            if (probeRawStrNear(cand, volSpaceSectors, 3u,
                                &nHit, &nW, &nH, &nCc, &nFn, &nCi, NULL, &nFmt, false) &&
                nFmt == fmt && nFn > 0u && nFn < curFn) {
                dimsOk = (w == 0u || nW == 0u || (nW == w && nH == h));
            }
            if (dimsOk) {
                if (nFn < curFn && curLba > nHit) {
                    /* Refine exact stride from two real frames (critical for IKI!) */
                    uint32_t est = (curLba - nHit) / (curFn - nFn);
                    if (est >= 2u && est <= 24u) stride = est;
                }
                if (nW > 0u) { w = nW; h = nH; }
                curLba = nHit;
                curFn  = nFn;
                curCi  = nCi;
            } else {
                break;
            }
        }

        /* Snap to exact chunk 0 of curFn (at most 1-2 seeks!).
         * For Square SMJ, curCi is 2..cmax and SMN/SMR live 2 sectors before SMJ[2]. */
        uint32_t startLba = 0;
        uint8_t  bsVer    = 2u;
        uint8_t  snapFmt  = 0u;
        uint32_t snapLba  = (curLba > (uint32_t) curCi + 2u) ? (curLba - (uint32_t) curCi) : 18u;
        if (probeRawStrNear(snapLba, volSpaceSectors, 3u,
                            &startLba, &w, &h, &ccnt, NULL, NULL, &bsVer, &snapFmt, true)) {
            if (snapFmt == 1u && startLba >= 2u) startLba -= 2u;
        } else if (curLba > (uint32_t) curCi + 4u) {
            if (probeRawStrNear(snapLba - 3u, volSpaceSectors, 3u,
                                &startLba, &w, &h, &ccnt, NULL, NULL, &bsVer, &snapFmt, true)) {
                if (snapFmt == 1u && startLba >= 2u) startLba -= 2u;
            }
        }

        if (startLba == 0u || w == 0u || h == 0u) {
            lba += step;
            continue;
        }

        /* 2. Exponential leap forward (512 -> 1024 -> 2048 -> 4096) to bound end in 3-5 seeks! */
        uint32_t lo = (hitLba > startLba) ? hitLba : startLba;
        uint32_t lastFn = (fnum > 0u) ? fnum : 1u;
        uint32_t leap = 512u;
        uint32_t hi = volSpaceSectors;
        while (lo + leap < volSpaceSectors) {
            uint32_t testLba = lo + leap;
            uint32_t nHit = 0, nFn = 0;
            uint16_t nW = 0, nH = 0, nCc = 0;
            uint8_t  nFmt = 0u;
            uint32_t minDiv = (fmt == 2u) ? 4u : ((uint32_t) ccnt ? (uint32_t) ccnt : 4u);
            uint32_t maxFnDelta = (leap / minDiv) + 16u;
            if (probeRawStrNear(testLba, volSpaceSectors, 3u,
                                &nHit, &nW, &nH, &nCc, &nFn, NULL, NULL, &nFmt, false) &&
                nFmt == fmt && (nW == 0u || (nW == w && nH == h)) &&
                nFn > lastFn && nFn <= lastFn + maxFnDelta) {
                lo = nHit;
                lastFn = nFn;
                if (leap < 4096u) leap <<= 1;
            } else {
                hi = testLba;
                break;
            }
        }

        /* Binary-refine [lo..hi] (4-6 seeks -> +-64 sector accuracy!) */
        for (int b = 0; b < 6 && (hi - lo) > 64u; b++) {
            uint32_t mid = lo + ((hi - lo) >> 1);
            uint32_t nHit = 0, nFn = 0;
            uint16_t nW = 0, nH = 0, nCc = 0;
            uint8_t  nFmt = 0u;
            uint32_t minDiv = (fmt == 2u) ? 4u : ((uint32_t) ccnt ? (uint32_t) ccnt : 4u);
            uint32_t maxFnDelta = ((mid - lo) / minDiv) + 16u;
            if (probeRawStrNear(mid, volSpaceSectors, 3u,
                                &nHit, &nW, &nH, &nCc, &nFn, NULL, NULL, &nFmt, false) &&
                nFmt == fmt && (nW == 0u || (nW == w && nH == h)) &&
                nFn >= lastFn && nFn <= lastFn + maxFnDelta) {
                lo = nHit;
                lastFn = nFn;
            } else {
                hi = mid;
            }
        }
        uint32_t movieEnd  = (hi < volSpaceSectors) ? hi : volSpaceSectors;
        uint32_t movieSecs = (movieEnd > startLba) ? (movieEnd - startLba) : 32u;

        /* Deduplicate against already recorded movies */
        bool dup = false;
        for (int k = 0; k < found; k++) {
            if (outList[k].lba == startLba ||
                (startLba > outList[k].lba && startLba - outList[k].lba < 64u)) {
                dup = true;
                break;
            }
        }
        if (!dup && movieSecs >= 64u) {
            PpVideoEntry *e = &outList[found++];
            int num = found;
            strcpy(e->name, (fmt == 1u) ? "MOVIE_00.SMJ"
                          : (fmt == 2u) ? "MOVIE_00.IKI"
                                        : "MOVIE_00.STR");
            e->name[6] = (char) ('0' + ((num / 10) % 10));
            e->name[7] = (char) ('0' + (num % 10));
            strcpy(e->dir, (fmt == 1u) ? "SQUARE SMJ"
                         : (fmt == 2u) ? "GT IKI"
                                       : "DISC RAW");
            e->lba            = startLba;
            e->sectors        = movieSecs;
            e->width          = w;
            e->height         = h;
            e->chunksPerFrame = (uint8_t) ((ccnt > 255u) ? 255u : ccnt);
            e->bsVersion      = bsVer;
            e->totalFrames    = (lastFn > 0u && lastFn < 65000u)
                                    ? (uint16_t) lastFn
                                    : estimateTotalFrames(movieSecs, e->chunksPerFrame);
        }

        /* Jump right past this movie so back-to-back movies (FF8, CC, GT2) are caught! */
        uint32_t nextLba = movieEnd + 10u;
        if (nextLba > lba + 32u) {
            lba = nextLba;
            backToBackCheck = true;
        } else {
            lba += step;
        }
    }

    if (progressCb) progressCb(totalSteps, totalSteps, found);
    return found;
}

static void sortVideos(PpVideoEntry *list, int count) {
    for (int i = 1; i < count; i++) {
        PpVideoEntry key = list[i];
        int j = i - 1;
        while (j >= 0 && strcmp(list[j].name, key.name) > 0) {
            list[j + 1] = list[j];
            j--;
        }
        list[j + 1] = key;
    }
}

/* ------------------------------------------------------------------------- */
/* Public scanner                                                            */
/* ------------------------------------------------------------------------- */

static uint32_t bytesToSectors(uint32_t bytes) {
    return (bytes / 2048u) + ((bytes % 2048u) ? 1u : 0u);
}

int ppIsoScanVideos(PpVideoEntry *outList, int maxEntries,
                    char *outVolId, size_t volIdSize,
                    PpIsoScanProgressCb progressCb) {
    if (!outList || maxEntries <= 0) return 0;
    if (maxEntries > PP_MAX_VIDEOS) maxEntries = PP_MAX_VIDEOS;

    /* 1. Read ISO9660 Primary Volume Descriptor (sector 16) */
    if (!readIsoSector(16u, s_secBuf)) {
        return -1;
    }
    if (s_secBuf[0] != 1u || memcmp(s_secBuf + 1, "CD001", 5) != 0) {
        return -1;
    }

    /* Extract Volume Identifier (offset 40, 32 bytes) */
    if (outVolId && volIdSize > 1u) {
        size_t n = (volIdSize - 1u < 32u) ? (volIdSize - 1u) : 32u;
        memcpy(outVolId, s_secBuf + 40, n);
        outVolId[n] = '\0';
        while (n > 0u && (outVolId[n - 1u] == ' ' || outVolId[n - 1u] == '\0')) {
            outVolId[--n] = '\0';
        }
        for (size_t i = 0; i < n; i++) {
            if (outVolId[i] == '_') outVolId[i] = ' ';
        }
    }

    /* Root directory record lives at offset 156 of the PVD */
    uint32_t rootLba  = rd32le(s_secBuf + 156 + 2);
    uint32_t volSpaceSectors = rd32le(s_secBuf + 80);
    uint32_t rootSize = rd32le(s_secBuf + 156 + 10);
    if (rootLba < 18u || rootSize == 0u) {
        return -1;
    }

    /* 2. Iterative BFS walk over the ISO9660 directory tree */
    int qHead = 0;
    int qTail = 0;
    int candCount = 0;
    static uint32_t s_visitedDirs[PP_ISO_MAX_DIRS];
    int visitedCount = 0;

    s_dirQueue[qTail].lba     = rootLba;
    s_dirQueue[qTail].sectors = bytesToSectors(rootSize);
    if (s_dirQueue[qTail].sectors > 32u) s_dirQueue[qTail].sectors = 32u;
    s_dirQueue[qTail].dirName[0] = '\0';
    qTail++;
    s_visitedDirs[visitedCount++] = rootLba;

    while (qHead < qTail) {
        IsoDirJob job = s_dirQueue[qHead++];
        for (uint32_t s = 0; s < job.sectors; s++) {
            if (volSpaceSectors >= 18u &&
                (job.lba >= volSpaceSectors || s >= volSpaceSectors - job.lba)) break;
            if (!readIsoSector(job.lba + s, s_secBuf)) break;

            uint32_t off = 0;
            while (off + 34u <= 2048u) {
                uint8_t recLen = s_secBuf[off];
                if (recLen == 0u) break;
                if (off + recLen > 2048u) break;

                uint32_t entryLba  = rd32le(s_secBuf + off + 2);
                uint32_t entrySize = rd32le(s_secBuf + off + 10);
                uint8_t  flags     = s_secBuf[off + 25];
                uint8_t  nameLen   = s_secBuf[off + 32];

                /* Validate name fits inside BOTH the sector AND the record's own recLen */
                if (nameLen > 0u && recLen >= (uint32_t) (33u + nameLen) &&
                    off + 33u + nameLen <= 2048u) {
                    uint8_t firstChar = s_secBuf[off + 33];
                    /* Skip '.' (0x00) and '..' (0x01) self/parent entries */
                    if (firstChar > 0x01u) {
                        if (flags & 0x02u) {
                            /* Subdirectory — guard against directory cycles via visited LBA set */
                            bool seenDir = false;
                            for (int v = 0; v < visitedCount; v++) {
                                if (s_visitedDirs[v] == entryLba) {
                                    seenDir = true;
                                    break;
                                }
                            }
                            if (!seenDir && qTail < PP_ISO_MAX_DIRS &&
                                entryLba >= 18u && entrySize > 0u &&
                                (volSpaceSectors < 18u || entryLba < volSpaceSectors)) {
                                uint32_t dsecs = bytesToSectors(entrySize);
                                if (dsecs > 32u) dsecs = 32u;
                                s_dirQueue[qTail].lba     = entryLba;
                                s_dirQueue[qTail].sectors = dsecs;
                                copyCleanName(s_dirQueue[qTail].dirName,
                                              sizeof(s_dirQueue[qTail].dirName),
                                              s_secBuf + off + 33, nameLen);
                                qTail++;
                                if (visitedCount < PP_ISO_MAX_DIRS) {
                                    s_visitedDirs[visitedCount++] = entryLba;
                                }
                            }
                        } else {
                            /* Regular file — deduplicate candidates by starting LBA */
                            char clean[36];
                            copyCleanName(clean, sizeof(clean), s_secBuf + off + 33, nameLen);
                            int cls = classifyCandidate(clean, entrySize);
                            bool lbaOk = (entryLba >= 18u &&
                                          (volSpaceSectors < 18u || entryLba < volSpaceSectors));
                            if (cls > 0 && lbaOk) {
                                bool dupLba = false;
                                for (int k = 0; k < candCount; k++) {
                                    if (s_cands[k].lba == entryLba) {
                                        dupLba = true;
                                        break;
                                    }
                                }
                                if (!dupLba) {
                                    int slot = -1;
                                    if (candCount < PP_ISO_MAX_CANDIDATES) {
                                        slot = candCount++;
                                    } else if (cls == 2) {
                                        /* Replace a low-priority candidate if full */
                                        for (int k = candCount - 1; k >= 0; k--) {
                                            if (s_cands[k].priority < 1u) {
                                                slot = k;
                                                break;
                                            }
                                        }
                                    }
                                    if (slot >= 0) {
                                        uint32_t fsecs = bytesToSectors(entrySize);
                                        if (volSpaceSectors >= 18u && fsecs > volSpaceSectors - entryLba) {
                                            fsecs = volSpaceSectors - entryLba;
                                        }
                                        strncpy(s_cands[slot].name, clean, sizeof(s_cands[slot].name) - 1u);
                                        s_cands[slot].name[sizeof(s_cands[slot].name) - 1u] = '\0';
                                        if (job.dirName[0]) {
                                            strncpy(s_cands[slot].dir, job.dirName, sizeof(s_cands[slot].dir) - 1u);
                                            s_cands[slot].dir[sizeof(s_cands[slot].dir) - 1u] = '\0';
                                        } else {
                                            s_cands[slot].dir[0] = '/';
                                            s_cands[slot].dir[1] = '\0';
                                        }
                                        s_cands[slot].lba      = entryLba;
                                        s_cands[slot].sectors  = fsecs;
                                        s_cands[slot].priority = (uint8_t) (cls - 1);
                                    }
                                }
                            }
                        }
                    }
                }
                off += recLen;
            }
        }
    }

    /* 3. Probe each candidate's first sector for real STR/MDEC signature.
     * Pass 1: explicit video extensions (.STR/.FMV/.MOV/.BS/.IKI/.MDEC).
     * Pass 2: generic large files (>=256 KB) ONLY if Pass 1 found 0 videos
     * (prevents wasting tens of seconds probing hundreds of .DAT/.RDT blobs on
     * large discs like Resident Evil 2/3 that already have standard .STR files!). */
    int found = 0;

    for (int pass = 1; pass >= 0 && found < maxEntries; pass--) {
        if (pass == 0 && found > 0) break;

        /* Count exact work items in this pass so the progress bar fills 0% -> 100% */
        int passTotal = 0;
        for (int i = 0; i < candCount; i++) {
            if ((int) s_cands[i].priority == pass) passTotal++;
        }
        if (pass == 0 && passTotal > 32) passTotal = 32;
        if (passTotal == 0) continue;

        int probed = 0;
        if (progressCb) progressCb(0, passTotal, found);

        for (int i = 0; i < candCount && found < maxEntries && probed < passTotal; i++) {
            if ((int) s_cands[i].priority != pass) continue;
            probed++;

            /* Eidetic .HOG movie container (e.g. Syphon Filter 2 & 3 MOVIE1.HOG):
             * unpacks all embedded .STR movies directly from sector 0 table! */
            if (pass == 1 && endsWithCI(s_cands[i].name, ".HOG")) {
                found = scanHogArchive(&s_cands[i], outList, found, maxEntries, progressCb);
                continue;
            }

            /* Konami Metal Gear Solid ZMOVIE.STR container:
             * unpacks all embedded movies from sector 0 offset table in ~5 seeks! */
            if (pass == 1 && endsWithCI(s_cands[i].name, "ZMOVIE.STR")) {
                int before = found;
                found = scanZmovieArchive(&s_cands[i], outList, found, maxEntries, progressCb);
                if (found > before) continue;
            }

            /* Some STR files start with 1 XA audio (Form 2) sector at offset 0 and video at 1.
             * Pure XA audio files (e.g. 007 TWINE XA01.STR) have Form 2 at BOTH 0 and 1 -> skip fast! */
            bool matched = false;
            uint16_t w = 0, h = 0, ccnt = 0;
            uint8_t bsVer = 2u;
            uint32_t probeLimit = (s_cands[i].sectors < 2u) ? s_cands[i].sectors : 2u;
            uint32_t consecutiveForm2 = 0u;

            for (uint32_t off = 0; off < probeLimit; off++) {
                IsoReadStatus st = readIsoSectorEx(s_cands[i].lba + off, s_secBuf);
                if (st == ISO_READ_ERR) break;
                if (st == ISO_READ_FORM2) {
                    if (++consecutiveForm2 >= 2u) break; /* Pure XA audio stream */
                    continue;
                }
                consecutiveForm2 = 0u;
                if (isValidStrSector(s_secBuf, &w, &h, &ccnt, NULL, &bsVer, true)) {
                    /* Large generic .DAT container starting with IKI (e.g. GT2 STREAM.DAT)
                     * holds dozens of concatenated IKI movies — let raw-disc split them! */
                    if (pass == 0 && bsVer == 4u && s_cands[i].sectors > 8192u) {
                        break;
                    }
                    matched = true;
                    break;
                }
                /* If a Form 1 sector is not even a valid STR chunk (magic != 0x0160/0x8x01),
                 * this file is regular game data — no need to read further offsets. */
                if (rd16le(s_secBuf + 0) != 0x0160u || (rd16le(s_secBuf + 2) & 0xF0FFu) != 0x8001u) {
                    break;
                }
            }

            if (matched) {
                PpVideoEntry *e = &outList[found++];
                strncpy(e->name, s_cands[i].name, sizeof(e->name) - 1u);
                e->name[sizeof(e->name) - 1u] = '\0';
                strncpy(e->dir, s_cands[i].dir, sizeof(e->dir) - 1u);
                e->dir[sizeof(e->dir) - 1u] = '\0';
                e->lba            = s_cands[i].lba;
                e->sectors        = s_cands[i].sectors;
                e->width          = w;
                e->height         = h;
                e->chunksPerFrame = (uint8_t) ((ccnt > 255u) ? 255u : ccnt);
                e->bsVersion      = bsVer;
                e->totalFrames    = estimateTotalFrames(e->sectors, e->chunksPerFrame);
            }

            if (progressCb) progressCb(probed, passTotal, found);
        }
    }

    /* 4. Raw-disc fallback for unindexed discs (e.g. Chrono Cross, FF7/8/9, Xenogears)
     * when ISO9660 + .HOG scanning found 0 videos. */
    if (found == 0 && volSpaceSectors >= 4096u) {
        found = scanRawDiscFallback(volSpaceSectors, outList, maxEntries, progressCb);
    }

    if (found > 1) {
        sortVideos(outList, found);
    }
    return found;
}

bool ppIsoReadBootId(char *out, size_t outSize) {
    static const char kCnfName[] = "SYSTEM.CNF";
    uint32_t rootLba, rootSize, secs, cnfLba = 0u, s;

    if (!out || outSize < 2u) return false;
    out[0] = '\0';
    if (!readIsoSector(16u, s_secBuf)) return false;
    if (s_secBuf[0] != 1u || memcmp(s_secBuf + 1, "CD001", 5) != 0) return false;
    rootLba  = rd32le(s_secBuf + 156 + 2);
    rootSize = rd32le(s_secBuf + 156 + 10);
    if (rootLba < 18u || rootSize == 0u) return false;

    secs = bytesToSectors(rootSize);
    if (secs > 8u) secs = 8u; /* SYSTEM.CNF sits in the root directory */
    for (s = 0; s < secs && cnfLba == 0u; s++) {
        uint32_t off = 0;
        if (!readIsoSector(rootLba + s, s_secBuf)) break;
        while (off + 34u <= 2048u) {
            uint8_t recLen = s_secBuf[off];
            uint8_t nameLen;
            if (recLen == 0u || off + recLen > 2048u) break;
            nameLen = s_secBuf[off + 32];
            if (nameLen >= 10u && recLen >= (uint32_t) (33u + nameLen) &&
                off + 33u + nameLen <= 2048u && !(s_secBuf[off + 25] & 0x02u)) {
                uint32_t i;
                bool match = true;
                for (i = 0; i < 10u; i++) {
                    if (toUpperAscii((char) s_secBuf[off + 33u + i]) != kCnfName[i]) {
                        match = false;
                        break;
                    }
                }
                if (match) cnfLba = rd32le(s_secBuf + off + 2);
            }
            off += recLen;
        }
    }
    if (cnfLba == 0u || !readIsoSector(cnfLba, s_secBuf)) return false;

    /* Find BOOT = <token>; copy the token after the last '\\' (or ':'). */
    {
        uint32_t i;
        for (i = 0; i + 4u < 2048u; i++) {
            if (memcmp(s_secBuf + i, "BOOT", 4) == 0) {
                uint32_t j = i + 4u, k, start = 0u, tlen = 0u, n;
                const uint8_t *tok;
                while (j < 2048u && s_secBuf[j] != '=' && s_secBuf[j] != '\n' &&
                       s_secBuf[j] != '\r' && s_secBuf[j] != '\0') j++;
                if (j >= 2048u || s_secBuf[j] != '=') continue;
                j++;
                while (j < 2048u && (s_secBuf[j] == ' ' || s_secBuf[j] == '\t')) j++;
                tok = s_secBuf + j;
                while (j + tlen < 2048u && tok[tlen] > ' ') tlen++;
                if (tlen == 0u) continue;
                for (k = 0; k < tlen; k++) {
                    if (tok[k] == '\\') start = k + 1u;
                    else if (tok[k] == ':' && start == 0u) start = k + 1u;
                }
                if (start >= tlen) continue;
                n = tlen - start;
                if (n >= outSize) n = outSize - 1u;
                memcpy(out, tok + start, n);
                out[n] = '\0';
                return out[0] != '\0';
            }
        }
    }
    return false;
}
