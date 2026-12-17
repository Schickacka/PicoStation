/*
 * PicoStation 3.0 - Hardware MDEC / STR / XA Video Engine
 *
 * Plays standard PlayStation 1 STR movies (BS v1, v2 and v3) with hardware
 * XA-ADPCM audio directly from the mounted game disc:
 *   - PiP mode (16bpp): decodes 16xH macroblock slices to free VRAM (896, 0)
 *     and scales them via GPU textured quads directly inside the PicoPlayer
 *     640x480i info rectangle (111, 161, 238, 126) — zero flicker, full UI live.
 *   - Fullscreen mode (24bpp True Color): switches cleanly to 320x240p (or
 *     320x256 PAL) 24-bit color with vertical double-buffering (y=0 <-> y=240,
 *     x=0..479), keeping all PicoMenu & PU-20 textures in VRAM x>=640 intact.
 *   - Seamless live switching between PiP and Fullscreen without restarting
 *     the movie, plus exact-LBA Pause/Resume.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* PiP destination viewport inside PicoPlayer's 640x480i info panel */
#define PP_MDEC_PIP_X      111
#define PP_MDEC_PIP_Y      161
#define PP_MDEC_PIP_W      238
#define PP_MDEC_PIP_H      126
#define PP_MDEC_MAX_CHUNKS 24
#define PP_MDEC_MAX_HEIGHT 256

/* Allocate streaming ring & MDEC decode buffers (~230 KB total).
 * Must be called when entering Game Video mode; returns false if OOM. */
bool ppMdecInit(void);

/* Stop playback, unhook CD-ROM INT1, reset MDEC and free all buffers. */
void ppMdecShutdown(void);

/* Start streaming a STR movie from `startLba` for up to `sectors` sectors. */
bool ppMdecPlay(uint32_t startLba, uint32_t sectors,
                uint16_t width, uint16_t height, uint16_t totalFrames);

/* Stop current movie cleanly (pauses CD-ROM and unhooks INT1). */
void ppMdecStop(void);

/* Pause / resume playback at the current LBA without losing position. */
void ppMdecPause(void);
void ppMdecResume(void);

/* Toggle between PiP (inside 640x480i shell) and Fullscreen (320x240p 24bpp).
 * Returns true if mode changed (caller should refresh 640x480i UI on return). */
bool ppMdecSetFullscreen(bool fullscreen);

/* Sets current movie filename (used by Fullscreen Pause OSD). */
void ppMdecSetCurrentLabel(const char *label);

/* Displays a temporary top-left 24-bit OSD in Fullscreen mode (e.g. after
 * skipping tracks). durationFrames is in VBlanks (180 = 3s @ 60Hz). */
void ppMdecShowFsOsd(const char *label, int durationFrames);

/* Pump one decoded video frame if a complete frame has arrived from CD-ROM.
 * In PiP mode, draws directly into the 640x480i framebuffer rect; in
 * Fullscreen mode, renders to the hidden 24bpp backbuffer and flips on VBlank.
 * Returns true if a new frame was rendered on this call. */
bool ppMdecTick(void);

/* Present any pending fullscreen 24bpp page flip inside VBlank (tear-free). */
void ppMdecPresentVblank(void);

/* Returns true when a PiP video frame has been VLC-decoded and is ready for
 * post-VBlank MDEC/GPU upload right after the UI DMA chain finishes. */
bool ppMdecHasPendingPip(void);

/* Run MDEC DMA0/DMA1 + 20-column PiP upload for the pending VLC-decoded frame
 * immediately after the UI chain finishes inside VBlank. */
void ppMdecPresentPip(void);

/* SPU IRQ hook called from irq.c for Square AKAO SPU-ADPCM FMV audio streaming.
 * Returns true if the IRQ belonged to the MDEC AKAO audio streamer. */
bool ppMdecHandleSpuIrq(void);

/* Re-fill the PiP letterbox/pillarbox black bars (call after UI bg redraw). */
void ppMdecClearPipBackdrop(void);

/* Set to 1 (or -DPP_MDEC_DEBUG_OSD=1) to re-enable pause OSD/toast diagnostics
 * (U=underruns, X=lost sectors, D=ring drops, C=chunk aborts, P=AKAO pairs). */
#ifndef PP_MDEC_DEBUG_OSD
#define PP_MDEC_DEBUG_OSD 0
#endif

/* Status getters */
bool     ppMdecIsPlaying(void);
bool     ppMdecIsPaused(void);
bool     ppMdecIsEof(void);
bool     ppMdecIsFullscreen(void);
bool     ppMdecIsStalled(void);
/* Last ppMdecPlay failure stage: 0=ok, 1=init/malloc, 2=stream start. */
int      ppMdecLastError(void);
/* Formatted instrumentation snapshot (peak values since play started):
 * "V<vlcMs> T<tickMs>/<vb> D<drops> R<rejects> C<chunkAborts>".
 * Returns false before the first measured frame. */
bool     ppMdecDbgStats(char *out, size_t cap);
/* PiP variant: "V<vlcMs> T<tickMs>/<vb> M<decodeWallMs> W<phaseWallMs> D<drops> R<rejects> A<altBuf> P<pipKind>" */
bool     ppMdecDbgStatsPip(char *out, size_t cap);
uint32_t ppMdecCurrentFrame(void);
uint32_t ppMdecTotalFrames(void);
uint16_t ppMdecWidth(void);
uint16_t ppMdecHeight(void);

#ifdef __cplusplus
}
#endif
