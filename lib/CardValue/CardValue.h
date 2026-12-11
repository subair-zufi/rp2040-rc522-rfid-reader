#pragma once
// Layout of the value stored in MIFARE Classic 1K blocks 4-6 (48 bytes):
//   [0] = 0xA5 magic, [1] = length n, [2..2+n) = printable ASCII, rest 0x00.
#include <stdint.h>
#include <stddef.h>
#include <string.h>

constexpr size_t  CARD_VALUE_MAX   = 46;
constexpr size_t  CARD_VALUE_BYTES = 48;
constexpr uint8_t CARD_VALUE_MAGIC = 0xA5;

inline bool isTypeable(uint8_t c) { return c >= 0x20 && c <= 0x7E; }

// True when len <= 46 and every char is printable ASCII (0x20-0x7E).
inline bool validateCardValue(const char* s, size_t len) {
    if (len > CARD_VALUE_MAX) return false;
    for (size_t i = 0; i < len; i++)
        if (!isTypeable((uint8_t)s[i])) return false;
    return true;
}

inline bool encodeCardValue(const char* s, size_t len, uint8_t out[CARD_VALUE_BYTES]) {
    if (!validateCardValue(s, len)) return false;
    memset(out, 0, CARD_VALUE_BYTES);
    out[0] = CARD_VALUE_MAGIC;
    out[1] = (uint8_t)len;
    memcpy(out + 2, s, len);
    return true;
}

// `out` gets a NUL-terminated copy. False when the card holds no valid value.
inline bool decodeCardValue(const uint8_t in[CARD_VALUE_BYTES], char out[CARD_VALUE_MAX + 1],
                            size_t* len) {
    if (in[0] != CARD_VALUE_MAGIC || in[1] > CARD_VALUE_MAX) return false;
    size_t n = in[1];
    if (!validateCardValue((const char*)in + 2, n)) return false;
    memcpy(out, in + 2, n);
    out[n] = '\0';
    *len = n;
    return true;
}
