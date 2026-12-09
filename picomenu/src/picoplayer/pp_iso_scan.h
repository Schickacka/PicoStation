/*
 * PicoStation 3.0 - ISO9660 Game Disc Video Scanner (STR / MDEC)
 *
 * Clean-room iterative ISO9660 directory walker + real STR header validator.
 * Unlike GameShark CDX (which hardcoded root dir sector 22 and trusted .STR
 * extensions blindly), this scanner:
 *   1. Reads the real root directory LBA/size from the PVD (sector 16).
 *   2. Walks the entire directory tree iteratively (bounded queue, zero recursion).
 *   3. Probes candidate files by reading sector 0 and verifying the real PS1 STR
 *      magic (0x0160 / 0x8001) + MDEC BS magic (0x3800), catching .FMV/.MOV files
 *      (e.g. Tomb Raider) while rejecting fake audio-only .STR files (e.g. MediEvil,
 *      Spyro).
 *   4. Probes near the tail of each video to recover exact frame count / duration.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_MAX_VIDEOS 64

typedef struct {
    char     name[36];        /* Display filename without ;1 (e.g. "OPN1STC.STR") */
    char     dir[32];         /* Parent directory name (e.g. "ZMOVIE", "FMV")     */
    uint32_t lba;             /* Starting LBA on mounted game disc                */
    uint32_t sectors;         /* File size in 2048-byte sectors                   */
    uint16_t width;           /* Decoded video width (pixels, multiple of 16)     */
    uint16_t height;          /* Decoded video height (pixels, multiple of 16)    */
    uint16_t totalFrames;     /* Frame count (probed from tail or estimated)      */
    uint8_t  chunksPerFrame;  /* Sector chunks per frame (from frame 0 header)    */
    uint8_t  bsVersion;       /* MDEC bitstream version (1, 2 or 3)               */
} PpVideoEntry;

/* Optional progress callback invoked periodically during disc scanning.
 * `scanned` = candidates probed so far, `total` = total candidates queued,
 * `found` = valid STR videos found so far. */
typedef void (*PpIsoScanProgressCb)(int scanned, int total, int found);

/* Scans the currently mounted ISO9660 disc for valid PS1 STR/MDEC movies.
 * Writes up to `maxEntries` entries into `outList` and the trimmed Volume ID
 * into `outVolId` (if non-NULL). Returns the number of valid movies found, or
 * -1 if the disc has no valid ISO9660 PVD. */
int ppIsoScanVideos(PpVideoEntry *outList, int maxEntries,
                    char *outVolId, size_t volIdSize,
                    PpIsoScanProgressCb progressCb);

/* Reads SYSTEM.CNF BOOT= from the mounted disc root directory and writes
 * the boot file id (e.g. "SCES_008.40;1") to out. Returns true on success. */
bool ppIsoReadBootId(char *out, size_t outSize);

#ifdef __cplusplus
}
#endif
