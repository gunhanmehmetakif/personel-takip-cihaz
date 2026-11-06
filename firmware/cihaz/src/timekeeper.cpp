#include "timekeeper.h"
#include <Arduino.h>
#include <sys/time.h>
#include <time.h>
#include "nfc.h"

#ifndef USE_RTC
#define USE_RTC 0 // DS3231 module on hand runs ~3% fast (docs/BULGULAR.md B11/B12)
#endif

#define UNIX_2000 946684800u
#define LOCAL_OFFSET_S (3 * 3600)
#define MIN_VALID_UNIX 1700000000u // Nov 2023: anything earlier is "never set"
#define RTC_TOLERANCE_S 2

static TimeSource s_src = TS_NONE;
static volatile bool s_ntpFlag;
static bool s_synced;
#if USE_RTC
static uint32_t s_lastRtcWrite;
static uint32_t s_rtcUnix; // last valid DS3231 reading as UTC, 0 = none
static uint8_t s_blindWrites; // writes that left the DS3231 still unreadable (chip missing?)
#endif

void time_begin()
{
  setenv("TZ", TZ_ISTANBUL, 1);
  tzset();
#if !USE_RTC
  Serial.println("saat: DS3231 kullanilmiyor (USE_RTC=0)");
#endif
}

uint32_t time_unix()
{
  time_t t = time(nullptr);
  return t >= (time_t)MIN_VALID_UNIX ? (uint32_t)t : 0;
}

TimeSource time_source() { return s_src; }
bool time_synced() { return s_synced; }

const char *time_source_name()
{
  switch (s_src)
  {
  case TS_NTP: return "ntp";
  case TS_SERVER: return "sunucu";
  case TS_RTC: return "ds3231";
  default: return "yok";
  }
}

static void setSystem(uint32_t unixSecs)
{
  struct timeval tv = {(time_t)unixSecs, 0};
  settimeofday(&tv, nullptr);
}

static int64_t daysFromCivil(int64_t y, unsigned m, unsigned d)
{
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

uint32_t iso_to_unix(const char *s)
{
  if (!s) return 0;
  int y, mo, d, h, mi, sec, n = 0;
  if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &sec, &n) != 6) return 0;
  if (y < 2000 || y > 2099 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 60) return 0;
  const char *p = s + n;
  if (*p == '.')
  {
    p++;
    while (*p >= '0' && *p <= '9') p++;
  }
  int64_t off = 0;
  if (*p == 'Z' || *p == 'z') p++;
  else if (*p == '+' || *p == '-')
  {
    int oh, om;
    if (sscanf(p + 1, "%2d:%2d", &oh, &om) != 2) return 0;
    off = (int64_t)(oh * 3600 + om * 60) * (*p == '-' ? -1 : 1);
    p += 6;
  }
  else return 0;
  if (*p != 0) return 0;
  int64_t t = daysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + sec - off;
  return t > 0 ? (uint32_t)t : 0;
}

bool time_local(uint32_t unixSecs, struct tm &out)
{
  if (!unixSecs) return false;
  time_t t = (time_t)unixSecs;
  return localtime_r(&t, &out) != nullptr;
}

void time_iso_local(uint32_t unixSecs, char *buf, size_t cap)
{
  struct tm tm;
  if (!time_local(unixSecs, tm))
  {
    snprintf(buf, cap, "?");
    return;
  }
  snprintf(buf, cap, "%04d-%02d-%02dT%02d:%02d:%02d+03:00", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
           tm.tm_min, tm.tm_sec);
}

void time_from_server(const char *iso)
{
  uint32_t t = iso_to_unix(iso);
  if (!t || s_src == TS_NTP) return; // SNTP wins when it has synced
  setSystem(t);
  s_src = TS_SERVER;
  s_synced = true;
  Serial.println("saat: sunucu zamani alindi");
}

void time_note_ntp() { s_ntpFlag = true; }

void time_on_rtc(bool valid, uint32_t rtcLocalSecs2000)
{
#if !USE_RTC
  (void)valid;
  (void)rtcLocalSecs2000;
  return;
#else
  s_rtcUnix = valid ? rtcLocalSecs2000 + UNIX_2000 - LOCAL_OFFSET_S : 0;
  if (valid && s_src == TS_NONE)
  {
    setSystem(s_rtcUnix);
    s_src = TS_RTC;
    Serial.println("saat: DS3231 kullaniliyor (henuz senkron yok)");
    return;
  }
  if (!s_synced) return;
  uint32_t now = time_unix();
  if (!now) return;
  int64_t diff = valid ? (int64_t)s_rtcUnix - (int64_t)now : 1000000;
  if (diff < 0) diff = -diff;
  if (diff <= RTC_TOLERANCE_S || millis() - s_lastRtcWrite < 10000) return;
  if (!valid && ++s_blindWrites > 3) return; // do not hammer a missing chip

  time_t t = (time_t)now + LOCAL_OFFSET_S;
  struct tm tm;
  gmtime_r(&t, &tm);
  if (tm.tm_year + 1900 < 2000 || tm.tm_year + 1900 > 2099) return;
  DateTime dt = {(uint16_t)(tm.tm_year + 1900), (uint8_t)(tm.tm_mon + 1), (uint8_t)tm.tm_mday, (uint8_t)tm.tm_hour,
                 (uint8_t)tm.tm_min, (uint8_t)tm.tm_sec};
  if (nfc_request_settime(dt))
  {
    s_lastRtcWrite = millis();
    Serial.println("saat: DS3231 guncelleniyor");
  }
#endif
}

void time_poll()
{
  if (s_ntpFlag)
  {
    s_ntpFlag = false;
    s_src = TS_NTP;
    s_synced = true;
    char b[32];
    time_iso_local(time_unix(), b, sizeof(b));
    Serial.printf("saat: NTP senkron %s\n", b);
  }
}
