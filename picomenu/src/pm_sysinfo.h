#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "gpu.h"

/* Query RP2040 SYS1 telemetry once at boot (populates board/overclock flags). */
void pmSysInfoProbeEarly(void);

/* True when the active RP2040 firmware was compiled with Mechacon Overclock (_OC). */
bool pmSysInfoIsOverclockBuild(void);

/* True when the RP2040 reported an SD card inserted (or telemetry unavailable). */
bool pmSysInfoIsSdPresent(void);

/* Refresh PS1 hardware probe (cached once) + live RP2040 SYS1 telemetry.
 * Call right when opening the System Information screen (while GPU DMA is idle). */
void pmSysInfoOpen(void);

/* Periodically refresh live RP2040 temperature/telemetry while SysInfo stays open. */
void pmSysInfoRefreshLive(void);

/* Render the full System Information screen inside PicoMenu's 320x240 frame. */
void pmSysInfoDraw(DMAChain *chain, const TextureInfo *fontTex, const TextureInfo *logoTex);
