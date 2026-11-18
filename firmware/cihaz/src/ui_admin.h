/*******************************************************************************
 * ui_admin.h - admin access: long press on the idle screen, PIN entry, admin
 * menu and its confirm dialogs (SCR_ADMIN, SCR_CONFIRM). No business logic:
 * everything it needs comes through AdminHooks. Loop task only.
 *
 * Flow: a 3 s hold on the idle screen calls on_hold_complete() (admin_open()
 * when that is null). admin_open() shows the PIN page, or the menu when
 * pin_required() is false. The whole admin session closes after 60 s without
 * touch. The admin screens are closed BEFORE action() runs, so a flow opened
 * by the action (SCR_SETUP lies below SCR_ADMIN) is visible at once.
 ******************************************************************************/
#pragma once
#include <stdint.h>
#include "net.h"

enum AdminAction : uint8_t
{
  ADMIN_WIFI,    // open the WiFi list of the setup flow
  ADMIN_SERVER,  // open the server address page of the setup flow
  ADMIN_RESTART, // confirmed in the dialog
  ADMIN_UNPAIR,  // confirmed in the dialog
  ADMIN_FACTORY_RESET, // confirmed in the dialog
  ADMIN_CLOSE,   // closed by the user (Kapat / Iptal) or by the 60 s idle timeout
};

struct AdminInfo
{
  char deviceName[48];
  char fw[16];
  char ip[16];   // empty = no WiFi
  char ssid[33]; // not shown by the current design
  int rssi;      // dBm; 0 = unknown
  bool wifiUp;
  WifiReason wifiReason;
  uint8_t wifiCode;
  bool serverUp;
  uint32_t pending;
  char server[64]; // not shown by the current design
};

struct AdminHooks
{
  void (*on_hold_complete)(); // optional; null = admin_open()
  bool (*pin_required)();
  int (*pin_length)();            // 4-6
  bool (*pin_check)(const char *pin); // digits only, NUL terminated
  uint32_t (*lockout_ms_left)();  // > 0: keys are off and a countdown shows
  void (*action)(AdminAction a);
  int (*get_brightness)();        // 10-100
  void (*set_brightness)(int pct); // called while the slider moves; persist lazily
  int (*get_volume)();            // 0-100
  void (*set_volume)(int pct);    // called while the slider moves; persist lazily
  void (*info)(AdminInfo &out);
};

void admin_begin(const AdminHooks &h); // after ui_build(); registers the screens and the long-press listener
void admin_open();
void admin_close();
bool admin_active();
void admin_tick(); // main loop: long-press progress, lockout countdown, info refresh, idle timeout

// Dev: "pin", "pinyanlis", "menu", "onay", "yeniden", "sifirla" (fake hooks, no effect on the device). Empty in release.
void admin_demo(const char *what);
