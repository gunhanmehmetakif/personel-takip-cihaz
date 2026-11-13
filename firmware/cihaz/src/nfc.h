/*******************************************************************************
 * nfc.h - card polling, run by one core-0 task.
 *
 *   PN532 (I2C, DIP on I2C) on P4: pin1 GND, pin2 3.3V, pin3 IO17 SDA,
 *   pin4 IO18 SCL. Optional IRQ -> IO6, RSTPDN -> IO7.
 *   Wire1 at 100 kHz, address 0x24.
 *   Only this task touches Wire1.
 *
 * Results travel to the UI (core 1) as NfcEvent copies over a FreeRTOS queue.
 * Only the UID of a card is ever read: no APDU is sent, so the card number
 * (PAN), expiry or holder name of payment cards are never requested or logged.
 ******************************************************************************/
#pragma once
#include <Arduino.h>

struct NfcCard
{
  uint32_t seq;     // running read counter
  uint32_t atMs;    // millis() of the read
  uint8_t uidLen;
  uint8_t uid[10];
  uint8_t atqa[2];
  uint8_t sak;
  bool randomUid;   // 4-byte UID starting with 0x08: a phone / randomising card, never queued
  char uidHex[24];  // "04A1B2C3", uppercase, no separators
};

enum NfcEventType : uint8_t
{
  NFC_EV_CARD,
  NFC_EV_REMOVED,
  NFC_EV_STATUS,
};

struct NfcEvent
{
  NfcEventType type;
  bool found;    // STATUS: PN532 answered
  char fw[40];   // STATUS: "PN532 v1.6 (IC 0x32)"
  char scan[48]; // STATUS: "Wire1: 0x24"
  NfcCard card;  // CARD
};

// Starts the NFC task (core 0). Events are posted to `events`.
void nfc_start(QueueHandle_t events);

// Times the PN532 was lost and set up again since boot (any core).
uint32_t nfc_reset_count();

struct NfcHealth
{
  bool up;
  bool irq;
  bool resetWired;
  uint32_t resets;
  uint32_t lastCardMs;
};

NfcHealth nfc_health();
void nfc_request_reinit();
