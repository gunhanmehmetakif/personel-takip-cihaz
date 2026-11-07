/*******************************************************************************
 * session.h - the device side of docs/cihaz-api-sozlesmesi.md, run on the main
 * loop: hello / welcome / state, write-ahead scan flow, queue drain, commands,
 * reports, pairing. Transport is net.cpp; screens are ui.cpp.
 ******************************************************************************/
#pragma once
#include "net.h"
#include "nfc.h"

void session_begin(uint32_t bootId, bool queueOk);
void session_tick();

void session_on_card(const NfcCard &card);
void session_on_card_removed();
void session_on_nfc_status(bool found);
void session_on_net(NetEvent &ev); // frees ev.text

// True when flash housekeeping may stall the cores: no card near the reader, no answer awaited, no result on screen.
bool session_idle();

// True when the WebSocket is up and the server's welcome has been received.
bool session_link_ready();

enum PairStart : uint8_t
{
  PS_STARTED, // POST /pair queued; the answer comes back as setup_on_pair_result()
  PS_NO_SERVER,
  PS_NO_WIFI,
  PS_BUSY,
  PS_QUEUE_FULL,
};
PairStart session_pair_begin(const char *code);

// Admin menu "unpair": forgets the pairing (WiFi and server stay) and clears the revoked notice.
void session_unpair_user();

// Maintenance screen (main.cpp) owns SCR_INFO while on; the "update required" screen waits for it.
void session_set_maintenance(bool on);

#ifdef DEV_ALLOW_PLAINTEXT_LAN
// Serial setup commands (dev build only). Both print their own outcome.
void session_pair(const char *code);
void session_unpair();
#endif
void session_print_status();
