# RFID-to-USB-HID Keyboard — Design

**Date:** 2026-06-12
**Status:** Approved
**Target hardware:** Waveshare RP2040-Zero + MFRC522 (RC522) RFID module

## Goal

Build a USB HID **keyboard device** that reads 13.56 MHz RFID cards via an RC522
module and "types" each card's UID into whatever has keyboard focus on the host
(computer or Android), exactly like a commercial USB RFID reader. No drivers,
no app — the host sees a plain keyboard.

## Behavior

On each card tap:

1. RC522 detects a card and reads its 4-byte UID.
2. Firmware converts the UID to a **fixed 10-digit, zero-padded decimal** string.
3. Firmware types the digits followed by **Enter** (newline).
4. A short debounce (~1 s) ensures one physical tap produces exactly one output,
   even if the card is held on the reader.

### UID → string format

- The 4 UID bytes are interpreted as a single 32-bit integer, **big-endian
  (MSB first)**: `byte0<<24 | byte1<<16 | byte2<<8 | byte3`.
- That integer is printed as decimal and zero-padded to 10 characters.
- Example: UID `04 A3 B2 C1` → `0077836993`.
- A 32-bit value maxes at `4294967295` (10 digits), so 10 is always sufficient
  for 4-byte UIDs.

> Byte order and pad width are isolated in one pure function so they are trivial
> to change later (e.g. to little-endian, or to handle 7-byte UIDs).

## Architecture

Single-firmware Arduino sketch, three isolated concerns:

| Unit | Responsibility | Depends on | Testable |
|---|---|---|---|
| **RC522 driver** | Detect card present, read 4-byte UID over SPI0 | `MFRC522` lib, SPI | On-device only |
| **Formatter** (`formatDecimal10`) | UID bytes → 10-digit zero-padded decimal string | nothing (pure) | Host unit test |
| **HID output** | Type a string + Enter as a USB keyboard | `Keyboard.h` / TinyUSB | On-device only |

### Data flow (main loop)

```
loop():
  if RC522 reports a NEW card AND UID read succeeds:
      uid[4]  = card UID bytes
      s       = formatDecimal10(uid)      // e.g. "0077836993"
      for each digit in s: tapKey(digit)  // press+release HID keycode
      tapKey(ENTER)
      halt the card (PICC_HaltA / stop crypto)
      delay(debounce ~1000 ms)
```

## Firmware stack

- **Core:** earlephilhower `arduino-pico` (NOT the official mbed core) — provides
  Adafruit TinyUSB and a native `waveshare_rp2040_zero` board definition.
- **RFID library:** `miguelbalboa/MFRC522`.
- **USB device class:** HID keyboard via **Adafruit TinyUSB** (`Adafruit_USBD_HID`,
  `-DUSE_TINYUSB`). The core's bundled `Keyboard.h` wrapper is broken in the
  installed core build (it `#include`s a missing `<tusb-hid.h>`), so we drive HID
  directly: build a keyboard report descriptor and tap one keycode at a time.

### `platformio.ini`

```ini
[env:waveshare_rp2040_zero]
platform = https://github.com/maxgerhardt/platform-raspberrypi.git
board = waveshare_rp2040_zero
framework = arduino
board_build.core = earlephilhower
build_flags = -DUSE_TINYUSB
lib_deps = miguelbalboa/MFRC522@^1.4.2
```

The existing scaffold's `[env:nanorp2040connect]` block is replaced — it targets
the wrong board and the wrong (mbed) core.

## Wiring (RC522 → RP2040-Zero, SPI0)

| RC522 pin | RP2040-Zero | Notes |
|---|---|---|
| SDA (SS/CS) | GP1 | chip select |
| SCK | GP2 | SPI clock (SPI0 SCK) |
| MOSI | GP3 | SPI0 TX |
| MISO | GP4 | SPI0 RX |
| RST | GP0 | reset |
| IRQ | — | not connected |
| 3.3V | **3V3** | ⚠️ 3.3V ONLY — 5V can damage the RC522 |
| GND | GND | ground |

Firmware must configure SPI0 to these pins (`SPI.setRX(4)`, `SPI.setTX(3)`,
`SPI.setSCK(2)`) before `SPI.begin()`, and pass SS=GP1, RST=GP0 to MFRC522.

## Flashing

Board enters BOOTSEL mode → mounts as `RPI-RP2` mass storage. `pio run -t upload`
copies the generated `.uf2` automatically. (Board was already in BOOTSEL during
design.)

## Testing

- **Unit (host):** `formatDecimal10()` against known cases:
  - `00 00 00 00` → `0000000000`
  - `04 A3 B2 C1` → `0077836993`
  - `FF FF FF FF` → `4294967295`
- **Manual (on device):** open a text editor, tap a card, confirm 10 digits +
  newline appear; tap a second card, confirm it lands on a new line; hold a card
  and confirm only one line is produced (debounce works).

## Out of scope (YAGNI)

LED/buzzer feedback, multi-card config/whitelist, serial debug menu, 7-byte UID
support, configurable output format at runtime. All easy to add later given the
isolated formatter.
