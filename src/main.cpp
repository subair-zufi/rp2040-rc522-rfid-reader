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
constexpr uint32_t STATUS_MS   = 2000; // diagnostic heartbeat over Serial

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

// Print `len` bytes as uppercase, zero-padded hex. `spaced` adds a space
// between bytes (02 5B 27 04) for readability; the line always ends in newline.
static void printHexBytes(const uint8_t *b, uint8_t len, bool spaced) {
  for (uint8_t i = 0; i < len; i++) {
    if (b[i] < 0x10) Serial.print('0');
    Serial.print(b[i], HEX);
    if (spaced && i + 1 < len) Serial.print(' ');
  }
  if (spaced) Serial.println();
}

// Same as printHexBytes but in reverse (little-endian) byte order.
static void printHexBytesReversed(const uint8_t *b, uint8_t len, bool spaced) {
  for (uint8_t i = 0; i < len; i++) {
    uint8_t v = b[len - 1 - i];
    if (v < 0x10) Serial.print('0');
    Serial.print(v, HEX);
    if (spaced && i + 1 < len) Serial.print(' ');
  }
  if (spaced) Serial.println();
}

// Write-path test: force antenna ON, read TxControlReg back, report if it stuck.
static void reportRc522Status() {
  rfid.PCD_AntennaOn();                       // writes 0x03 into TxControlReg bits
  byte v  = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  byte tx = rfid.PCD_ReadRegister(MFRC522::TxControlReg);
  byte cmd = rfid.PCD_ReadRegister(MFRC522::CommandReg);
  bool antennaOn = (tx & 0x03) == 0x03;       // Tx1RFEn & Tx2RFEn

  Serial.print(F("VersionReg=0x"));    Serial.print(v, HEX);
  Serial.print(F("  CommandReg=0x"));  Serial.print(cmd, HEX);
  Serial.print(F("  TxControlReg=0x"));Serial.print(tx, HEX);
  Serial.print(F("  antennaField=")); Serial.println(antennaOn ? F("ON") : F("OFF"));

  if (v == 0x00 || v == 0xFF) {
    Serial.println(F("  -> NO SPI LINK at all."));
  } else if (!antennaOn) {
    Serial.println(F("  -> WRITE FAILED: AntennaOn did not stick. SPI writes are bad"));
    Serial.println(F("     (loose MOSI=GP3 or SCK=GP2, long wires, or noise)."));
  } else {
    Serial.println(F("  -> Field ON. Tap an ISO14443A card now."));
  }
}

void setup() {
  Serial.begin(115200);

  // Route SPI0 to the wired pins BEFORE SPI.begin().
  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  SPI.setRX(PIN_MISO);
  SPI.begin();

  rfid.PCD_Init();

  usb_hid.begin();
  // Wait for host enumeration, but never hang forever (works headless too).
  uint32_t t0 = millis();
  while (!TinyUSBDevice.mounted() && millis() - t0 < 5000) delay(1);
}

void loop() {
  static uint32_t lastStatus = 0;
  if (millis() - lastStatus >= STATUS_MS) {
    lastStatus = millis();
    reportRc522Status();
  }

  if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) {
    if (rfid.uid.size >= 4) {
      char out[11];
      formatDecimal10(rfid.uid.uidByte, out);

      // Show the full conversion chain over Serial.
      Serial.println(F("CARD read"));
      Serial.print(F("  UID                   : "));
      printHexBytes(rfid.uid.uidByte, 4, false);
      Serial.println();
      Serial.print(F("  UID hex (big-endian)  : "));
      printHexBytes(rfid.uid.uidByte, 4, true);
      Serial.print(F("  reversed (little-end) : "));
      printHexBytesReversed(rfid.uid.uidByte, 4, true);
      Serial.print(F("  decimal (typed)       : "));
      Serial.println(out);
      Serial.print(F("  -> "));
      printHexBytes(rfid.uid.uidByte, 4, false);
      Serial.print(F(" -> "));
      Serial.println(out);
      for (uint8_t i = 0; i < 10; i++) {
        tapKey(digitKeycode(out[i]));
      }
      tapKey(HID_KEY_ENTER);
    }
    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();
    delay(DEBOUNCE_MS);
  }
}
