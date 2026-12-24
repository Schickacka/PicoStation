/*
 * PicoStation 2.0 - PicoPlayer SD (PU-20 Audio Player + SoundScope)
 *
 * Evolved PU-20 player UI designed to browse and play audio files inside
 * SD:/PicoPlayer/ (MP3, WAV, FLAC, OGG, XA/VAG, CD-DA) with 3D PU-20 spheres
 * ahead of each track name, ID3/RIFF metadata tags inside the PU-20 info box,
 * queue programming (PROGRAMAR) and the 12-mode SoundScope.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PP_FMT_CDDA = 0,
    PP_FMT_MP3,
    PP_FMT_WAV,
    PP_FMT_FLAC,
    PP_FMT_OGG,
    PP_FMT_XA,
    PP_FMT_DIR,
    PP_FMT_STR,
    PP_FMT_CUE
} PpAudioFormat;

typedef struct {
    char          title[36];     /* ID3/RIFF title or filename without ext  */
    char          artist[32];    /* ID3/RIFF artist tag (optional)          */
    char          album[32];     /* ID3/RIFF album tag (optional)           */
    uint8_t       format;        /* PpAudioFormat                           */
    uint16_t      bitrateKbps;   /* e.g. 320, 192, 1411                     */
    uint16_t      sampleRateHz;  /* e.g. 44100, 37800, 22050                */
    uint8_t       trackNum;      /* underlying CD-DA track or SD entry idx  */
} PpTrackMeta;

/*
 * Enters the player in SD Music / CD-DA mode (invoked via SQUARE in PicoMenu).
 */
void picoplayer_enter(void);

/*
 * Enters the player directly in Game Video (STR/MDEC) mode by mounting the
 * selected .cue image (rawFileIndex from PicoMenu's current SD folder) and
 * scanning all valid STR/FMV movies on the disc.
 */
void picoplayer_enter_game_video(uint16_t rawFileIndex, const char *gameLabel);

/* Shared SD directory loader implemented in main.c (reused by PicoPlayer's
 * TRIANGLE game/media browser so no listing protocol code is duplicated). */
uint16_t pmLoadDirectoryListing(uint8_t cmd, uint16_t arg);

/*
 * Advances one video frame, handles input and appends the whole PU-20 UI to
 * `chain`. `buttons`/`prevButtons` are raw active-high getButtons() values.
 * Returns true when the user asked to go back to the PicoMenu.
 */
bool picoplayer_update_and_draw(DMAChain *chain, const TextureInfo *font,
                                uint16_t buttons, uint16_t prevButtons);

/*
 * Presents the completed SoundScope / Fullscreen 24bpp front buffer inside
 * VBlank (immediately after waitForVblank() and before sendLinkedList()).
 */
void picoplayer_present_vblank(void);

/*
 * Presents any pending PiP MDEC video frame IMMEDIATELY AFTER the UI DMA chain
 * finishes inside VBlank (t = 0.3..5.2 ms, well before the raster reaches the
 * PiP viewport at y=161) so BOTH the UI file list AND the PiP video are 100%
 * flicker-free and tear-free!
 */
void picoplayer_post_present(void);

/*
 * Returns true when main.c must wait for a fresh VBlank edge (clear vblank
 * flag first) before dispatching the UI chain and PiP MDEC upload.
 */
bool picoplayer_needs_fresh_vblank(void);

/*
 * True while a video is playing in fullscreen (24bpp). main.c uses this to
 * skip the post-tick pad poll in fullscreen only (2.4 behaviour): that extra
 * getButtons() (~2 ms, interrupts masked) after the FS tick pushes heavy
 * frames across the extra-VBlank present threshold and drops frames.
 */
bool picoplayer_is_video_fullscreen(void);

/* True while the SoundScope visualizer is active (320x240p/320x256p double-buffered disjoint). */
bool picoplayer_is_scope(void);

/* True while audio or video is actively playing (not paused/stopped). */
bool picoplayer_is_playing(void);

/* True while the player is in game-video mode (even paused/stopped). */
bool picoplayer_in_video_mode(void);

/* Restore 640x480i player display after the screensaver (320p). */
void picoplayer_restore_display(void);

/* Leave scope/fullscreen cleanly so the menu screensaver can draw in
 * 640x480i (called by main.c when the player idle timeout fires). */
void picoplayer_prepare_screensaver(void);

/*
 * Two-phase exit so PicoMenu can show a "PicoMenu / Aguarde, carregando..."
 * modal while the RP2040 unmounts the virtual Audio CD and reloads the TOC.
 */
void picoplayer_begin_exit(void);
void picoplayer_finish_exit(void);

/* True when the player requested exit because the CD lid was opened. Cleared
 * on every entry into the player. */
bool picoplayer_exited_by_lid(void);

/* Non-blocking CD lid poll for PicoPlayer (music / video / screensaver). */
bool ppCheckLidOpen(void);

/* Abort the player without touching the mounted SD card / game image when
 * the lid is opened (the RP2040 lid state machine already cleaned up). */
void picoplayer_abort_for_lid(void);

/*
 * Stops playback, mutes CD-DA/I2S capture and restores 320x240p cleanly.
 * Always call this after update_and_draw() returned true.
 */
void picoplayer_exit(void);

#ifdef __cplusplus
}
#endif
