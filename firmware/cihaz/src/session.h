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

// Serial setup commands. Both print their own outcome.
void session_pair(const char *code);
void session_unpair();
void session_print_status();
