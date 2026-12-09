#include "pm_crc32.h"
#include <stdbool.h>

uint32_t pmCrc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

bool pmParseHex32(const uint8_t *s, uint32_t n, uint32_t *out) {
    uint32_t v = 0; uint32_t i = 0;
    if (n >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { i = 2; }
    bool any = false;
    for (; i < n; i++) {
        uint8_t c = s[i]; int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | (uint32_t)d; any = true;
    }
    if (!any) return false;
    *out = v; return true;
}

bool pmValidateCfgCrc(const uint8_t *buf, uint32_t len) {
    uint32_t bodyLen = len; uint32_t crcField = 0; bool haveCrc = false;
    for (uint32_t i = 0; i + 5 <= len; i++) {
        if (buf[i] == '\n' && buf[i+1] == 'r' && buf[i+2] == 'e' && buf[i+3] == 'v' && buf[i+4] == '=') { bodyLen = i + 1u; break; }
        if (buf[i] == 'r' && i == 0 && len > 3 && buf[1] == 'e' && buf[2] == 'v' && buf[3] == '=') { bodyLen = 0; break; }
    }
    for (uint32_t i = 0; i + 7 <= len; i++) {
        if (buf[i] == 'c' && buf[i+1] == 'r' && buf[i+2] == 'c' && buf[i+3] == '3' && buf[i+4] == '2' && buf[i+5] == '=') {
            uint32_t j = i + 6; uint32_t k = j; while (k < len && buf[k] != '\n' && buf[k] != '\r') k++;
            if (pmParseHex32(buf + j, k - j, &crcField)) haveCrc = true;
            break;
        }
    }
    if (!haveCrc) return false;
    return pmCrc32(buf, bodyLen) == crcField;
}
