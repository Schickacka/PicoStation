#include "status_led.h"

#include "pico/stdlib.h"
#include "values.h"

namespace picostation {
namespace StatusLed {

namespace {

constexpr uint64_t kLongOnUs = 450000ULL;
constexpr uint64_t kShortOnUs = 120000ULL;
constexpr uint64_t kGapOffUs = 150000ULL;
constexpr uint64_t kPauseOffUs = 900000ULL;

enum class Phase : uint8_t {
    LONG_ON = 0,
    GAP_OFF,
    SHORT_ON,
    CYCLE_PAUSE
};

bool s_active = false;
StatusLedError s_currentErr = StatusLedError::NONE;
Phase s_phase = Phase::LONG_ON;
uint8_t s_shortTotal = 0;
uint8_t s_shortDone = 0;
int8_t s_remainingCycles = 0;
uint64_t s_phaseDeadlineUs = 0;

int8_t cyclesForError(StatusLedError err) {
    switch (err) {
        case StatusLedError::SD_MOUNT_FAIL:
            return -1;
        case StatusLedError::IMAGE_MOUNT_FAIL:
            return 3;
        case StatusLedError::SD_READ_ERROR:
            return 1;
        case StatusLedError::SD_WRITE_ERROR:
            return 2;
        default:
            return 0;
    }
}
uint8_t pulsesForError(StatusLedError err) {
    switch (err) {
        case StatusLedError::SD_MOUNT_FAIL:
            return 1;
        case StatusLedError::IMAGE_MOUNT_FAIL:
            return 2;
        case StatusLedError::SD_READ_ERROR:
            return 3;
        case StatusLedError::SD_WRITE_ERROR:
            return 4;
        default:
            return 0;
    }
}


}  // namespace

void __time_critical_func(setErrPin)(bool on) {
    if (Pin::LED_ERR != Pin::NOT_USED) {
        gpio_put(Pin::LED_ERR, on);
    }
    if (Pin::LED != Pin::NOT_USED) {
        gpio_put(Pin::LED, on);
    }
}

void init() {
    if (Pin::LED_SD != Pin::NOT_USED) {
        gpio_init(Pin::LED_SD);
        gpio_set_dir(Pin::LED_SD, GPIO_OUT);
        gpio_put(Pin::LED_SD, 0);
    }
    if (Pin::LED_ERR != Pin::NOT_USED) {
        gpio_init(Pin::LED_ERR);
        gpio_set_dir(Pin::LED_ERR, GPIO_OUT);
        gpio_put(Pin::LED_ERR, 0);
    }
    if (Pin::LED != Pin::NOT_USED) {
        gpio_init(Pin::LED);
        gpio_set_dir(Pin::LED, GPIO_OUT);
        gpio_put(Pin::LED, 0);
    }
    s_active = false;
    s_currentErr = StatusLedError::NONE;
}

void report(StatusLedError err) {
    if (err == StatusLedError::NONE) {
        clear(s_currentErr);
        return;
    }
    // Persistent mount failure has priority over transient errors.
    if (s_active && s_currentErr == StatusLedError::SD_MOUNT_FAIL && err != StatusLedError::SD_MOUNT_FAIL) {
        return;
    }
    // Avoid restarting an identical active pattern on rapid back-to-back errors.
    if (s_active && s_currentErr == err) {
        return;
    }

    const int8_t cycles = cyclesForError(err);
    if (cycles == 0) {
        return;
    }

    s_currentErr = err;
    s_shortTotal = pulsesForError(err);
    s_shortDone = 0;
    s_remainingCycles = cycles;
    s_phase = Phase::LONG_ON;
    s_phaseDeadlineUs = time_us_64() + kLongOnUs;
    s_active = true;
    setErrPin(true);
}

void clear(StatusLedError err) {
    if (err == StatusLedError::NONE || s_currentErr == err) {
        s_active = false;
        s_currentErr = StatusLedError::NONE;
        s_shortTotal = 0;
        s_shortDone = 0;
        s_remainingCycles = 0;
        setErrPin(false);
    }
}

void __time_critical_func(tick)() {
    if (!s_active) {
        return;
    }

    const uint64_t now = time_us_64();
    if (static_cast<int64_t>(now - s_phaseDeadlineUs) < 0) {
        return;
    }

    switch (s_phase) {
        case Phase::LONG_ON:
            setErrPin(false);
            s_shortDone = 0;
            s_phase = Phase::GAP_OFF;
            s_phaseDeadlineUs = now + kGapOffUs;
            break;

        case Phase::GAP_OFF:
            setErrPin(true);
            s_phase = Phase::SHORT_ON;
            s_phaseDeadlineUs = now + kShortOnUs;
            break;

        case Phase::SHORT_ON:
            setErrPin(false);
            ++s_shortDone;
            if (s_shortDone < s_shortTotal) {
                s_phase = Phase::GAP_OFF;
                s_phaseDeadlineUs = now + kGapOffUs;
            } else {
                s_phase = Phase::CYCLE_PAUSE;
                s_phaseDeadlineUs = now + kPauseOffUs;
            }
            break;

        case Phase::CYCLE_PAUSE:
            if (s_remainingCycles > 0) {
                --s_remainingCycles;
                if (s_remainingCycles == 0) {
                    s_active = false;
                    s_currentErr = StatusLedError::NONE;
                    setErrPin(false);
                    return;
                }
            }
            s_shortDone = 0;
            s_phase = Phase::LONG_ON;
            setErrPin(true);
            s_phaseDeadlineUs = now + kLongOnUs;
            break;
    }
}

}  // namespace StatusLed
}  // namespace picostation
