/*******************************************************************************
 * ui_setup.h - the setup flow on SCR_SETUP: boot progress, WiFi list and
 * password, pairing code, server address. Loop task only.
 *
 * Boot flow: open SETUP_BOOT once at start. It shows WiFi / time / server
 * progress, jumps to the WiFi list when no network is saved, to the pairing
 * code when WiFi is up but the device is not paired, and closes itself when
 * the server link is up (or after ~20 s, leaving the normal screen).
 * Opened from outside (admin menu) with any other page, the first page gets a
 * back button that closes the flow.
 ******************************************************************************/
#pragma once
#include <stdint.h>
#include "net.h"

enum SetupPage : uint8_t
{
  SETUP_BOOT,
  SETUP_WIFI_LIST,
  SETUP_PAIR,
  SETUP_SERVER,
};

enum PairOutcome : uint8_t
{
  PAIR_OK,
  PAIR_CODE_INVALID, // server answered 4xx
  PAIR_UNREACHABLE,  // transport / TLS / timeout / 5xx / unusable answer
};

void setup_begin(); // registers SCR_SETUP, after ui_build()
void setup_open(SetupPage page);
void setup_close();
bool setup_active();
void setup_tick(); // main loop

// From session_on_net().
void setup_on_scan(int count); // NE_SCAN
void setup_on_wifi_try(WifiReason reason, uint16_t id); // NE_WIFI_TRY
void setup_on_pair_result(PairOutcome outcome);
