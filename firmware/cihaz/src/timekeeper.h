/*******************************************************************************
 * timekeeper.h - one wall clock for the device (the ESP32 system clock, UTC).
 *
 * Sources: SNTP and serverTime from pair/welcome only (no RTC chip).
 * Main loop task only, except time_note_ntp() which any task may call.
 ******************************************************************************/
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>

enum TimeSource : uint8_t
{
  TS_NONE,
  TS_SERVER,
  TS_NTP,
};

#define TZ_ISTANBUL "<+03>-3"

void time_begin();                           // sets the TZ
uint32_t time_unix();                        // UTC seconds, 0 = unknown
TimeSource time_source();
bool time_synced();                          // NTP or server time received this boot
const char *time_source_name();
const char *time_source_code();              // "ntp" / "server" / "none" (contract values)
uint32_t time_synced_at();                   // unix time of the last NTP / server set, 0 = never

void time_from_server(const char *iso8601);  // pair / welcome serverTime
void time_note_ntp();                        // SNTP callback (any task)
void time_poll();                            // main loop

bool time_local(uint32_t unixSecs, struct tm &out);
void time_iso_local(uint32_t unixSecs, char *buf, size_t cap); // 2026-11-05T09:00:05+03:00

// "2026-11-05T06:00:03Z" / "...+03:00" / with fractions. 0 when it does not parse.
uint32_t iso_to_unix(const char *iso);
