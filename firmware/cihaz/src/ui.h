/*******************************************************************************
 * ui.h - the device screen: status bar, big clock, idle notice, and full-screen
 * overlays (card result, card enrolment, identify). LVGL objects are touched
 * from the loop task only. Screen texts are Turkish.
 ******************************************************************************/
#pragma once
#include <stdint.h>
#include <time.h>
#include <lvgl.h>
#include "net.h"

enum ResultKind : uint8_t
{
  RES_IN,           // green GIRIS
  RES_OUT,          // amber CIKIS
  RES_UNKNOWN,      // card not assigned
  RES_INACTIVE,     // staff inactive
  RES_ENROLLED,     // card assigned to the enrolling staff
  RES_CONFLICT,     // card belongs to somebody else
  RES_RANDOM,       // random-UID card, refused on the device
  RES_QUEUE_FULL,
  RES_QUEUE_ERROR,
  RES_UNPAIRED,
  RES_NO_TIME,
  RES_NO_TIME_WIFI,
  RES_NO_ROSTER,    // staff list not received yet
};

struct ResultView
{
  ResultKind kind;
  char name[64]; // staff name (IN / OUT / INACTIVE / ENROLLED) or the other holder (CONFLICT)
  char time[8];  // "09:00" or empty
  bool birthday; // RES_IN only: show the birthday celebration
};

enum NoticeLevel : uint8_t
{
  NOTICE_IDLE,  // "Kartinizi okutun"
  NOTICE_INFO,
  NOTICE_WARN,
  NOTICE_ERROR,
};

void ui_build();
void ui_tick(); // result timeout and progress bar, identify timeout

// WiFi level: 0 none, 1 weak (Zayif), 2 medium (Orta), 3 strong (Guclu).
// The one place that maps dBm to a level (idle screen and admin info page share it); 0 dBm = unknown.
inline int ui_wifi_level(int rssi) { return rssi == 0 ? 0 : (rssi >= -60 ? 3 : (rssi >= -70 ? 2 : 1)); }
void ui_set_status(int wifiLevel, bool serverUp, uint32_t pending, WifiReason wifiReason = WR_NONE);
void ui_set_clock(bool known, const struct tm &local);
void ui_set_device_name(const char *name);
// sub: optional second line (a T_ constant, kept by pointer); replaces the idle hint under the notice.
void ui_set_notice(NoticeLevel level, const char *text, const char *sub = nullptr);

void ui_show_result(const ResultView &v, uint32_t ms);
bool ui_result_active();

void ui_enroll_show(const char *staffName, int secsLeft);
void ui_enroll_hide();
bool ui_enroll_active();
void ui_set_enroll_cancel_cb(void (*cb)());

void ui_identify(bool on);

// Idle screen extras: "Güncelleme var" in the bottom bar, the long-press ring (0 = hidden, 1..100 = filled share).
void ui_set_update_available(bool on);
void ui_set_hold_progress(int pct);

// Why the QR on the idle screen is not live; the overlay and caption follow. qr.cpp reports it.
enum QrState : uint8_t
{
  QR_LIVE,
  QR_OFFLINE,  // no server link (the overlay tells WiFi from server by the status bar level)
  QR_NO_TIME,  // clock not set yet
  QR_DISABLED, // switched off by the server (or no secret)
  QR_UNPAIRED,
};
void ui_set_qr_state(QrState s);

// Empty 162x162 container on the white QR card of the idle screen; the QR renderer draws into it.
lv_obj_t *ui_qr_area();

// Full-screen info screens (SCR_INFO). Show again to update; hide only closes its own screen.
void ui_show_maintenance(int pct, int secsLeft);
void ui_hide_maintenance();
void ui_show_update_required(const char *fwVersion);
void ui_hide_update_required();

// Dev: "wifiyok", "zayif", "sunucuyok", "guncellemevar", "uzunbas", "bakim", "guncellemegerekli", "dogumgunu", "listebekleniyor", "kayiteski", "normal".
void ui_demo(const char *what);
