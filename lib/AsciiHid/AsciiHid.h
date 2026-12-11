#pragma once
// Printable ASCII -> USB HID keyboard usage code for a US keyboard layout.
// Numeric usage codes (HID Usage Tables, page 0x07) so the native tests don't
// need TinyUSB.
#include <stdint.h>

inline bool asciiToHid(char ch, uint8_t* keycode, bool* shift) {
    uint8_t c = (uint8_t)ch;
    if (c >= 'a' && c <= 'z') { *keycode = 0x04 + (c - 'a'); *shift = false; return true; }
    if (c >= 'A' && c <= 'Z') { *keycode = 0x04 + (c - 'A'); *shift = true;  return true; }
    if (c >= '1' && c <= '9') { *keycode = 0x1E + (c - '1'); *shift = false; return true; }
    if (c == '0')             { *keycode = 0x27;             *shift = false; return true; }

    // Remaining printable punctuation: {char, keycode, shift}
    static const struct { char c; uint8_t k; bool s; } table[] = {
        {' ', 0x2C, false}, {'!', 0x1E, true},  {'"', 0x34, true},  {'#', 0x20, true},
        {'$', 0x21, true},  {'%', 0x22, true},  {'&', 0x24, true},  {'\'', 0x34, false},
        {'(', 0x26, true},  {')', 0x27, true},  {'*', 0x25, true},  {'+', 0x2E, true},
        {',', 0x36, false}, {'-', 0x2D, false}, {'.', 0x37, false}, {'/', 0x38, false},
        {':', 0x33, true},  {';', 0x33, false}, {'<', 0x36, true},  {'=', 0x2E, false},
        {'>', 0x37, true},  {'?', 0x38, true},  {'@', 0x1F, true},  {'[', 0x2F, false},
        {'\\', 0x31, false},{']', 0x30, false}, {'^', 0x23, true},  {'_', 0x2D, true},
        {'`', 0x35, false}, {'{', 0x2F, true},  {'|', 0x31, true},  {'}', 0x30, true},
        {'~', 0x35, true},
    };
    for (const auto& e : table)
        if (e.c == ch) { *keycode = e.k; *shift = e.s; return true; }
    return false;
}
