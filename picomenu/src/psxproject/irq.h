#pragma once
#include <stdbool.h>
#include <stdint.h>

extern volatile bool vblank;
extern volatile uint32_t g_vblankCounter;

void initIRQ(void);
void interruptHandlerFunction(void *arg);
void handleCDROMIRQ(void);
void waitForVblank(void);
