// See touch.h. Register map: GT911 programming guide (status 0x814E, first point 0x8150).
#include "touch.h"
#include <Arduino.h>
#include <Wire.h>

#define TOUCH_SDA 8
#define TOUCH_SCL 4
#define TOUCH_RST 38
#define TOUCH_INT 3

#define GT911_ADDR_A 0x5D
#define GT911_ADDR_B 0x14
#define REG_STATUS 0x814E
#define REG_POINT1 0x8150
#define REG_PRODUCT 0x8140

#define HOLD_MS 60 // keep the last state this long when the chip has no new sample

static uint8_t s_addr = 0;
static bool s_wireStarted = false;
static bool s_down = false;
static int16_t s_x, s_y;
static uint32_t s_lastSampleMs;

static bool probe(uint8_t addr)
{
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static bool readReg(uint16_t reg, uint8_t *buf, size_t n)
{
  Wire.beginTransmission(s_addr);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)(reg & 0xFF));
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint16_t)s_addr, n, true) != n) return false;
  for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)Wire.read();
  return true;
}

static bool writeReg8(uint16_t reg, uint8_t v)
{
  Wire.beginTransmission(s_addr);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)(reg & 0xFF));
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

static void hwReset(bool selectHighAddr)
{
  pinMode(TOUCH_INT, OUTPUT);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_INT, selectHighAddr ? HIGH : LOW);
  digitalWrite(TOUCH_RST, LOW);
  delay(12);
  digitalWrite(TOUCH_RST, HIGH); // address is sampled on this edge
  delay(6);
  digitalWrite(TOUCH_INT, LOW);
  delay(55); // datasheet: >50 ms before the chip talks
  pinMode(TOUCH_INT, INPUT); // hand INT back to the controller
  delay(55);
}

bool touch_bringup()
{
  if (!s_wireStarted)
  {
    Wire.begin(TOUCH_SDA, TOUCH_SCL, 400000);
    s_wireStarted = true;
  }
  s_down = false;

  // This panel is wired for 0x5D; if the chip answers on the other address, take it.
  for (int attempt = 0; attempt < 2; attempt++)
  {
    hwReset(attempt == 1);
    uint8_t found = 0;
    if (probe(GT911_ADDR_A)) found = GT911_ADDR_A;
    else if (probe(GT911_ADDR_B)) found = GT911_ADDR_B;
    if (!found) continue;

    s_addr = found;
    char id[5] = {0};
    readReg(REG_PRODUCT, (uint8_t *)id, 4);
    writeReg8(REG_STATUS, 0);
    Serial.printf("touch: GT911 0x%02X adresinde hazir (id %s)\n", found, id);
    return true;
  }
  s_addr = 0;
  Serial.println("touch: GT911 yanit vermiyor!");
  return false;
}

bool touch_read(int16_t &x, int16_t &y)
{
  if (!s_addr)
  {
    x = y = 0;
    return false;
  }
  uint32_t now = millis();
  uint8_t st;
  if (readReg(REG_STATUS, &st, 1) && (st & 0x80))
  {
    uint8_t n = st & 0x0F;
    if (n > 0 && n <= 5)
    {
      uint8_t p[4];
      if (readReg(REG_POINT1, p, 4))
      {
        int16_t px = (int16_t)(p[0] | (p[1] << 8));
        int16_t py = (int16_t)(p[2] | (p[3] << 8));
        s_x = px < 0 ? 0 : (px > 479 ? 479 : px);
        s_y = py < 0 ? 0 : (py > 271 ? 271 : py);
        s_down = true;
      }
    }
    else s_down = false;
    writeReg8(REG_STATUS, 0); // ack, or the chip never posts the next sample
    s_lastSampleMs = now;
  }
  else if (s_down && now - s_lastSampleMs > HOLD_MS)
  {
    s_down = false; // no fresh sample for a while: finger is gone
  }
  x = s_x;
  y = s_y;
  return s_down;
}
