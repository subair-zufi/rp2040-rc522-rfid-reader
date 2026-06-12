#pragma once
#include <stdint.h>
#include <stdio.h>

// Convert a 4-byte RFID UID (big-endian / MSB first) into a 10-digit,
// zero-padded decimal string. `out` must hold at least 11 bytes
// (10 digits + null terminator).
inline void formatDecimal10(const uint8_t uid[4], char out[11]) {
    uint32_t value = ((uint32_t)uid[0] << 24) |
                     ((uint32_t)uid[1] << 16) |
                     ((uint32_t)uid[2] << 8)  |
                     ((uint32_t)uid[3]);
    snprintf(out, 11, "%010lu", (unsigned long)value);
}
