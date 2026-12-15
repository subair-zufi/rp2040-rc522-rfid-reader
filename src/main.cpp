#include <Arduino.h>
#include <SPI.h>
#include <EEPROM.h>
#include <MFRC522.h>
#include <Adafruit_TinyUSB.h>
#include <pico/unique_id.h>
#include <UidFormat.h>
#include <Sha256Hmac.h>
#include <CardValue.h>
#include <AsciiHid.h>
#include <Protocol.h>

// ---------------------------------------------------------------------------
// Pins (RP2040-Zero)
// ---------------------------------------------------------------------------
constexpr uint8_t PIN_SS     = 1; // GP1  RC522 SDA/CS
constexpr uint8_t PIN_RST    = 0; // GP0  RC522 RST
constexpr uint8_t PIN_SCK    = 2; // GP2  SPI0 SCK
constexpr uint8_t PIN_MOSI   = 3; // GP3  SPI0 TX
constexpr uint8_t PIN_MISO   = 4; // GP4  SPI0 RX
constexpr uint8_t PIN_LED    = 5; // GP5  external LED (via 330R), active high
constexpr uint8_t PIN_BUZZER = 6; // GP6  active buzzer (via NPN), active high

// ---------------------------------------------------------------------------
// Timing
// ---------------------------------------------------------------------------
constexpr uint32_t DEBOUNCE_MS     = 1000;            // one tap = one output
constexpr uint8_t  KEY_GAP_MS      = 8;               // press/release pacing per key
constexpr uint32_t STATUS_MS       = 2000;            // diagnostic heartbeat over Serial
constexpr uint32_t CARD_WAIT_MS    = 10000;           // @WRITE / @READ wait for a card
constexpr uint32_t VALUE_READ_WINDOW_MS = 400;        // a quick tap is first caught at the edge
constexpr uint16_t VALUE_RETRY_MS       = 25;         //   of the field; keep retrying this long
constexpr uint32_t SESSION_IDLE_MS = 10UL * 60 * 1000; // app session expires after 10 min idle

constexpr const char* FW_VERSION = "2.0";

MFRC522 rfid(PIN_SS, PIN_RST);

// USB HID keyboard (single report, no report ID)
static const uint8_t HID_REPORT[] = {TUD_HID_REPORT_DESC_KEYBOARD()};
Adafruit_USBD_HID usb_hid(HID_REPORT, sizeof(HID_REPORT),
                          HID_ITF_PROTOCOL_KEYBOARD, 2, false);

// ===========================================================================
// Feedback: external LED + active buzzer
// ===========================================================================
enum class Fx { Ok, Fallback, Written, Error };

static void pulse(uint8_t count, uint16_t onMs, uint16_t gapMs) {
  for (uint8_t i = 0; i < count; i++) {
    digitalWrite(PIN_LED, HIGH);
    digitalWrite(PIN_BUZZER, HIGH);
    delay(onMs);
    digitalWrite(PIN_LED, LOW);
    digitalWrite(PIN_BUZZER, LOW);
    if (i + 1 < count) delay(gapMs);
  }
}

static void feedback(Fx fx) {
  switch (fx) {
    case Fx::Ok:       pulse(1, 120, 0);  break;
    case Fx::Fallback: pulse(2, 80, 80);  break;
    case Fx::Written:  pulse(1, 400, 0);  break;
    case Fx::Error:    pulse(3, 60, 80);  break;
  }
}

static void setWaitLed(bool on) { digitalWrite(PIN_LED, on ? HIGH : LOW); }

// ===========================================================================
// Config stored in flash (EEPROM emulation, last flash sector)
// ===========================================================================
constexpr uint32_t CFG_MAGIC   = 0x31434652; // 'RFC1' little-endian
constexpr uint8_t  CFG_VERSION = 1;
constexpr uint8_t  MODE_UID    = 0;
constexpr uint8_t  MODE_VALUE  = 1;

struct Config {
  uint32_t magic;
  uint8_t  version;
  uint8_t  mode;
  uint8_t  hasKey;
  uint8_t  key[32];
};

static Config cfg;

static void loadConfig() {
  EEPROM.get(0, cfg);
  if (cfg.magic != CFG_MAGIC || cfg.version != CFG_VERSION) {
    memset(&cfg, 0, sizeof cfg);
    cfg.magic = CFG_MAGIC;
    cfg.version = CFG_VERSION;
    cfg.mode = MODE_UID;
    cfg.hasKey = 0;
  }
  if (cfg.mode != MODE_VALUE) cfg.mode = MODE_UID;
}

static void saveConfig() {
  EEPROM.put(0, cfg);
  EEPROM.commit();
}

static const char* modeName() { return cfg.mode == MODE_VALUE ? "value" : "uid"; }

// ===========================================================================
// HID typing
// ===========================================================================
static void tapKey(uint8_t keycode, uint8_t modifier = 0) {
  uint8_t kc[6] = {keycode, 0, 0, 0, 0, 0};
  while (!usb_hid.ready()) delay(1);
  usb_hid.keyboardReport(0, modifier, kc);
  delay(KEY_GAP_MS);
  while (!usb_hid.ready()) delay(1);
  usb_hid.keyboardRelease(0);
  delay(KEY_GAP_MS);
}

// Types printable ASCII then Enter. Characters without a mapping are skipped
// (CardValue already guarantees only printable ASCII reaches here).
static void typeLine(const char* s, size_t len) {
  for (size_t i = 0; i < len; i++) {
    uint8_t code; bool shift;
    if (asciiToHid(s[i], &code, &shift))
      tapKey(code, shift ? KEYBOARD_MODIFIER_LEFTSHIFT : 0);
  }
  tapKey(HID_KEY_ENTER);
}

// ===========================================================================
// Card value I/O (MIFARE Classic 1K, sector 1, blocks 4-6, key A = FF..FF)
// ===========================================================================
constexpr uint8_t VALUE_BLOCK0  = 4;
constexpr uint8_t TRAILER_BLOCK = 7;

static bool isClassic() {
  MFRC522::PICC_Type t = rfid.PICC_GetType(rfid.uid.sak);
  return t == MFRC522::PICC_TYPE_MIFARE_1K || t == MFRC522::PICC_TYPE_MIFARE_4K ||
         t == MFRC522::PICC_TYPE_MIFARE_MINI;
}

static MFRC522::StatusCode lastStatus = MFRC522::STATUS_OK; // for diagnostics

static bool authSector1() {
  MFRC522::MIFARE_Key key;
  for (uint8_t i = 0; i < 6; i++) key.keyByte[i] = 0xFF;
  lastStatus = rfid.PCD_Authenticate(MFRC522::PICC_CMD_MF_AUTH_KEY_A, TRAILER_BLOCK, &key,
                                     &rfid.uid);
  return lastStatus == MFRC522::STATUS_OK;
}

static bool readBlocks(uint8_t out[CARD_VALUE_BYTES]) {
  for (uint8_t b = 0; b < 3; b++) {
    uint8_t buf[18];
    uint8_t size = sizeof buf;
    lastStatus = rfid.MIFARE_Read(VALUE_BLOCK0 + b, buf, &size);
    if (lastStatus != MFRC522::STATUS_OK) return false;
    memcpy(out + 16 * b, buf, 16);
  }
  return true;
}

enum class ReadResult { Value, NoValue, Error };

// One attempt on the currently selected card. Error = the radio exchange failed
// (worth retrying); NoValue = the card answered but holds no valid value.
static ReadResult readCardValueOnce(char out[CARD_VALUE_MAX + 1], size_t* len,
                                    const char** step) {
  if (!isClassic()) { *step = "not-classic"; return ReadResult::NoValue; }
  if (!authSector1()) { *step = "auth"; return ReadResult::Error; }
  uint8_t blk[CARD_VALUE_BYTES];
  if (!readBlocks(blk)) { *step = "read"; return ReadResult::Error; }
  if (!decodeCardValue(blk, out, len) || *len == 0) { *step = "empty"; return ReadResult::NoValue; }
  return ReadResult::Value;
}

// Wakes and re-selects the card after a failed exchange; true if the same card answered.
static bool reselect(const uint8_t uid4[4]) {
  rfid.PCD_StopCrypto1();
  delay(VALUE_RETRY_MS);
  uint8_t atqa[2];
  uint8_t sz = sizeof atqa;
  if (rfid.PICC_WakeupA(atqa, &sz) != MFRC522::STATUS_OK || !rfid.PICC_ReadCardSerial())
    return false;
  return memcmp(rfid.uid.uidByte, uid4, 4) == 0;
}

// Reads the value on the selected card. A quick tap is often caught while the
// card is still at the edge of the field, where the short UID exchange works but
// the longer encrypted read fails, so radio errors are retried (re-selecting the
// same card) for up to VALUE_READ_WINDOW_MS. Logs what happened over Serial.
static ReadResult readCardValue(char out[CARD_VALUE_MAX + 1], size_t* len) {
  uint8_t uid4[4];
  memcpy(uid4, rfid.uid.uidByte, 4);
  const uint32_t start = millis();
  uint8_t attempts = 0, misses = 0;
  bool selected = true;
  const char* step = "";
  while (true) {
    if (selected) {
      attempts++;
      ReadResult r = readCardValueOnce(out, len, &step);
      if (r != ReadResult::Error) {
        if (attempts > 1 || misses > 0)
          Serial.printf("  value read OK after %u attempts, %u re-select misses (%lu ms)\n",
                        attempts, misses, (unsigned long)(millis() - start));
        if (r == ReadResult::NoValue) Serial.printf("  card holds no value (%s)\n", step);
        return r;
      }
      Serial.printf("  value read attempt %u failed at %s: %s\n", attempts, step,
                    (const char*)MFRC522::GetStatusCodeName(lastStatus));
    }
    if (millis() - start >= VALUE_READ_WINDOW_MS) break;
    selected = reselect(uid4);
    if (!selected) misses++;
  }
  Serial.printf("  value read gave up after %u attempts, %u re-select misses (%lu ms)\n",
                attempts, misses, (unsigned long)(millis() - start));
  return ReadResult::Error;
}

// Writes blocks 4-6 on the selected card, then reads them back to verify.
static bool writeCardValue(const uint8_t blk[CARD_VALUE_BYTES], const char** err) {
  if (!isClassic())  { *err = "not-classic"; return false; }
  if (!authSector1()) { *err = "auth";       return false; }
  for (uint8_t b = 0; b < 3; b++) {
    uint8_t buf[16];
    memcpy(buf, blk + 16 * b, 16);
    if (rfid.MIFARE_Write(VALUE_BLOCK0 + b, buf, 16) != MFRC522::STATUS_OK) {
      *err = "write"; return false;
    }
  }
  uint8_t back[CARD_VALUE_BYTES];
  if (!readBlocks(back) || memcmp(back, blk, CARD_VALUE_BYTES) != 0) {
    *err = "verify"; return false;
  }
  return true;
}

static void endCard() {
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

// Waits for any card (including one already resting on the reader in HALT
// state) with the LED on. Returns true with the card selected.
static bool waitForCard(uint32_t timeoutMs) {
  setWaitLed(true);
  uint32_t t0 = millis();
  bool found = false;
  while (millis() - t0 < timeoutMs) {
    uint8_t atqa[2];
    uint8_t sz = sizeof atqa;
    rfid.PCD_StopCrypto1();
    if (rfid.PICC_WakeupA(atqa, &sz) == MFRC522::STATUS_OK && rfid.PICC_ReadCardSerial()) {
      found = true;
      break;
    }
    delay(50);
  }
  setWaitLed(false);
  return found;
}

// ===========================================================================
// App session (lock): mutual HMAC challenge-response, see design spec
// ===========================================================================
static uint8_t  chipId[8];
static uint8_t  nonceD[8];
static bool     nonceValid = false;
static bool     authed = false;
static uint32_t lastCmdMs = 0;

static void randomBytes(uint8_t* out, size_t n) {
  for (size_t i = 0; i < n; i += 4) {
    uint32_t r = rp2040.hwrand32();
    for (size_t j = 0; j < 4 && i + j < n; j++) out[i + j] = (uint8_t)(r >> (8 * j));
  }
}

static void proof(const char* label, const uint8_t nonce[8], uint8_t out[32]) {
  uint8_t msg[3 + 8];
  memcpy(msg, label, 3);
  memcpy(msg + 3, nonce, 8);
  hmacSha256(cfg.key, 32, msg, sizeof msg, out);
}

static void reply(const char* s) { Serial.println(s); }

// Streams hex one byte at a time, so any length is safe (no fixed buffer).
static void replyHex(const char* prefix, const uint8_t* b, size_t n) {
  Serial.print(prefix);
  for (size_t i = 0; i < n; i++) {
    char two[3];
    hexEncode(b + i, 1, two);
    Serial.print(two);
  }
  Serial.println();
}

static void cmdHello() {
  randomBytes(nonceD, sizeof nonceD);
  nonceValid = true;
  authed = false;
  char chipHex[17], nonceHex[17];
  hexEncode(chipId, 8, chipHex);
  hexEncode(nonceD, 8, nonceHex);
  Serial.print(F("@ID "));
  Serial.print(chipHex);  Serial.print(' ');
  Serial.print(nonceHex); Serial.print(' ');
  Serial.print(FW_VERSION); Serial.print(' ');
  Serial.print(cfg.hasKey ? '1' : '0'); Serial.print(' ');
  Serial.println(modeName());
}

static void cmdAuth(const Parsed& p) {
  uint8_t nonceA[8], appMac[32];
  bool argsOk = hexDecode(p.arg1, p.arg1Len, nonceA, 8) == 8 &&
                hexDecode(p.arg2, p.arg2Len, appMac, 32) == 32;
  bool canCheck = cfg.hasKey && nonceValid;
  nonceValid = false; // a device nonce is good for one attempt only
  if (!argsOk) { reply("@ERR arg"); return; }
  if (!canCheck) { reply("@ERR auth"); return; }
  uint8_t expected[32];
  proof("APP", nonceD, expected);
  if (!constTimeEq(expected, appMac, 32)) { reply("@ERR auth"); return; }
  authed = true;
  uint8_t devMac[32];
  proof("DEV", nonceA, devMac);
  replyHex("@OK ", devMac, 32);
}

static void cmdProv(const Parsed& p) {
  if (cfg.hasKey && !authed) { reply("@ERR locked"); return; }
  uint8_t key[32];
  if (hexDecode(p.arg1, p.arg1Len, key, 32) != 32) { reply("@ERR arg"); return; }
  memcpy(cfg.key, key, 32);
  cfg.hasKey = 1;
  saveConfig();
  authed = false; // re-authenticate with the new key
  reply("@OK");
}

static void cmdMode(const Parsed& p) {
  if (p.arg1Len == 3 && strncmp(p.arg1, "uid", 3) == 0)        cfg.mode = MODE_UID;
  else if (p.arg1Len == 5 && strncmp(p.arg1, "value", 5) == 0) cfg.mode = MODE_VALUE;
  else { reply("@ERR arg"); return; }
  saveConfig();
  reply("@OK");
}

static void cmdWrite(const Parsed& p) {
  uint8_t raw[CARD_VALUE_MAX];
  int n = hexDecode(p.arg1, p.arg1Len, raw, sizeof raw);
  uint8_t blk[CARD_VALUE_BYTES];
  if (n < 0 || !encodeCardValue((const char*)raw, (size_t)n, blk)) { reply("@ERR arg"); return; }
  if (!waitForCard(CARD_WAIT_MS)) { reply("@ERR timeout"); feedback(Fx::Error); return; }
  const char* err = "";
  bool ok = writeCardValue(blk, &err);
  uint8_t uidLen = rfid.uid.size > 10 ? 10 : rfid.uid.size;
  uint8_t uidCopy[10];
  memcpy(uidCopy, rfid.uid.uidByte, uidLen);
  endCard();
  if (ok) {
    replyHex("@OK written ", uidCopy, uidLen);
    feedback(Fx::Written);
  } else {
    Serial.print(F("@ERR write "));
    Serial.println(err);
    feedback(Fx::Error);
  }
}

static void cmdRead() {
  if (!waitForCard(CARD_WAIT_MS)) { reply("@ERR timeout"); feedback(Fx::Error); return; }
  char val[CARD_VALUE_MAX + 1];
  size_t len = 0;
  bool has = readCardValue(val, &len) == ReadResult::Value;
  endCard();
  if (has) replyHex("@VAL ", (const uint8_t*)val, len);
  else reply("@VAL none");
  feedback(Fx::Ok);
}

static void handleLine(char* line) {
  Parsed p = parseCommand(line);
  if (p.cmd == Cmd::Unknown) {
    if (line[0] == '@') reply("@ERR unknown");
    return;
  }
  lastCmdMs = millis();
  switch (p.cmd) {
    case Cmd::Hello: cmdHello(); return;
    case Cmd::Auth:  cmdAuth(p); return;
    case Cmd::Prov:  cmdProv(p); return;
    default: break;
  }
  if (!authed) { reply("@ERR locked"); return; }
  switch (p.cmd) {
    case Cmd::Get:   Serial.print(F("@CFG mode=")); Serial.println(modeName()); break;
    case Cmd::Mode:  cmdMode(p);  break;
    case Cmd::Write: cmdWrite(p); break;
    case Cmd::Read:  cmdRead();   break;
    default: reply("@ERR unknown"); break;
  }
}

static void pollSerial() {
  static char buf[160];
  static size_t len = 0;
  static bool overflow = false;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      buf[len] = '\0';
      if (overflow) reply("@ERR long");
      else handleLine(buf);
      len = 0;
      overflow = false;
    } else if (len + 1 < sizeof buf) {
      buf[len++] = c;
    } else {
      overflow = true;
    }
  }
}

static void expireSession() {
  if (authed && (!Serial || millis() - lastCmdMs > SESSION_IDLE_MS)) {
    authed = false;
    nonceValid = false;
  }
}

// ===========================================================================
// Diagnostics (unchanged; these lines have no '@' so the app ignores them)
// ===========================================================================
static void printHexBytes(const uint8_t *b, uint8_t len, bool spaced) {
  for (uint8_t i = 0; i < len; i++) {
    if (b[i] < 0x10) Serial.print('0');
    Serial.print(b[i], HEX);
    if (spaced && i + 1 < len) Serial.print(' ');
  }
  if (spaced) Serial.println();
}

static void printHexBytesReversed(const uint8_t *b, uint8_t len, bool spaced) {
  for (uint8_t i = 0; i < len; i++) {
    uint8_t v = b[len - 1 - i];
    if (v < 0x10) Serial.print('0');
    Serial.print(v, HEX);
    if (spaced && i + 1 < len) Serial.print(' ');
  }
  if (spaced) Serial.println();
}

static void reportRc522Status() {
  rfid.PCD_AntennaOn();
  byte v   = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  byte tx  = rfid.PCD_ReadRegister(MFRC522::TxControlReg);
  byte cmd = rfid.PCD_ReadRegister(MFRC522::CommandReg);
  bool antennaOn = (tx & 0x03) == 0x03;

  Serial.print(F("VersionReg=0x"));    Serial.print(v, HEX);
  Serial.print(F("  CommandReg=0x"));  Serial.print(cmd, HEX);
  Serial.print(F("  TxControlReg=0x"));Serial.print(tx, HEX);
  Serial.print(F("  antennaField=")); Serial.print(antennaOn ? F("ON") : F("OFF"));
  Serial.print(F("  gain=")); Serial.print(rfid.PCD_GetAntennaGain() == MFRC522::RxGain_max ? F("max") : F("default"));
  Serial.print(F("  mode="));         Serial.print(modeName());
  Serial.print(F("  provisioned="));  Serial.println(cfg.hasKey ? F("yes") : F("no"));

  if (v == 0x00 || v == 0xFF) {
    Serial.println(F("  -> NO SPI LINK at all."));
  } else if (!antennaOn) {
    Serial.println(F("  -> WRITE FAILED: AntennaOn did not stick. SPI writes are bad"));
    Serial.println(F("     (loose MOSI=GP3 or SCK=GP2, long wires, or noise)."));
  } else {
    Serial.println(F("  -> Field ON. Tap an ISO14443A card now."));
  }
}

// ===========================================================================
// Card tap -> keyboard output
// ===========================================================================
static void handleTap() {
  if (rfid.uid.size < 4) { endCard(); return; }

  char uidDec[11];
  formatDecimal10(rfid.uid.uidByte, uidDec);

  Serial.println(F("CARD read"));
  Serial.print(F("  UID hex (big-endian)  : "));
  printHexBytes(rfid.uid.uidByte, 4, true);
  Serial.print(F("  reversed (little-end) : "));
  printHexBytesReversed(rfid.uid.uidByte, 4, true);
  Serial.print(F("  decimal (UID)         : "));
  Serial.println(uidDec);

  if (cfg.mode == MODE_VALUE) {
    char val[CARD_VALUE_MAX + 1];
    size_t len = 0;
    ReadResult r = readCardValue(val, &len);
    endCard();
    if (r == ReadResult::Value) {
      Serial.print(F("  value (typed)         : "));
      Serial.println(val);
      typeLine(val, len);
      feedback(Fx::Ok);
    } else if (r == ReadResult::NoValue) {
      Serial.println(F("  no value on card -> typing UID"));
      typeLine(uidDec, 10);
      feedback(Fx::Fallback);
    } else {
      // The card may well hold a value; typing its UID instead would put the
      // wrong data into the host. Type nothing and ask for another tap.
      Serial.println(F("  value read failed -> nothing typed, tap again"));
      feedback(Fx::Error);
    }
  } else {
    endCard();
    typeLine(uidDec, 10);
    feedback(Fx::Ok);
  }
}

void setup() {
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  digitalWrite(PIN_BUZZER, LOW);

  Serial.begin(115200);

  EEPROM.begin(256);
  loadConfig();

  pico_unique_board_id_t id;
  pico_get_unique_board_id(&id);
  memcpy(chipId, id.id, sizeof chipId);

  // Route SPI0 to the wired pins BEFORE SPI.begin().
  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  SPI.setRX(PIN_MISO);
  SPI.begin();

  rfid.PCD_Init();
  // Max receiver gain (48 dB, default is 33 dB): quick taps are read while the
  // card is still far from the antenna, where the default gain gives garbled
  // replies (collision / CRC errors) during the encrypted value read.
  rfid.PCD_SetAntennaGain(MFRC522::RxGain_max);

  usb_hid.begin();
  // Wait for host enumeration, but never hang forever (works headless too).
  uint32_t t0 = millis();
  while (!TinyUSBDevice.mounted() && millis() - t0 < 5000) delay(1);

  feedback(Fx::Ok); // power-on chirp: confirms LED + buzzer wiring
}

void loop() {
  pollSerial();
  expireSession();

  static uint32_t lastStatus = 0;
  if (millis() - lastStatus >= STATUS_MS) {
    lastStatus = millis();
    reportRc522Status();
  }

  if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) {
    handleTap();
    delay(DEBOUNCE_MS);
  }
}
