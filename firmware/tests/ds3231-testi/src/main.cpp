#include <Arduino.h>
#include <Wire.h>
#include <RTClib.h>

static RTC_DS3231 rtc;
static const uint8_t RTC_ADDR = 0x68;

static bool readReg(uint8_t reg, uint8_t &out) {
  Wire1.beginTransmission(RTC_ADDR);
  Wire1.write(reg);
  if (Wire1.endTransmission() != 0) return false;
  if (Wire1.requestFrom((int)RTC_ADDR, 1) != 1) return false;
  out = Wire1.read();
  return true;
}

static void handleLine(const String &line) {
  if (!line.startsWith("set ")) return;
  uint32_t unix = (uint32_t)strtoul(line.c_str() + 4, nullptr, 10);
  rtc.adjust(DateTime(unix));
  Serial.printf("ok set %lu ms=%lu\n", (unsigned long)unix, (unsigned long)millis());
}

void setup() {
  const uint8_t quietPins[] = {2, 41, 42};
  for (uint8_t p : quietPins) {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }
  Serial.begin(115200);
  Wire1.begin(17, 18, 100000);

  while (!rtc.begin(&Wire1)) {
    Serial.println("err rtc_begin");
    delay(1000);
  }

  uint8_t c0e = 0, s0f = 0, a10 = 0;
  bool ok = readReg(0x0E, c0e) && readReg(0x0F, s0f) && readReg(0x10, a10);
  Serial.printf("info lostPower=%d\n", rtc.lostPower() ? 1 : 0);
  if (ok) Serial.printf("info c0e=%02X s0f=%02X a10=%02X\n", c0e, s0f, a10);
  else Serial.println("err reg_read");
}

void loop() {
  static String line;
  static uint32_t lastPoll = 0;
  static uint32_t lastUnix = 0;
  static bool haveLast = false;

  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (line.length() > 0) handleLine(line);
      line = "";
    } else if (line.length() < 40) {
      line += c;
    }
  }

  uint32_t now = millis();
  if (now - lastPoll < 20) return;
  lastPoll = now;

  DateTime dt = rtc.now();
  if (dt.year() < 2000 || dt.year() > 2100) {
    Serial.printf("err read ms=%lu\n", (unsigned long)now);
    return;
  }
  uint32_t u = dt.unixtime();
  if (!haveLast || u != lastUnix) {
    Serial.printf("tick ms=%lu rtc=%lu\n", (unsigned long)now, (unsigned long)u);
    lastUnix = u;
    haveLast = true;
  }
}
