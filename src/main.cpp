#include <Arduino.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Keyboard.h>
#include <UidFormat.h>

// RC522 wiring on RP2040-Zero (SPI0)
constexpr uint8_t PIN_SS   = 1; // GP1  SDA/CS
constexpr uint8_t PIN_RST  = 0; // GP0  RST
constexpr uint8_t PIN_SCK  = 2; // GP2  SCK
constexpr uint8_t PIN_MOSI = 3; // GP3  MOSI (SPI0 TX)
constexpr uint8_t PIN_MISO = 4; // GP4  MISO (SPI0 RX)

constexpr uint32_t DEBOUNCE_MS = 1000; // one tap = one output

MFRC522 rfid(PIN_SS, PIN_RST);

void setup() {
  // Route SPI0 to the wired pins BEFORE SPI.begin().
  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  SPI.setRX(PIN_MISO);
  SPI.begin();

  rfid.PCD_Init();
  Keyboard.begin();
}

void loop() {
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  if (rfid.uid.size >= 4) {
    char out[11];
    formatDecimal10(rfid.uid.uidByte, out);
    Keyboard.print(out);
    Keyboard.write('\n'); // mapped to Enter by the HID ascii map
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  delay(DEBOUNCE_MS);
}
