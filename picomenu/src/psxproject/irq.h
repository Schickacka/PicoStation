#pragma once
#include <stdbool.h>
#include <stdint.h>

extern volatile bool vblank;
extern volatile uint32_t g_vblankCounter;
/* Timer2 overflow extension counter (incremented by the one-shot Timer2 IRQ
 * armed by the PicoPlayer video engine for tick instrumentation; the menu
 * itself never enables IRQ_TIMER2 in initIRQ). */
extern volatile uint32_t g_timer2Ext;

void initIRQ(void);
void interruptHandlerFunction(void *arg);
void handleCDROMIRQ(void);
void waitForVblank(void);
