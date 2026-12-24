#pragma once
#include <stdbool.h>
#include "gpu.h"

void pmPadTestEnter(void);
void pmPadTestLeave(void);
bool pmPadTestHasActivity(void);
bool pmPadTestPollAnyWake(void);
void pmPadTestOnScreensaverWake(void);
bool pmPadTestDrawAndUpdate(DMAChain *chain, const TextureInfo *font,
                            void (*sfxClick)(void), void (*sfxSlide)(void));
