#pragma once
#include <stdint.h>
#include <stdio.h>

// Convert a 4-byte RFID UID into a 10-digit, zero-padded decimal string,
// reading the bytes in little-endian order (uid[0] = least significant).
// The RC522 returns the UID in big-endian byte order (uid[0] first, MSB
// first); reversing the bytes here yields the little-endian decimal that
// common access-control systems print on the card.
//   e.g. UID bytes 02 5B 27 04  ->  reversed 04 27 5B 02  =  0069688066
// `out` must hold at least 11 bytes (10 digits + null terminator).
inline void formatDecimal10(const uint8_t uid[4], char out[11]) {
    uint32_t value = ((uint32_t)uid[3] << 24) |
                     ((uint32_t)uid[2] << 16) |
                     ((uint32_t)uid[1] << 8)  |
                     ((uint32_t)uid[0]);
    snprintf(out, 11, "%010lu", (unsigned long)value);
}
