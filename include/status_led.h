#pragma once

#include <stdint.h>

namespace picostation {

enum class StatusLedError : uint8_t {
    NONE = 0,
    SD_MOUNT_FAIL = 1,
    IMAGE_MOUNT_FAIL = 2,
    SD_READ_ERROR = 3,
    SD_WRITE_ERROR = 4
};

namespace StatusLed {

void init();
void setErrPin(bool on);
void report(StatusLedError err);
void clear(StatusLedError err);
void tick();

}  // namespace StatusLed
}  // namespace picostation
