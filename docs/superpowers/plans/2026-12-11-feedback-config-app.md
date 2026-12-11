# Feedback, Output Modes & Locked Config App — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The reader beeps and blinks an external LED on each read. It types either the card UID (the default) or a value stored on the card. A locked Rust desktop app configures it and writes values.

**Architecture:** The firmware keeps its single polling loop. All new pure logic goes into header-only `lib/` units, which are unit-tested on the host the same way `UidFormat` is. `main.cpp` wires those units to the RC522, TinyUSB HID, EEPROM, LED and buzzer. The Rust app in `app/` splits into a pure `protocol` module and a `link` module, both unit-tested, and an egui UI with serial I/O on a worker thread.

**Tech Stack:** PlatformIO + earlephilhower arduino-pico (EEPROM, `rp2040.getChipID()`/`hwrand32()`), MFRC522, Adafruit TinyUSB, Unity. Rust: eframe/egui, serialport, hmac, sha2, hex, rand.

**Spec:** `docs/superpowers/specs/2026-12-11-feedback-config-app-design.md`

## Global Constraints

- Pins: LED **GP5** (active high), active buzzer **GP6** (active high, through NPN). RC522 pins are unchanged.
- Default mode is **UID**. Blank or invalid EEPROM means UID mode, unprovisioned.
- Card value: MIFARE Classic 1K, key A `FF FF FF FF FF FF`, **blocks 4, 5, 6** only. Layout: `[0]=0xA5`, `[1]=n`, `[2..2+n]` = value, rest `0x00`. Max **46** chars, printable ASCII **0x20–0x7E**.
- `K = HMAC-SHA256(master[32], chipID[8])`. App proof is `HMAC(K, "APP" ‖ nonceD[8])`; device proof is `HMAC(K, "DEV" ‖ nonceA[8])`.
- Protocol lines start with `@`. The app ignores every other line. 115200 baud, `\n`-terminated.
- Session ends when DTR drops or after **10 min** with no commands. Write and read wait **10 s** for a card.
- The firmware never contains the master secret. `app/secret.key` is gitignored.
- Rust builds use `CARGO_HOME=/Volumes/RFIDDev/cargo-home`. `pio` is at `~/.platformio/penv/bin/pio`.

**Shared test vectors** (master = bytes `00..1f`, chipID = `0102030405060708`, nonceD = `0011223344556677`, nonceA = `8899aabbccddeeff`):
- `K = 5ea9633fb4bd1788197520638af1f7a6f31ebe0ab983ff0f1f20db34c8b804b0`
- app proof = `a553fed68c401f092d9c97794fbf3fa39e0ed9c95099e7056808b12d7c59f8b4`
- dev proof = `aefddf5e0631ef9ee6be8f10e53b7b94d551292384c07c8e97ba3e3be5f43374`

## Review Focus

1. **A card pulled away halfway through a write** must report an error, not "written". This is covered by the read-back verify in Task 5 (on device), and the app shows whatever error text the reader sends.
2. **A non-Classic card (NTAG or Ultralight) in value mode** must type its UID with the fallback beep, never hang. Task 5 treats any auth or read failure as "no value". `decodeCardValue` rejects bad magic or length (Task 2 tests).
3. **Control characters or over-length values reaching the firmware** (newline, tab, 47+ chars). The app and `validateCardValue` both reject them (Task 2 and Task 6 tests).
4. **Diagnostic heartbeat lines between protocol replies.** The app's line filter drops them (Task 6 test `ignores_non_protocol_lines`).
5. **Mixed-case hex and stray `\r` in commands.** `parseCommand` trims `\r` and accepts upper- or lower-case hex (Task 4 tests).

---

### Task 1: SHA-256 + HMAC (`lib/Sha256Hmac`)

**Files:** Create `lib/Sha256Hmac/Sha256Hmac.h`, `test/test_crypto/test_crypto.cpp`

**Interfaces — Produces:**
- `void sha256(const uint8_t* data, size_t len, uint8_t out[32]);`
- `void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t msgLen, uint8_t out[32]);`
- `bool constTimeEq(const uint8_t* a, const uint8_t* b, size_t n);`

- [ ] Tests: `sha256("abc")` = `ba7816bf…20015ad`; RFC 4231 case 1 = `b0344c61…2e32cff7`; case 2 (`"Jefe"`) = `5bdcc146…64ec3843`; 131-byte key case = `60e43159…0ee37f54`; shared vector `K`; `constTimeEq` true/false.
- [ ] Run `pio test -e native -f test_crypto` → FAIL (header missing).
- [ ] Implement as a header-only file with `inline` functions. Use standard FIPS 180-4 SHA-256 (with a streaming context, needed by HMAC), and HMAC per RFC 2104 (hash any key longer than 64 bytes first).
- [ ] Run tests → PASS. Commit.

### Task 2: Card value layout (`lib/CardValue`)

**Files:** Create `lib/CardValue/CardValue.h`, `test/test_cardvalue/test_cardvalue.cpp`

**Interfaces — Produces:**
- `constexpr size_t CARD_VALUE_MAX = 46; constexpr uint8_t CARD_VALUE_MAGIC = 0xA5;`
- `bool validateCardValue(const char* s, size_t len);` — true when len ≤ 46 and every char is 0x20–0x7E (an empty value is valid)
- `bool encodeCardValue(const char* s, size_t len, uint8_t out[48]);` — false when invalid
- `bool decodeCardValue(const uint8_t in[48], char out[CARD_VALUE_MAX + 1], size_t* len);` — false on bad magic, n > 46, or a non-printable byte

- [ ] Tests: round-trip `"EMP-0042"`; 46 chars OK, 47 rejected; `"\n"` and `"\t"` rejected; `0xC3` rejected; an all-zero block decodes as false; magic with n=47 decodes as false; encoded bytes after the value are zero.
- [ ] Run → FAIL, implement, run → PASS. Commit.

### Task 3: ASCII → HID keycode (`lib/AsciiHid`)

**Files:** Create `lib/AsciiHid/AsciiHid.h`, `test/test_asciihid/test_asciihid.cpp`

**Interfaces — Produces:** `bool asciiToHid(char c, uint8_t* keycode, bool* shift);` for a US layout. Returns false outside 0x20–0x7E. Uses numeric keycode values (the HID usage table) so the native build doesn't need TinyUSB.

- [ ] Tests: `'a'`→0x04 no shift; `'A'`→0x04 shift; `'0'`→0x27; `'1'`→0x1E; `' '`→0x2C; `'!'`→0x1E shift; `'-'`→0x2D; `'_'`→0x2D shift; `'~'`→0x35 shift; `'\n'`→false.
- [ ] Run → FAIL, implement (letters and digits by arithmetic, a small table for punctuation), run → PASS. Commit.

### Task 4: Protocol parsing (`lib/Protocol`)

**Files:** Create `lib/Protocol/Protocol.h`, `test/test_protocol/test_protocol.cpp`

**Interfaces — Produces:**
- `int hexDecode(const char* hex, size_t hexLen, uint8_t* out, size_t outMax);` — returns the byte count, or -1 on odd length, a bad character, or overflow. Accepts both cases.
- `void hexEncode(const uint8_t* in, size_t len, char* out);` — lowercase, NUL-terminated
- `enum class Cmd { Hello, Prov, Auth, Get, Mode, Write, Read, Unknown };`
- `struct Parsed { Cmd cmd; const char* arg1; size_t arg1Len; const char* arg2; size_t arg2Len; };`
- `Parsed parseCommand(char* line);` — trims a trailing `\r` and `\n`, requires a leading `@`, splits on single spaces into at most two args

- [ ] Tests: `"@HELLO\r"`→Hello; `"@AUTH 8899aabbccddeeff A553…"`→Auth with both args and their lengths; `"@MODE value"`; `"@WRITE "` (empty arg) → Write with arg1Len 0; `"HELLO"` (no @) → Unknown; `hexDecode("0aFF")`→{0x0a,0xff}; odd length → -1; `"zz"` → -1.
- [ ] Run → FAIL, implement, run → PASS. Commit.

### Task 5: Firmware integration (`src/main.cpp`)

**Files:** Modify `src/main.cpp`. Possibly modify `platformio.ini` (no new deps expected; EEPROM ships with the core).

**Interfaces — Consumes:** everything from Tasks 1–4, plus `formatDecimal10`.

The firmware is organised in sections of `main.cpp`; each is a `static` function:
- **Feedback:** `feedback(Fx)` with `enum class Fx { Ok, Fallback, Written, Error }`, plus `setWaitLed(bool)`. LED and buzzer pulse together (Ok 1×120 ms, Fallback 2×80 ms, Written 1×400 ms, Error 3×60 ms, with 80 ms gaps).
- **Config:** `struct Config { uint32_t magic; uint8_t version; uint8_t mode; uint8_t hasKey; uint8_t key[32]; }`. `loadConfig()` applies defaults when the magic is not `'RFC1'` or the version is not 1. `saveConfig()` calls `EEPROM.put` + `commit`.
- **Typing:** `typeString(const char*, size_t)` uses `asciiToHid` with the Shift modifier (`KEYBOARD_MODIFIER_LEFTSHIFT`), then `tapKey(HID_KEY_ENTER)`.
- **Card I/O:** `bool readCardValue(char* out, size_t* len)`, which authenticates block 7's sector with key A, reads blocks 4–6 and decodes. `bool writeCardValue(const uint8_t blk[48], const char** err)`, which authenticates, writes 4–6, reads back and compares. Both end with `PICC_HaltA` + `PCD_StopCrypto1`.
- **Session:** `authed`, `nonceD[8]`, `lastCmdMs`. The chip ID is parsed from `rp2040.getChipID()` (16 hex chars). Drop the session when `!Serial` (DTR low) or after 10 min idle.
- **Commands:** `handleLine(char*)`, using the Protocol and Error replies in the spec, e.g. `@ERR locked`, `@ERR auth`, `@ERR arg`, `@ERR timeout`. `@PROV` is accepted only when `hasKey == 0` and is followed by `@OK`. `@ID` replies with mode `uid|value`.
- **Write/read wait:** `waitForCard(10000)` keeps the LED on and runs no HID typing, then gives Written or Error feedback.
- **Loop:** read serial lines into a 160-byte buffer. When a card is tapped, UID mode types the decimal UID with Ok. Value mode types the value with Ok, or else the UID with Fallback. Keep the heartbeat and the `CARD read` logs (they have no `@` prefix).

- [ ] Run `pio run -e waveshare_rp2040_zero` → builds with no warnings from new code.
- [ ] Run `pio test -e native` → all suites PASS.
- [ ] Commit.

### Task 6: Rust app (`app/`)

**Files:** Create `app/Cargo.toml`, `app/build.rs`, `app/src/main.rs`, `app/src/protocol.rs`, `app/src/link.rs`, `app/src/ui.rs`, `app/.gitignore` (`/target`, `secret.key`). Modify the root `.gitignore` (`._*`).

**Interfaces — Produces:**
- `protocol.rs` (pure):
  - `device_key(master: &[u8;32], chip_id: &[u8;8]) -> [u8;32]`
  - `app_proof(k, nonce_d: &[u8;8]) -> [u8;32]`
  - `dev_proof(k, nonce_a) -> [u8;32]`
  - `validate_value(&str) -> Result<(), ValueError>` (`TooLong(usize)` or `BadChar(char)`)
  - `parse_id(line) -> Option<DeviceId { chip_id:[u8;8], nonce:[u8;8], fw:String, provisioned:bool, mode:Mode }>`
  - `is_protocol_line(&str) -> bool`
- `link.rs`: `Link::open(port: &str) -> Result<Link>`, which sets DTR and sends the HELLO handshake.
  - `Link::authenticate(&mut self, master) -> Result<DeviceId>`, which fails with "Not your reader" when the device proof mismatches.
  - `provision(&mut self, master)`, `get_mode()`, `set_mode(Mode)`, `write_value(&str)` and `read_value() -> Option<String>`.
  - Replies are read with a filter that skips lines without `@`. Timeout: 3 s, or 12 s for write and read.
- `build.rs`: reads `secret.key` (64 hex chars) and writes `OUT_DIR/secret.rs` with `pub const MASTER: [u8;32]`. If the file is missing, it fails the build with "run: cargo run --bin genkey > secret.key". There is a tiny `src/bin/genkey.rs` that prints 32 random bytes as hex.
- `ui.rs`: eframe app laid out as in the spec (Reader, Output mode, Write card). The worker thread owns the `Link`; the UI sends `Job`s over an mpsc channel and gets results back. Ports are auto-picked by USB VID `0x2E8A`.

- [ ] Tests in `protocol.rs`: `device_key`, `app_proof` and `dev_proof` match the shared vectors; `validate_value` accepts 46 chars and rejects 47 and `"a\n"`; `parse_id("@ID 0102030405060708 0011223344556677 2.0 1 value")` parses; `ignores_non_protocol_lines` (`"VersionReg=0x92 …"` → false).
- [ ] Run `CARGO_HOME=/Volumes/RFIDDev/cargo-home cargo test` in `app/` → FAIL, then implement, then PASS.
- [ ] `cargo build --release` succeeds. Commit (without `secret.key`).

### Task 7: Docs

**Files:** Modify `README.md`.

- [ ] Add: LED/buzzer wiring (with the transistor pinout notes), the feedback table, output modes, card value limits and the US layout assumption, app setup (`genkey`, build, provision), the lock's security limits, and the dev image note. Fix the endianness description to little-endian (`02 5B 27 04 → 0069688066`).
- [ ] Commit.
