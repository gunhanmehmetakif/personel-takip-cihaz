/*******************************************************************************
 * settings.h - everything the device keeps in NVS (namespace "cfg"): WiFi,
 * server address, pairing secrets and the last applied server state.
 *
 * Main loop task only. token / qrSecret / WiFi password / PIN hash never leave
 * this struct except toward their one consumer, and are never printed.
 ******************************************************************************/
#pragma once
#include <stdint.h>

struct Settings
{
  char ssid[33];
  char pass[65];
  char server[96]; // base URL, e.g. https://host or http://192.168.1.20:8080

  bool paired;
  char deviceId[16];
  char deviceName[48];
  char token[96];
  char qrSecret[64];
  char wsUrl[128];
  char qrBaseUrl[128];

  uint32_t stateVersion; // 0 = no state received yet
  char displayName[48];
  uint8_t brightness;      // 0-100
  uint8_t volume;          // 0-100
  uint8_t resultScreenSec; // 1-10
  bool qrEnabled;
  uint8_t qrPeriodSec;
  char pinSalt[40];
  char pinHash[64];
  uint8_t pinLen;       // 4-6, digits of the admin PIN
  char fwLatest[12];    // "x.y.z" or empty (unknown)
  char fwMin[12];
};

extern Settings g_set;

void settings_load();
void settings_save_wifi();
void settings_save_server();
void settings_save_pairing();
void settings_clear_pairing(); // forgets token/qrSecret/state; keeps WiFi and server
void settings_save_state();
bool settings_clear_all(); // factory reset: wipes the whole NVS namespace and returns g_set to defaults
