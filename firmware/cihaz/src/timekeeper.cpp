#include "timekeeper.h"
#include <Arduino.h>
#include <sys/time.h>
#include <time.h>

#define MIN_VALID_UNIX 1700000000u // Nov 2023: anything earlier is "never set"

static TimeSource s_src = TS_NONE;
static volatile bool s_ntpFlag;
static bool s_synced;
static uint32_t s_syncedAt; // unix time of the last NTP / server set, 0 = none

void time_begin()
{
  setenv("TZ", TZ_ISTANBUL, 1);
  tzset();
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
  default: return "yok";
  }
}

const char *time_source_code()
{
  switch (s_src)
  {
  case TS_NTP: return "ntp";
  case TS_SERVER: return "server";
  default: return "none";
  }
}

uint32_t time_synced_at() { return s_syncedAt; }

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
  s_syncedAt = t;
  Serial.println("saat: sunucu zamani alindi");
}

void time_note_ntp() { s_ntpFlag = true; }

void time_poll()
{
  if (s_ntpFlag)
  {
    s_ntpFlag = false;
    s_src = TS_NTP;
    s_synced = true;
    s_syncedAt = time_unix();
    char b[32];
    time_iso_local(time_unix(), b, sizeof(b));
    Serial.printf("saat: NTP senkron %s\n", b);
  }
}
