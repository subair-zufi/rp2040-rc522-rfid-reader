# Feedback, Output Modes & Locked Config App — Design

**Date:** 2026-12-11
**Status:** Approved (buzzer: active)
**Builds on:** `2026-06-12-rfid-hid-keyboard-design.md` (RP2040-Zero + RC522 → USB HID keyboard)

## Intent

The reader works today as a plug-and-play USB keyboard that types each card's UID. The owner wants to:

1. **Feedback.** When a card is read, sound a beep and blink an LED that is mounted outside the
   enclosure. The board's built-in LED is not used because it can't be seen from outside.
2. **Configurable output.** The reader either types the card's **fixed UID** (the default, same as
   today) or a **value written into the card's memory**.
3. **Desktop app.** One desktop app, written in Rust, both switches the reader's mode and writes
   values onto cards.
4. **Lock.** The app works only with the owner's readers, and the readers accept configuration and
   write commands only from the owner's app.

## Goals

- Keyboard typing keeps working, for anyone, whether or not the app is connected.
- The mode is stored on the board, so it survives unplugging and firmware updates.
- The app enforces the length and character limits, so whatever it writes can be typed.
- The lock uses approach **A**: one shared master secret, with a per-reader key tied to that chip's
  unique ID.

## Non-goals

- Changing card UIDs ("magic" cards).
- Protecting the card data with non-default MIFARE keys. Others can still read and overwrite the
  value with a generic tool. This could be added later.
- Typing non-ASCII text (Arabic, Malayalam, emoji). A USB keyboard can only send keys, so it can't
  type these reliably.
- Strong security against someone who has the hardware or the app file. The RP2040 has no secure
  storage, so the lock stops casual copying, not a determined attacker.

## Anti-goals (failure even if it works)

- **Typing nothing.** In value mode, a card that has no value, or that isn't a MIFARE Classic card,
  falls back to typing its UID.
- **Typing while writing.** A card being written must not also be typed into whatever window has
  focus.
- **Breaking the app protocol with the diagnostic output.** Protocol lines must stay
  machine-parseable even though the 2-second status heartbeat keeps printing.

## Approaches considered (lock)

| | Approach | Trade-off | Decision |
|---|---|---|---|
| **A** | Shared master secret held by the app. Per-reader key `K = HMAC-SHA256(master, chipID)` is stored on the reader once (provisioning). Mutual challenge–response on connect. | Simple, with no per-PC state. Copying the firmware or flash to another board fails, because the chip ID won't match. | **Chosen** |
| B | Pair each reader with one app installation (the app generates a random key on first connect). | Locks to one PC. Losing the PC means reflashing the reader. Little gain over A. | Rejected |
| C | Public/private key pair. The reader holds only the public key. | Reading the flash reveals nothing, but the private key sits in the app, which is easier to copy. More code for little gain. | Rejected |

## Hardware additions

| Part | RP2040-Zero pin | Wiring |
|---|---|---|
| External LED | **GP5** | GP5 → 330 Ω → LED anode; LED cathode → GND |
| Buzzer | **GP6** | GP6 → 1 kΩ → NPN base (S8050 / 2N2222); emitter → GND; collector → buzzer −; buzzer + → 3V3 (or 5V for a 5V buzzer). Put a diode across the buzzer if it is a magnetic type. |

Pins are `constexpr` constants at the top of `main.cpp`. The buzzer type is a compile-time switch,
`BUZZER_PASSIVE`, which defaults to **active**: an active buzzer is driven high or low, and a passive
one is driven with `tone()`. The transistor keeps the buzzer's current off the GPIO pin. A very small
(≤ 10 mA) active buzzer can be wired straight to GP6, but the README recommends the transistor.

### Feedback patterns

| Event | LED | Buzzer |
|---|---|---|
| Good read (UID mode, or value found in value mode) | 1 blink, 120 ms | 1 beep, 120 ms |
| Value mode, no value on card → UID typed instead | 2 blinks | 2 short beeps |
| Card write succeeded | 1 long blink, 400 ms | 1 long beep |
| Error (read or auth failed, write failed or timed out) | 3 fast blinks | 3 fast beeps |
| Waiting for a card to write | LED on steady | silent |

## Card value format

- **Card type:** MIFARE Classic 1K (the card that ships with RC522 kits). Default key A
  `FF FF FF FF FF FF`.
- **Location:** sector 1, data blocks 4, 5 and 6 (48 bytes). Sector trailers are never written, so
  cards can't be bricked.
- **Layout:** byte 0 = magic `0xA5`, byte 1 = length *n*, bytes 2..2+n = value, rest zero.
- **Limit:** **46 printable ASCII characters** (`0x20`–`0x7E`). The app shows a live `n / 46` counter
  and disables Write while the value is too long or contains characters that can't be typed.
- **Typing:** the firmware maps each character to a US-layout HID keycode, adding Shift where needed,
  then presses Enter. Assumption: the host keyboard layout is US English.

## Device configuration (on the board)

Stored with the arduino-pico `EEPROM` library, which uses the last flash sector. Flashing new
firmware leaves it intact.

```
magic   u32  'RFC1'
version u8   1
mode    u8   0 = UID (default), 1 = VALUE
hasKey  u8   0/1
key     u8[32]  K = HMAC-SHA256(master, chipID)
```

Blank or invalid storage means mode UID, unprovisioned. That is exactly today's behaviour.

## Lock: provisioning and authentication

- **Master secret:** 32 random bytes known only to the app. They live in `app/secret.key`, which is
  gitignored, and are compiled into the app by `build.rs`. The app has a "generate secret" helper
  for first-time setup. **The firmware never contains the master secret.**
- **chipID:** the RP2040's 8-byte unique flash ID (`pico_get_unique_board_id`).
- **Provisioning** (once per reader): an unprovisioned reader accepts a single `@PROV <K hex>` command.
  After that, its key can be changed only by an authenticated session, or by erasing flash with a
  `flash_nuke` UF2. A board running a copy of this firmware without your app can't be provisioned in
  a way your app accepts, and a copied flash image fails on another board because the chip ID
  differs.
- **Session handshake** (mutual, on every connect):
  1. App → `@HELLO`
  2. Reader → `@ID <chipID hex> <nonceD hex16> <fw version> <prov 0|1> <mode>`
  3. App computes `K`, then sends `@AUTH <nonceA hex16> <HMAC(K, "APP" ‖ nonceD) hex>`
  4. Reader checks it, then replies `@OK <HMAC(K, "DEV" ‖ nonceA) hex>`. Otherwise it replies `@ERR auth`.
  5. App checks the reader's proof. **If it doesn't match, the app refuses to work with that reader.**
- The session stays authenticated until the serial port closes (DTR drops) or 10 minutes pass
  without commands. Each new nonce comes from the RP2040's hardware random source
  (`rp2040.hwrand32()`).
- Commands are not individually signed. The threat is other people's hardware and other people's
  apps, not a spy on the USB cable.

## Serial protocol (USB CDC, 115200, line-based)

- Every protocol line starts with `@`. The app ignores all other lines, such as the diagnostic
  heartbeat and the `CARD read` logs, which stay as they are for `pio device monitor`.
- **Unauthenticated:** `@HELLO`, `@PROV`. Everything else replies `@ERR locked`.
- **Authenticated:**
  - `@GET` → `@CFG mode=<uid|value>`
  - `@MODE uid|value` → `@OK`
  - `@WRITE <hex of value>` → reader enters write-wait. The LED is steady and keyboard typing is
    paused. The reader waits up to 10 s for a card, writes blocks 4–6, reads them back to verify,
    then replies `@OK written <uid hex>`, `@ERR timeout` or `@ERR write <reason>`.
  - `@READ` → wait up to 10 s, then `@VAL <hex>`, `@VAL none` or `@ERR ...`. Keyboard typing is
    paused here too.

## Firmware structure

Pure logic goes in `lib/` and is unit-tested on the host (`pio test -e native`), following the
existing `UidFormat` pattern.

| Unit | Responsibility | Tested |
|---|---|---|
| `lib/UidFormat` (existing) | UID → 10-digit decimal | native |
| `lib/Sha256Hmac` | Small SHA-256 + HMAC (public-domain style, no dependencies) | native, RFC 4231 vectors |
| `lib/CardValue` | Encode/decode the 48-byte block layout; validate printable ASCII ≤ 46 | native |
| `lib/AsciiHid` | ASCII char → (US-layout keycode, needs Shift) | native |
| `lib/Protocol` | Parse a command line; hex encode/decode | native |
| `src/main.cpp` | Wiring: RC522, HID typing, EEPROM config, session state, LED/buzzer patterns | on device |

The main loop is still a simple polling loop. Feedback patterns may block for a few hundred ms. That
fits inside the existing 1 s debounce.

## Desktop app (`app/`, Rust)

- **Stack:** `eframe`/`egui` (one native window, single binary), `serialport`, `hmac` + `sha2`,
  `rand`, `hex`. macOS first. It also builds on Windows.
- **Screen**, top to bottom:
  1. **Reader:** dropdown of serial ports, auto-selecting RP2040 VID `0x2E8A`, a Connect button, and a
     status line: "Connected — reader 1A2B…, locked to you ✓" or "Not your reader ✗". If the reader
     is unprovisioned, a **Provision this reader** button appears.
  2. **Output mode:** radio buttons for *Card UID (default)* and *Written value*, plus Save.
  3. **Write card:** a text box with an `n / 46` counter and a red hint for disallowed characters.
     **Write** shows "Tap card now…" and then the result. **Read card** shows the value currently on
     a card.
- Serial I/O runs on a background thread so the window never freezes. Lines without `@` are dropped.
- **Build/storage:** `target/` stays inside the repo, on the T9 image. Cargo downloads go to
  `CARGO_HOME=/Volumes/RFIDDev/cargo-home`.

## Docs

- README: wiring for the LED and buzzer, the output modes, the app's build and first-time
  provisioning, the lock's security limits, and the US keyboard layout assumption.
- Fix the README/spec mismatch: the code reads the UID little-endian (`02 5B 27 04 → 0069688066`),
  but the README says big-endian.

## Left to the builder

- Exact blink and beep durations, the buzzer `tone()` frequency (≈ 2.7 kHz), and the UI styling.
- Whether the app also offers a CLI mode for scripted batch writing. Not required.
