/*******************************************************************************
 * ui_demo.h - step A demo screen: font/glyph check, RTC clock, last card +
 * queue append time, touch test button. LVGL objects are touched from the
 * loop task only.
 ******************************************************************************/
#pragma once
#include <stdint.h>
#include "nfc.h"

void ui_demo_build();

// CLOCK and STATUS events; CARD/REMOVED are handled through the calls below.
void ui_demo_on_event(const NfcEvent &ev);

enum CardOutcome : uint8_t
{
  CARD_QUEUED,      // appended to the queue
  CARD_RANDOM_UID,  // rejected: random UID, not queued
  CARD_QUEUE_FULL,
  CARD_QUEUE_ERROR, // queue missing or I/O error
};

// appendUs: duration of queue_append() (CARD_QUEUED only); unacked: queue length after the append.
void ui_demo_card_result(const NfcCard &card, CardOutcome outcome, uint32_t appendUs, uint32_t unacked);
