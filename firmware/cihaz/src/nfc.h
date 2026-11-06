/*******************************************************************************
 * nfc.h - card polling, run by one core-0 task.
 *
 *   PN532 (I2C, DIP on I2C) on P4: pin1 GND, pin2 3.3V, pin3 IO17 SDA,
 *   pin4 IO18 SCL. Wire1 at 100 kHz, address 0x24. IRQ/RST not connected.
 *   The DS3231 (0x68) shares that same bus. Only this task touches Wire1:
 *   it serves RTC work between PN532 polls.
 *
 * Results travel to the UI (core 1) as NfcEvent copies over a FreeRTOS queue.
 * Only the UID of a card is ever read: no APDU is sent, so the card number
 * (PAN), expiry or holder name of payment cards are never requested or logged.
 ******************************************************************************/
#pragma once
#include <Arduino.h>
#include "rtc.h"

struct NfcCard
{
  uint32_t seq;     // running read counter
  uint32_t atMs;    // millis() of the read
  uint8_t uidLen;
  uint8_t uid[10];
  uint8_t atqa[2];
  uint8_t sak;
  bool randomUid;   // 4-byte UID starting with 0x08: a phone / randomising card, never queued
  bool hasTime;     // DS3231 was valid at read time
  uint32_t rtcSecs; // local seconds since 2000-01-01 (hasTime)
  char uidHex[24];  // "04A1B2C3", uppercase, no separators
};

enum NfcEventType : uint8_t
{
  NFC_EV_CARD,
  NFC_EV_REMOVED,
  NFC_EV_STATUS,
  NFC_EV_CLOCK, // once a second: DS3231 state
};

struct NfcEvent
{
  NfcEventType type;
  bool found;    // STATUS: PN532 answered
  char fw[40];   // STATUS: "PN532 v1.6 (IC 0x32)"
  char scan[48]; // STATUS: "Wire1: 0x24 0x68"
  NfcCard card;  // CARD

  // CLOCK
  bool rtcFound; // chip answered
  bool rtcOsf;   // oscillator stopped
  bool rtcValid; // found && !osf && sane date
  uint32_t rtcSecs;
  int rtcTemp;   // centi-degrees C
};

// Starts the NFC task (core 0). Events are posted to `events`.
void nfc_start(QueueHandle_t events);

// Request for the nfc task, the only owner of Wire1. Safe from any core;
// false when the request queue is full. The new time shows up in the next CLOCK event.
bool nfc_request_settime(const DateTime &dt);
