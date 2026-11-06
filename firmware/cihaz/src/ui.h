/*******************************************************************************
 * ui.h - the device screen: status bar, big clock, idle notice, and full-screen
 * overlays (card result, card enrolment, identify). LVGL objects are touched
 * from the loop task only. Screen texts are Turkish.
 ******************************************************************************/
#pragma once
#include <stdint.h>
#include <time.h>

enum ResultKind : uint8_t
{
  RES_IN,           // green GIRIS
  RES_OUT,          // amber CIKIS
  RES_UNKNOWN,      // card not assigned
  RES_INACTIVE,     // staff inactive
  RES_ENROLLED,     // card assigned to the enrolling staff
  RES_CONFLICT,     // card belongs to somebody else
  RES_SAVED,        // stored, server did not answer in time
  RES_RANDOM,       // random-UID card, refused on the device
  RES_QUEUE_FULL,
  RES_QUEUE_ERROR,
  RES_UNPAIRED,
};

struct ResultView
{
  ResultKind kind;
  char name[64]; // staff name (IN / OUT / INACTIVE / ENROLLED) or the other holder (CONFLICT)
  char time[8];  // "09:00" or empty
};

enum NoticeLevel : uint8_t
{
  NOTICE_IDLE,  // "Kartinizi okutun"
  NOTICE_INFO,
  NOTICE_WARN,
  NOTICE_ERROR,
};

void ui_build();
void ui_tick(); // result timeout, identify blink

// WiFi level: 0 none, 1 weak (Zayif), 2 medium (Orta), 3 strong (Guclu).
void ui_set_status(int wifiLevel, bool serverUp, uint32_t pending);
void ui_set_clock(bool known, const struct tm &local);
void ui_set_device_name(const char *name);
void ui_set_notice(NoticeLevel level, const char *text);

void ui_show_result(const ResultView &v, uint32_t ms);
bool ui_result_active();

void ui_enroll_show(const char *staffName, int secsLeft);
void ui_enroll_hide();
bool ui_enroll_active();
void ui_set_enroll_cancel_cb(void (*cb)());

void ui_identify(bool on);
