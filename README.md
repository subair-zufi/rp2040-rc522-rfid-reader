# RP2040 RC522 USB Host — RFID-to-Keyboard

Turn a **Waveshare RP2040-Zero** and an **MFRC522 (RC522)** RFID module into a
plug-and-play USB RFID reader. Tap a 13.56 MHz card and the board "types" the
card's UID — as a fixed 10-digit number followed by **Enter** — into whatever
has keyboard focus on the host.

No drivers, no app, no config. The host (PC, Mac, or Android) just sees a
standard USB HID keyboard, exactly like a commercial USB RFID reader.

## How it works

On each card tap:

1. The RC522 detects an ISO 14443A card and reads its 4-byte UID.
2. The firmware converts the UID to a **fixed 10-digit, zero-padded decimal**
   string. The 4 bytes are read as a single big-endian 32-bit integer
   (`byte0<<24 | byte1<<16 | byte2<<8 | byte3`), then printed zero-padded.
   - Example: UID `04 A3 B2 C1` → `0077836993`
3. The firmware "types" the digits followed by **Enter** over USB HID.
4. A ~1 second debounce guarantees one physical tap = exactly one line of
   output, even if the card is held on the reader.

## Hardware

- Waveshare **RP2040-Zero**
- **MFRC522 / RC522** RFID module (13.56 MHz)
- 8 jumper wires
- ISO 14443A cards or tags (MIFARE Classic, etc.)

## Wiring

The RC522 connects to the RP2040-Zero over **SPI0**. The image below shows the
exact connections.

![RP2040-Zero to RC522 wiring](docs/wiring.png)

| RC522 pin    | RP2040-Zero | Function                                          |
| ------------ | ----------- | ------------------------------------------------- |
| SDA (SS/CS)  | **GP1**     | SPI chip select                                   |
| SCK          | **GP2**     | SPI clock (SPI0 SCK)                              |
| MOSI         | **GP3**     | SPI0 TX (data to RC522)                           |
| MISO         | **GP4**     | SPI0 RX (data from RC522)                         |
| RST          | **GP0**     | Reset                                             |
| IRQ          | —           | Not connected                                     |
| 3.3V         | **3V3**     | ⚠️ **3.3V ONLY** — 5V can permanently damage the RC522 |
| GND          | **GND**     | Ground                                            |

> ⚠️ Power the RC522 from **3V3**, never from **5V**. The RC522 is a 3.3V part.

## Software

Built with [PlatformIO](https://platformio.org/) on the
[earlephilhower `arduino-pico`](https://github.com/earlephilhower/arduino-pico)
core (not the official mbed core).

| Component | Choice |
| --- | --- |
| Core | earlephilhower `arduino-pico` (native `waveshare_rp2040_zero` board) |
| RFID library | [`miguelbalboa/MFRC522`](https://github.com/miguelbalboa/rfid) |
| USB HID | Adafruit TinyUSB (`Adafruit_USBD_HID`, built with `-DUSE_TINYUSB`) |

> **Note:** HID is driven directly via Adafruit TinyUSB rather than the core's
> bundled `Keyboard.h`, which is broken in the installed core build (it
> `#include`s a missing `<tusb-hid.h>`). We build a keyboard report descriptor
> and tap one keycode at a time.

## Build & flash

1. Install [PlatformIO](https://platformio.org/install).
2. Put the board into **BOOTSEL** mode (hold BOOT while plugging in USB, or
   while pressing RESET). It mounts as the `RPI-RP2` mass-storage drive.
3. Build and upload — PlatformIO copies the generated `.uf2` automatically:

   ```bash
   pio run -t upload
   ```

4. Open a serial monitor (115200 baud) for the diagnostic heartbeat:

   ```bash
   pio device monitor -b 115200
   ```

## Usage

1. Plug the board into a USB host.
2. Open any text field (a text editor, a login box, a spreadsheet cell…).
3. Tap a card on the RC522. The 10-digit UID + newline is typed automatically.

## Diagnostics

Every ~2 seconds the firmware prints an RC522 status line over Serial that
verifies the SPI link and that register **writes** stick (not just reads):

```
VersionReg=0x92  CommandReg=0x20  TxControlReg=0x83  antennaField=ON
  -> Field ON. Tap an ISO14443A card now.
```

- `VersionReg=0x00` or `0xFF` → **no SPI link** (check all wiring/power).
- `antennaField=OFF` → SPI **writes** are failing — usually a loose
  `MOSI=GP3` or `SCK=GP2`, wires that are too long, or noise.

## Testing

The UID formatter is a pure function isolated in `lib/UidFormat/UidFormat.h`, so
it can be unit-tested on the host (no hardware needed):

```bash
pio test -e native
```

Covered cases:

| UID            | Output       |
| -------------- | ------------ |
| `00 00 00 00`  | `0000000000` |
| `04 A3 B2 C1`  | `0077836993` |
| `FF FF FF FF`  | `4294967295` |

## Project layout

```
src/main.cpp                 Firmware: RC522 → format → USB HID keyboard
lib/UidFormat/UidFormat.h    Pure UID-to-decimal formatter (unit tested)
test/test_formatter/         Host-side unit tests
docs/                        Design spec, plan, and wiring image
platformio.ini               Board, core, and dependency config
```

## Notes & limitations

- Designed for **4-byte UIDs**. The big-endian byte order and 10-digit width
  are isolated in `formatDecimal10()` so they're trivial to change (e.g. for
  little-endian or 7-byte UIDs).
- Intentionally out of scope: LED/buzzer feedback, card whitelists, runtime
  configuration. Easy to add later given the isolated formatter.

## License

Add your preferred license here (e.g. MIT).
