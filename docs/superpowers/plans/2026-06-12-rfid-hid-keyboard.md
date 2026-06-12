# RFID-to-USB-HID Keyboard Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Firmware for a Waveshare RP2040-Zero that reads RC522 RFID card UIDs and types them to the host as a USB HID keyboard (10-digit zero-padded decimal + Enter).

**Architecture:** Single Arduino sketch on the earlephilhower arduino-pico core. Three isolated concerns: the RC522 driver (MFRC522 over SPI0), a pure `formatDecimal10()` formatter (host-unit-tested), and HID keyboard output via Adafruit TinyUSB (`Adafruit_USBD_HID`). The formatter lives in a header-only library so both the firmware and a native unit-test env can include it.

> **Note:** the core's bundled `Keyboard.h` is broken in the installed build
> (missing `<tusb-hid.h>`), so Task 3 drives HID directly via Adafruit TinyUSB.

**Tech Stack:** PlatformIO, earlephilhower arduino-pico core, Adafruit TinyUSB, `miguelbalboa/MFRC522`, Unity (native tests).

---

## File Structure

- `platformio.ini` — two envs: `waveshare_rp2040_zero` (firmware) and `native` (host unit tests). *Modify existing.*
- `lib/UidFormat/UidFormat.h` — header-only pure formatter. Included by both firmware and tests. *Create.*
- `test/test_formatter/test_formatter.cpp` — Unity tests for the formatter. *Create.*
- `src/main.cpp` — firmware: SPI/RC522 init, main read→format→type loop. *Replace boilerplate.*

---

### Task 0: Initialize git (one-time)

**Files:** none

- [ ] **Step 1: Init repo if needed**

This folder is not yet a git repo. Run:

```bash
git init
git add -A
git commit -m "chore: existing PlatformIO scaffold + design/plan docs"
```

Expected: a first commit containing the scaffold, spec, and this plan.

---

### Task 1: Configure PlatformIO for the RP2040-Zero + native tests

**Files:**
- Modify: `platformio.ini`

- [ ] **Step 1: Replace `platformio.ini` contents**

```ini
; RFID-to-USB-HID keyboard — RP2040-Zero
[env:waveshare_rp2040_zero]
platform = https://github.com/maxgerhardt/platform-raspberrypi.git
board = waveshare_rp2040_zero
framework = arduino
board_build.core = earlephilhower
build_flags = -DUSE_TINYUSB
lib_deps = miguelbalboa/MFRC522@^1.4.2

; Host-side unit tests for the pure formatter
[env:native]
platform = native
test_framework = unity
```

- [ ] **Step 2: Verify the firmware env resolves (downloads core + libs)**

Run: `pio pkg install -e waveshare_rp2040_zero`
Expected: platform, framework, and MFRC522 download without error.

- [ ] **Step 3: Commit**

```bash
git add platformio.ini
git commit -m "build: target RP2040-Zero (earlephilhower) + native test env"
```

---

### Task 2: Pure UID formatter (TDD, host-tested)

**Files:**
- Create: `lib/UidFormat/UidFormat.h`
- Test: `test/test_formatter/test_formatter.cpp`

- [ ] **Step 1: Write the failing test**

Create `test/test_formatter/test_formatter.cpp`:

```cpp
#include <unity.h>
#include <string.h>
#include <UidFormat.h>

void setUp(void) {}
void tearDown(void) {}

void test_all_zero(void) {
    uint8_t uid[4] = {0x00, 0x00, 0x00, 0x00};
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("0000000000", out);
}

void test_example_uid(void) {
    uint8_t uid[4] = {0x04, 0xA3, 0xB2, 0xC1}; // big-endian 0x04A3B2C1
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("0077836993", out);
}

void test_all_ff(void) {
    uint8_t uid[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("4294967295", out);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_all_zero);
    RUN_TEST(test_example_uid);
    RUN_TEST(test_all_ff);
    return UNITY_END();
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `pio test -e native`
Expected: FAIL — `UidFormat.h` not found / `formatDecimal10` undefined.

- [ ] **Step 3: Write the minimal implementation**

Create `lib/UidFormat/UidFormat.h`:

```cpp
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
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `pio test -e native`
Expected: PASS — 3 tests, 0 failures.

- [ ] **Step 5: Commit**

```bash
git add lib/UidFormat/UidFormat.h test/test_formatter/test_formatter.cpp
git commit -m "feat: add 10-digit decimal UID formatter with host unit tests"
```

---

### Task 3: Firmware — RC522 read loop + HID keyboard output

**Files:**
- Modify (replace boilerplate): `src/main.cpp`

> No host unit test for this task — it depends on SPI/RC522/USB hardware.
> Verified on-device in Task 4.

- [ ] **Step 1: Replace `src/main.cpp` contents**

```cpp
#include <Arduino.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Adafruit_TinyUSB.h>
#include <UidFormat.h>

// RC522 wiring on RP2040-Zero (SPI0)
constexpr uint8_t PIN_SS   = 1; // GP1  SDA/CS
constexpr uint8_t PIN_RST  = 0; // GP0  RST
constexpr uint8_t PIN_SCK  = 2; // GP2  SCK
constexpr uint8_t PIN_MOSI = 3; // GP3  MOSI (SPI0 TX)
constexpr uint8_t PIN_MISO = 4; // GP4  MISO (SPI0 RX)

constexpr uint32_t DEBOUNCE_MS = 1000; // one tap = one output
constexpr uint8_t  KEY_GAP_MS  = 8;    // press/release pacing per key

MFRC522 rfid(PIN_SS, PIN_RST);

// USB HID keyboard (single report, no report ID)
static const uint8_t HID_REPORT[] = {TUD_HID_REPORT_DESC_KEYBOARD()};
Adafruit_USBD_HID usb_hid(HID_REPORT, sizeof(HID_REPORT),
                          HID_ITF_PROTOCOL_KEYBOARD, 2, false);

// Tap a single HID keycode (press then release).
static void tapKey(uint8_t keycode) {
  uint8_t kc[6] = {keycode, 0, 0, 0, 0, 0};
  while (!usb_hid.ready()) delay(1);
  usb_hid.keyboardReport(0, 0, kc);
  delay(KEY_GAP_MS);
  while (!usb_hid.ready()) delay(1);
  usb_hid.keyboardRelease(0);
  delay(KEY_GAP_MS);
}

// HID keycode for an ASCII digit '0'-'9'.
static uint8_t digitKeycode(char d) {
  return (d == '0') ? HID_KEY_0 : (uint8_t)(HID_KEY_1 + (d - '1'));
}

void setup() {
  // Route SPI0 to the wired pins BEFORE SPI.begin().
  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  SPI.setRX(PIN_MISO);
  SPI.begin();

  rfid.PCD_Init();

  usb_hid.begin();
  while (!TinyUSBDevice.mounted()) delay(1); // wait until host enumerates us
}

void loop() {
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  if (rfid.uid.size >= 4) {
    char out[11];
    formatDecimal10(rfid.uid.uidByte, out);
    for (uint8_t i = 0; i < 10; i++) {
      tapKey(digitKeycode(out[i]));
    }
    tapKey(HID_KEY_ENTER);
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  delay(DEBOUNCE_MS);
}
```

- [ ] **Step 2: Build the firmware**

Run: `pio run -e waveshare_rp2040_zero`
Expected: SUCCESS — produces `.pio/build/waveshare_rp2040_zero/firmware.uf2`.

- [ ] **Step 3: Commit**

```bash
git add src/main.cpp
git commit -m "feat: RC522 read loop typing UID as HID keyboard"
```

---

### Task 4: On-device verification

**Files:** none (manual hardware test)

- [ ] **Step 1: Wire the RC522 to the RP2040-Zero**

| RC522 | RP2040-Zero |
|---|---|
| SDA  | GP1 |
| SCK  | GP2 |
| MOSI | GP3 |
| MISO | GP4 |
| RST  | GP0 |
| 3.3V | 3V3 (⚠ never 5V) |
| GND  | GND |
| IRQ  | (leave unconnected) |

- [ ] **Step 2: Flash**

Put the board in BOOTSEL mode (it mounts as `RPI-RP2`), then run:
Run: `pio run -e waveshare_rp2040_zero -t upload`
Expected: upload completes; board re-enumerates as a USB keyboard.

- [ ] **Step 3: Functional check**

Open a text editor / a focused text field, then:
- Tap a card → confirm exactly 10 digits followed by a newline appear.
- Tap a second card → confirm its digits land on the next line.
- Hold the first card on the reader → confirm only ONE line is produced (debounce).

Expected: all three behaviors hold.

- [ ] **Step 4: Commit any tweaks**

If pin assignments or debounce timing were adjusted during testing:

```bash
git add src/main.cpp
git commit -m "fix: adjust pins/debounce after on-device verification"
```

---

## Self-Review Notes

- **Spec coverage:** format (Task 2), Enter suffix (Task 3 `'\n'`), debounce (Task 3 `DEBOUNCE_MS`), earlephilhower core + TinyUSB (Task 1), wiring (Task 4), flashing (Task 4), unit tests for the three spec cases (Task 2). All covered.
- **Type consistency:** `formatDecimal10(const uint8_t[4], char[11])` used identically in the header, the tests, and `main.cpp`. `rfid.uid.uidByte` is a `byte[]` (≥4 elements, guarded by `uid.size >= 4`).
- **No placeholders:** every code/command step is concrete.
