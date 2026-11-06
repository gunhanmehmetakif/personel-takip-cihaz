/*******************************************************************************
 * rtc.h - DS3231 on the shared Wire1 bus (HW-084 module, address 0x68).
 *
 * The bus calls (rtc_snapshot / rtc_read / rtc_set / rtc_temp / rtc_osf) may be
 * made from the nfc task ONLY. The date helpers at the bottom are pure and safe
 * on any core. The RTC keeps local time; there is no time zone handling.
 ******************************************************************************/
#pragma once
#include <Arduino.h>

struct DateTime
{
  uint16_t year; // 2000..2099
  uint8_t month; // 1..12
  uint8_t day;   // 1..31
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
};

struct RtcSnap
{
  DateTime dt;
  bool timeOk;    // registers decoded to a sane date
  bool osf;       // oscillator stopped: the time is not trustworthy
  int tempCenti;  // degrees C * 100
};

// One I2C transaction (registers 0x00..0x12). False when the chip does not answer.
bool rtc_snapshot(RtcSnap &s);

bool rtc_read(DateTime &dt);            // false on I2C failure or garbage registers
bool rtc_set(const DateTime &dt);       // writes the time, then clears OSF
bool rtc_temp(int &centi);
int rtc_osf();                          // 1 stopped, 0 running, -1 I2C failure

// ---- pure helpers -----------------------------------------------------------
bool rtc_fields_ok(const DateTime &dt); // ranges incl. days in month
uint32_t rtc_to_secs(const DateTime &dt);  // seconds since 2000-01-01 00:00:00
DateTime rtc_from_secs(uint32_t secs);
