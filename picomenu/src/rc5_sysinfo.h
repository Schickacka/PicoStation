#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "gpu.h"

/* Refresh PS1 hardware probe (cached once) + live RP2040 SYS1 telemetry.
 * Call right when opening the System Information screen (while GPU DMA is idle). */
void rc5SysInfoOpen(void);

/* Periodically refresh live RP2040 temperature/telemetry while SysInfo stays open. */
void rc5SysInfoRefreshLive(void);

/* Render the full System Information screen inside PicoMenu's 320x240 frame. */
void rc5SysInfoDraw(DMAChain *chain, const TextureInfo *fontTex, const TextureInfo *logoTex);
