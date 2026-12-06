#pragma once
#include <stddef.h>
#include <stdint.h>
/* Standard IEEE 802.3 CRC-32 (same as zlib.crc32). */
uint32_t pmCrc32(const uint8_t *data, size_t len);
