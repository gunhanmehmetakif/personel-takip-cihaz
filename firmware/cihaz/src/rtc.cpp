// See rtc.h. Register map: DS3231 datasheet (time 0x00-0x06 BCD, status 0x0F, temp 0x11-0x12).
#include "rtc.h"
#include <Wire.h>

#define RTC_ADDR 0x68
#define REG_STATUS 0x0F
#define REG_COUNT 19 // 0x00..0x12

static uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
static bool bcdOk(uint8_t v) { return (v & 0x0F) <= 9 && (v >> 4) <= 9; }

static bool readRegs(uint8_t reg, uint8_t *buf, size_t n)
{
  Wire1.beginTransmission(RTC_ADDR);
  Wire1.write(reg);
  if (Wire1.endTransmission(false) != 0) return false;
  if (Wire1.requestFrom((uint16_t)RTC_ADDR, n, true) != n) return false;
  for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)Wire1.read();
  return true;
}

static bool writeReg(uint8_t reg, const uint8_t *data, size_t n)
{
  Wire1.beginTransmission(RTC_ADDR);
  Wire1.write(reg);
  Wire1.write(data, n);
  return Wire1.endTransmission() == 0;
}

// ------------------------------------------------------------ pure helpers --

static uint8_t daysInMonth(uint16_t y, uint8_t m)
{
  static const uint8_t D[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && (y % 4 == 0)) return 29; // 2000..2099: every 4th year is a leap year
  return D[m - 1];
}

bool rtc_fields_ok(const DateTime &d)
{
  if (d.year < 2000 || d.year > 2099) return false;
  if (d.month < 1 || d.month > 12) return false;
  if (d.day < 1 || d.day > daysInMonth(d.year, d.month)) return false;
  return d.hour < 24 && d.minute < 60 && d.second < 60;
}

// Days since 1970-01-01 (proleptic Gregorian, Howard Hinnant's algorithm).
static int32_t daysFromCivil(int y, unsigned m, unsigned d)
{
  y -= m <= 2;
  int era = y / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int32_t)doe - 719468;
}

#define DAYS_1970_TO_2000 10957

uint32_t rtc_to_secs(const DateTime &d)
{
  int32_t days = daysFromCivil(d.year, d.month, d.day) - DAYS_1970_TO_2000;
  return (uint32_t)days * 86400u + d.hour * 3600u + d.minute * 60u + d.second;
}

DateTime rtc_from_secs(uint32_t secs)
{
  uint32_t days = secs / 86400u, rem = secs % 86400u;
  uint32_t z = days + DAYS_1970_TO_2000 + 719468;
  uint32_t era = z / 146097;
  uint32_t doe = z - era * 146097;
  uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  uint32_t mp = (5 * doy + 2) / 153;
  DateTime d;
  d.day = (uint8_t)(doy - (153 * mp + 2) / 5 + 1);
  d.month = (uint8_t)(mp < 10 ? mp + 3 : mp - 9);
  d.year = (uint16_t)(yoe + era * 400 + (d.month <= 2 ? 1 : 0));
  d.hour = (uint8_t)(rem / 3600);
  d.minute = (uint8_t)(rem % 3600 / 60);
  d.second = (uint8_t)(rem % 60);
  return d;
}

// --------------------------------------------------------------- bus calls --

bool rtc_snapshot(RtcSnap &s)
{
  uint8_t r[REG_COUNT];
  memset(&s, 0, sizeof(s));
  if (!readRegs(0x00, r, sizeof(r))) return false;

  s.osf = (r[REG_STATUS] & 0x80) != 0;
  s.tempCenti = (int)(int8_t)r[0x11] * 100 + (r[0x12] >> 6) * 25;

  uint8_t secR = r[0] & 0x7F, minR = r[1] & 0x7F, dayR = r[4] & 0x3F, monR = r[5] & 0x1F;
  bool h12 = (r[2] & 0x40) != 0;
  uint8_t hrR = h12 ? (r[2] & 0x1F) : (r[2] & 0x3F);
  if (!bcdOk(secR) || !bcdOk(minR) || !bcdOk(hrR) || !bcdOk(dayR) || !bcdOk(monR) || !bcdOk(r[6]))
    return true; // chip answered, but the registers are garbage: timeOk stays false

  uint8_t hr = bcd2bin(hrR);
  if (h12) hr = (uint8_t)((hr % 12) + ((r[2] & 0x20) ? 12 : 0));
  s.dt.second = bcd2bin(secR);
  s.dt.minute = bcd2bin(minR);
  s.dt.hour = hr;
  s.dt.day = bcd2bin(dayR);
  s.dt.month = bcd2bin(monR);
  s.dt.year = (uint16_t)(2000 + bcd2bin(r[6]));
  s.timeOk = rtc_fields_ok(s.dt);
  return true;
}

bool rtc_read(DateTime &dt)
{
  RtcSnap s;
  if (!rtc_snapshot(s) || !s.timeOk) return false;
  dt = s.dt;
  return true;
}

bool rtc_temp(int &centi)
{
  RtcSnap s;
  if (!rtc_snapshot(s)) return false;
  centi = s.tempCenti;
  return true;
}

int rtc_osf()
{
  uint8_t st;
  if (!readRegs(REG_STATUS, &st, 1)) return -1;
  return (st & 0x80) ? 1 : 0;
}

bool rtc_set(const DateTime &d)
{
  if (!rtc_fields_ok(d)) return false;
  // 1 = Sunday; 2000-01-01 (secs 0) was a Saturday
  uint8_t dow = (uint8_t)(((rtc_to_secs(d) / 86400u) + 6) % 7 + 1);
  uint8_t b[7] = {bin2bcd(d.second), bin2bcd(d.minute), bin2bcd(d.hour), dow,
                  bin2bcd(d.day),    bin2bcd(d.month),  bin2bcd((uint8_t)(d.year - 2000))};
  if (!writeReg(0x00, b, sizeof(b))) return false;
  uint8_t st;
  if (!readRegs(REG_STATUS, &st, 1)) return false;
  st &= (uint8_t)~0x80;
  return writeReg(REG_STATUS, &st, 1);
}
