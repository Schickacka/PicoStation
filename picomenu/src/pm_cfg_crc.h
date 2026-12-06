#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uint32_t pmCrc32(const uint8_t *data, uint32_t len);
bool pmParseHex32(const uint8_t *s, uint32_t n, uint32_t *out);
bool pmValidateCfgCrc(const uint8_t *buf, uint32_t len);
#ifdef __cplusplus
}
#endif
