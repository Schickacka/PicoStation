#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "edc.h"
#include "picostation.h"
#include "picostation_pinout.h"
#include "pseudo_atomics.h"
#include "values.h"
#include <cstdio>
#include <csignal>

volatile int c_sectorMax = 333000;  // 74:00:00

int main() {
    vreg_set_voltage(VREG_VOLTAGE_1_15);  // Increase the VREG voltage to 1.15V for the faster clock speed
    sleep_ms(100); // Wait for the voltage to stabilize

    if (!set_sys_clock_khz(271200, true) || clock_get_hz(clk_sys) != 271200000u) {
        // PLL lock failed: halt with visible LED blink instead of driving PWMs/PIO off-spec.
#if defined(PICO_DEFAULT_LED_PIN)
        gpio_init(PICO_DEFAULT_LED_PIN);
        gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
#if defined(GPIO_LED_ERR) && (GPIO_LED_ERR < 30)
        gpio_init(GPIO_LED_ERR);
        gpio_set_dir(GPIO_LED_ERR, GPIO_OUT);
#endif
#if defined(PICO_DEFAULT_LED_PIN) || (defined(GPIO_LED_ERR) && (GPIO_LED_ERR < 30))
        while (true) {
#if defined(PICO_DEFAULT_LED_PIN)
            gpio_put(PICO_DEFAULT_LED_PIN, 1);
#endif
#if defined(GPIO_LED_ERR) && (GPIO_LED_ERR < 30)
            gpio_put(GPIO_LED_ERR, 1);
#endif
            sleep_ms(120);
#if defined(PICO_DEFAULT_LED_PIN)
            gpio_put(PICO_DEFAULT_LED_PIN, 0);
#endif
#if defined(GPIO_LED_ERR) && (GPIO_LED_ERR < 30)
            gpio_put(GPIO_LED_ERR, 0);
#endif
            sleep_ms(120);
        }
#else
        while (true) {
            tight_loop_contents();
        }
#endif
    }

    initPseudoAtomics();
    eccedc_init();

    picostation::initHW();
    multicore_launch_core1(picostation::core1Entry);  // I2S Thread

    picostation::core0Entry();  // Reset, playback speed, Sled, soct, subq
    __builtin_unreachable();
}
