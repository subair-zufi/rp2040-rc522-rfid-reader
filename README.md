# RP2040 RC522 USB Host — RFID-to-Keyboard

Turn a **Waveshare RP2040-Zero** and an **MFRC522 (RC522)** RFID module into a
plug-and-play USB RFID reader. Tap a 13.56 MHz card and the board "types" into
whatever has keyboard focus on the host, followed by **Enter**. It types either:

- the card's **UID** as a fixed 10-digit number (the default), or
- a **value you wrote onto the card** with the companion desktop app.

Each read beeps and blinks an external LED.

**Download the app** for macOS, Windows or Linux from the
[download page](https://subair-zufi.github.io/rp2040-rc522-rfid-reader/) or the
[latest release](https://github.com/subair-zufi/rp2040-rc522-rfid-reader/releases/latest).

No drivers are needed for reading. The host (PC, Mac or Android) just sees a
standard USB HID keyboard, exactly like a commercial USB RFID reader. The
desktop app is only needed to change the mode or write cards, and it works only
with readers locked to your key.

## How it works

On each card tap:

1. The RC522 detects an ISO 14443A card and reads its UID.
2. **UID mode (default):** the first 4 UID bytes are read as a **little-endian**
   32-bit integer (`byte3<<24 | byte2<<16 | byte1<<8 | byte0`) and printed as a
   zero-padded 10-digit decimal. This matches the number printed on most
   access-control cards.
   - Example: UID `02 5B 27 04` → `0069688066`
3. **Value mode:** the firmware reads the value stored on the card and types it.
   If the card has no value, or isn't a MIFARE Classic card, it types the UID
   instead and gives the "fallback" double beep. If the card's memory can't be
   read cleanly (a very fast or distant tap), it retries for up to 0.4 s; if it
   still fails it types **nothing** and gives the error beep, so tap again.
   It never types the UID in place of a value it couldn't read.
4. The firmware "types" the text followed by **Enter** over USB HID.
5. A ~1 second debounce guarantees one physical tap = exactly one line of
   output, even if the card is held on the reader.

## Hardware

- Waveshare **RP2040-Zero**
- **MFRC522 / RC522** RFID module (13.56 MHz)
- An LED (any colour) and a **330 Ω** resistor
- An **active** buzzer (3–5 V), an NPN transistor (S8050, PN2222 or 2N2222) and a
  **1 kΩ** resistor
- ISO 14443A cards or tags. Writing values needs **MIFARE Classic 1K** cards,
  which usually come with RC522 kits.

## Wiring

![Wiring: RP2040-Zero, RC522, external LED and active buzzer](docs/wiring.png)

### All connections

| From | To (RP2040-Zero) | Notes |
| --- | --- | --- |
| RC522 SDA (SS/CS) | **GP1** | SPI chip select |
| RC522 SCK | **GP2** | SPI0 clock |
| RC522 MOSI | **GP3** | SPI0 TX |
| RC522 MISO | **GP4** | SPI0 RX |
| RC522 RST | **GP0** | Reset |
| RC522 IRQ | — | Not connected |
| RC522 3.3V | **3V3** | ⚠️ never 5V |
| RC522 GND | **GND** | |
| LED long leg (+) | **GP5** through **330 Ω** | short leg (−) → GND |
| Transistor base (B) | **GP6** through **1 kΩ** | NPN S8050 / PN2222 / 2N2222 |
| Buzzer (+) | **5V** | buzzer (−) → transistor collector (C) |
| Transistor emitter (E) | **GND** | |

All grounds (board, RC522, LED, transistor emitter) are joined.

The diagram is generated: edit `docs/wiring/make_wiring.py`, then run
`python3 docs/wiring/make_wiring.py && docs/wiring/render.sh` (needs Google
Chrome) to rebuild `docs/wiring.svg` and `docs/wiring.png`.

### RC522 (SPI0)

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

### External LED (GP5)

```
GP5 ──[330 Ω]──► LED long leg (+, anode)
                 LED short leg (−, cathode) ── GND
```

### Active buzzer (GP6, through an NPN transistor)

A buzzer draws ~25–30 mA, which is more than a GPIO pin should supply, so the
pin switches a transistor instead:

```
                    5V ── buzzer (+)          (3V3 for a 3 V buzzer)
                          buzzer (−) ── Collector (C)
GP6 ──[1 kΩ]── Base (B)
                          Emitter (E) ── GND
```

- **S8050 / PN2222 / 2N2222 (TO-92):** with the flat face toward you and legs
  down, the pins are **E B C**. A BC547 is the reverse: **C B E**.
- **3-pin buzzer module** (VCC / I/O / GND): it already has a transistor.
  Connect VCC → 5V, I/O → GP6, GND → GND.

On power-up the reader gives one short beep and blink, so you can check the
LED and buzzer wiring without a card.

### Feedback

| Event | LED | Buzzer |
|---|---|---|
| Good read | 1 blink | 1 short beep |
| Value mode, card has no value → UID typed | 2 blinks | 2 short beeps |
| Card written (from the app) | 1 long blink | 1 long beep |
| Error: value couldn't be read (tap again), write failed, no card within 10 s | 3 fast blinks | 3 fast beeps |
| Waiting for a card to write/read | steady on | — |

## Card values

- Stored in **sector 1, blocks 4–6** of a MIFARE Classic 1K card, with the
  factory key (`FF FF FF FF FF FF`). Sector trailers are never touched, so a
  card can't be bricked.
- Up to **46 characters**, limited to **printable ASCII** (letters, digits,
  space and `!"#$%&'()*+,-./:;<=>?@[\]^_` `` ` `` `{|}~`). A USB keyboard can't
  reliably type other scripts (Arabic, Malayalam, emoji…).
- Typed with a **US keyboard layout**. If the host uses another layout, some
  symbols come out as different characters. Letters and digits are safe on most
  layouts.
- The value is **not protected on the card**. Anyone with a generic RFID tool
  can read it or overwrite it.

## The desktop app (`app/`)

![RFID Reader Config app](docs/app.jpg)

A Rust (egui) app that:

- connects to the reader over its USB serial port and checks it's yours,
- switches the output mode between **Card UID** and **Written value**,
- **writes** a value onto a card, or **reads** the value on a card.

Keyboard typing keeps working while the app is connected. Only writing and
reading pause it, so the card being written isn't typed anywhere.

### Lock

The app and your readers share a secret, so the app only works with your
readers and your readers only accept commands from your app.

- The app holds a 32-byte **master secret** (`app/secret.key`, gitignored).
- Each reader gets its own key, `HMAC-SHA256(master, chip ID)`, stored on it
  once by **Provision this reader**. The firmware never contains the master
  secret.
- Each connection runs a mutual challenge–response. A reader that can't prove
  it holds your key shows **"Not your reader"**, and the app refuses to work
  with it.
- Copying the firmware or the whole flash onto another board doesn't pass,
  because that board's chip ID is different.

> ⚠️ **Limits.** The RP2040 has no protected storage. Someone holding your app
> file or a reader can, with effort, extract keys. This stops casual copying,
> not a determined attacker.
>
> **Back up `app/secret.key`.** If you lose it or replace it, the app can no
> longer talk to readers provisioned with it. They keep typing cards, but must
> be re-flashed with a `flash_nuke.uf2` and provisioned again before the app
> works with them.

### Build and first run

Requires [Rust](https://rustup.rs).

```bash
cd app
cargo run --bin genkey          # once: creates secret.key (refuses to overwrite)
./bundle-macos.sh               # macOS: builds "target/release/RFID Reader Config.app"
open "target/release/RFID Reader Config.app"
```

Copy `RFID Reader Config.app` to `/Applications` if you like. On Windows or
Linux, run `cargo build --release` and start `target/release/rfid-config`.

1. Plug in the reader. The app pre-selects it (USB vendor `2E8A`). Click
   **Connect**.
2. First time only: click **Provision this reader**.
3. Choose the **Output mode**, or type a value, click **Write** and tap a card
   within 10 seconds.

`cargo test` runs the app's protocol and serial-link tests against a simulated
reader.

### Public downloads (CI)

`.github/workflows/release.yml` builds the app on GitHub Actions for macOS
(universal: Apple silicon + Intel), Windows and Linux x86_64.

- Every push or pull request that touches `app/` runs the tests and a build on
  all three, without a key and without keeping the files.
- Pushing a tag `v*` builds the **public** app (`--features public`) and
  attaches the three downloads to a GitHub Release.
- `.github/workflows/pages.yml` deploys the download page (`site/`) to GitHub
  Pages when it changes on `main`. It links to the latest release, so a new
  release needs no redeploy. Pages must be turned on once: **Settings → Pages →
  Source: GitHub Actions**.

The public build has your master key built in, taken from the repository secret
**`RFID_MASTER_KEY`**, so it works with the readers you've provisioned. It
leaves out **Provision this reader**, so it can't set up new or copied boards:
provision readers with your own local build. Anyone can extract the key from a
public download with effort, so it stops casual misuse, not a determined
attacker.

Set the secret once (from `app/`, on the machine with `secret.key`):

```bash
gh secret set RFID_MASTER_KEY --repo subair-zufi/rp2040-rc522-rfid-reader < secret.key
```

To release: bump `version` in `app/Cargo.toml`, commit, then
`git tag v0.1.0 && git push origin v0.1.0`. The download links always point to
the latest release. The builds aren't signed, so macOS and Windows warn on
first launch (the download page explains how to open them).

### Bench test from the terminal

`examples/bench.rs` drives a real reader with the same code as the app, which is
handy for checking a new build or a new board (`write` and `read` wait up to
2 minutes for a tap):

```bash
cd app
P=/dev/cu.usbmodem113101        # your reader's port (ls /dev/cu.usbmodem*)
cargo run --release --example bench -- $P status
cargo run --release --example bench -- $P provision
cargo run --release --example bench -- $P mode value      # or: mode uid
cargo run --release --example bench -- $P write EMP-0042
cargo run --release --example bench -- $P read
```

Close the app first: only one program can have the serial port open.

### Serial protocol

The app sends line commands at 115200 baud. Protocol lines start with `@`;
everything else on the port is the diagnostic log. The full protocol is in
[the design spec](docs/superpowers/specs/2026-12-11-feedback-config-app-design.md).

## Software

Built with [PlatformIO](https://platformio.org/) on the
[earlephilhower `arduino-pico`](https://github.com/earlephilhower/arduino-pico)
core (not the official mbed core).

| Component | Choice |
| --- | --- |
| Core | earlephilhower `arduino-pico` (native `waveshare_rp2040_zero` board) |
| RFID library | [`miguelbalboa/MFRC522`](https://github.com/miguelbalboa/rfid) |
| USB HID | Adafruit TinyUSB (`Adafruit_USBD_HID`, built with `-DUSE_TINYUSB`) |
| Settings | Core `EEPROM` library (last flash sector; survives firmware updates) |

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

Flashing new firmware keeps the reader's mode and key.

## Usage

1. Plug the board into a USB host.
2. Open any text field (a text editor, a login box, a spreadsheet cell…).
3. Tap a card on the RC522. The UID (or the card's value, in value mode) and
   Enter are typed automatically.

## Diagnostics

Every ~2 seconds the firmware prints an RC522 status line over Serial that
verifies the SPI link and that register **writes** stick (not just reads):

```
VersionReg=0x92  CommandReg=0x20  TxControlReg=0x83  antennaField=ON  gain=max  mode=uid  provisioned=yes
  -> Field ON. Tap an ISO14443A card now.
```

- `VersionReg=0x00` or `0xFF` → **no SPI link** (check all wiring/power).
- `antennaField=OFF` → SPI **writes** are failing — usually a loose
  `MOSI=GP3` or `SCK=GP2`, wires that are too long, or noise.
- The receiver gain is set to maximum (48 dB) at start-up. Quick taps are read
  while the card is still far from the antenna, where the default gain gave
  garbled replies during the value read.

In value mode each tap also logs how the value read went, e.g.:

```
CARD read
  decimal (UID)         : 0113886519
  value read attempt 1 failed at read: Collision detected.
  value read OK after 2 attempts, 1 re-select misses (98 ms)
  value (typed)         : ZUBAIR
```

## Testing

All pure logic is in header-only libraries under `lib/`, unit-tested on the host
(no hardware needed):

```bash
pio test -e native
```

| Suite | Covers |
| --- | --- |
| `test_formatter` | UID → 10-digit decimal (`02 5B 27 04` → `0069688066`, `FF FF FF FF` → `4294967295`) |
| `test_crypto` | SHA-256 / HMAC-SHA256 (FIPS + RFC 4231 vectors, and the vectors shared with the app) |
| `test_cardvalue` | Card block layout, the 46-char / printable-ASCII limits |
| `test_asciihid` | ASCII → US-layout HID keycodes |
| `test_protocol` | Serial command parsing and hex encoding |

The desktop app has its own tests (protocol, lock handshake and serial link,
against a simulated reader):

```bash
cd app && cargo test
```

Tested on hardware (RP2040-Zero + RC522, macOS): provisioning, the lock
(commands refused without the key), mode switching, writing a MIFARE Classic
card with read-back verification, and reading the value back.

## Project layout

```
src/main.cpp                 Firmware: RC522, HID typing, LED/buzzer, settings, app protocol
lib/UidFormat/               UID → decimal formatter
lib/Sha256Hmac/              SHA-256 + HMAC (for the lock)
lib/CardValue/               Card value block layout and limits
lib/AsciiHid/                ASCII → HID keycode (US layout)
lib/Protocol/                Serial command parsing, hex helpers
test/                        Host-side unit tests for the libraries
app/                         Rust desktop app (config + card writer)
app/bundle-macos.sh          Builds the macOS .app
app/examples/bench.rs        Command-line bench test against a real reader
docs/wiring.png / .svg       Wiring diagram
docs/wiring/                 Diagram generator (make_wiring.py, render.sh)
site/                        Download page (GitHub Pages)
.github/workflows/           CI: builds, releases, Pages
docs/superpowers/            Design specs and implementation plans
platformio.ini               Board, core, and dependency config
```

## Notes & limitations

- UID mode uses the first **4 UID bytes**. Byte order and width are isolated in
  `formatDecimal10()`.
- Value mode and writing need MIFARE Classic cards with the factory key.
  NTAG/Ultralight cards still work in UID mode.

## License

Add your preferred license here (e.g. MIT).
