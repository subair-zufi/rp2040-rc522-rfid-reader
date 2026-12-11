#pragma once
// Line protocol between the reader and the desktop app (see design spec).
// Every protocol line starts with '@'; anything else is diagnostic output.
#include <stdint.h>
#include <stddef.h>
#include <string.h>

enum class Cmd { Hello, Prov, Auth, Get, Mode, Write, Read, Unknown };

struct Parsed {
    Cmd cmd;
    const char* arg1; size_t arg1Len;
    const char* arg2; size_t arg2Len;
};

inline int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Returns the number of bytes written, or -1 on odd length, bad char or overflow.
inline int hexDecode(const char* hex, size_t hexLen, uint8_t* out, size_t outMax) {
    if (hexLen % 2 != 0 || hexLen / 2 > outMax) return -1;
    for (size_t i = 0; i < hexLen / 2; i++) {
        int hi = hexNibble(hex[2 * i]), lo = hexNibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return (int)(hexLen / 2);
}

// Lowercase hex, NUL-terminated. `out` must hold 2*len+1 chars.
inline void hexEncode(const uint8_t* in, size_t len, char* out) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 0x0f];
    }
    out[2 * len] = '\0';
}

// Parses in place (trims trailing CR/LF). Args point into `line`.
inline Parsed parseCommand(char* line) {
    Parsed p = {Cmd::Unknown, "", 0, "", 0};
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = '\0';
    if (n == 0 || line[0] != '@') return p;

    char* name = line + 1;
    char* sp1 = strchr(name, ' ');
    size_t nameLen = sp1 ? (size_t)(sp1 - name) : strlen(name);
    if (sp1) {
        p.arg1 = sp1 + 1;
        const char* sp2 = strchr(p.arg1, ' ');
        if (sp2) {
            p.arg1Len = (size_t)(sp2 - p.arg1);
            p.arg2 = sp2 + 1;
            p.arg2Len = strlen(p.arg2);
        } else {
            p.arg1Len = strlen(p.arg1);
        }
    }
    struct { const char* s; Cmd c; } table[] = {
        {"HELLO", Cmd::Hello}, {"PROV", Cmd::Prov}, {"AUTH", Cmd::Auth}, {"GET", Cmd::Get},
        {"MODE", Cmd::Mode},   {"WRITE", Cmd::Write}, {"READ", Cmd::Read}};
    for (auto& t : table)
        if (strlen(t.s) == nameLen && strncmp(t.s, name, nameLen) == 0) p.cmd = t.c;
    return p;
}
