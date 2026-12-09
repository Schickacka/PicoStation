/* SPDX-License-Identifier: 0BSD */
/* Minimal diagnostic LED signalling (PicoStation GPIO_LED=25). */
#include "diag.h"
#include "pico/stdlib.h"

#ifndef BOOTLOADER_USE_LED
#define BOOTLOADER_USE_LED 1
#endif
#ifndef BOOTLOADER_LED_PIN
#define BOOTLOADER_LED_PIN 25
#endif

void diag_init(void) {
#if BOOTLOADER_USE_LED
    gpio_init(BOOTLOADER_LED_PIN);
    gpio_set_dir(BOOTLOADER_LED_PIN, GPIO_OUT);
    gpio_put(BOOTLOADER_LED_PIN, 0);
#endif
}

void diag(unsigned int code) {
#if BOOTLOADER_USE_LED
    (void)code;
    gpio_xor_mask(1u << BOOTLOADER_LED_PIN);
#else
    (void)code;
#endif
}

void fatal(unsigned int code) {
    diag_init();
    for (;;) {
        for (unsigned int i = 0; i < code; i++) {
#if BOOTLOADER_USE_LED
            gpio_put(BOOTLOADER_LED_PIN, 1); sleep_ms(80);
            gpio_put(BOOTLOADER_LED_PIN, 0); sleep_ms(80);
#endif
        }
        sleep_ms(600);
    }
}
