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
