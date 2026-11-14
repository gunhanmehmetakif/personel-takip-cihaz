#pragma once
#include <Arduino.h>

enum EvCode : uint8_t
{
  EV_BOOT, EV_NFC_LOST, EV_NFC_BACK, EV_WIFI_DOWN, EV_WIFI_UP,
  EV_WS_DOWN, EV_WS_UP, EV_TIME_SET, EV_QUEUE_FULL, EV_QUEUE_WIPED,
  EV_ROSTER_ERROR, EV_ENROLL_TIMEOUT, EV_LOW_HEAP,
  EV_QUEUE_GAP, EV_QUEUE_BAD_SLOT, EV_QUEUE_REBUILT
};

struct __attribute__((packed)) EvRecord
{
  uint32_t id;
  uint32_t unixTime;
  uint32_t upMs;
  uint16_t boot;
  uint8_t code;
  uint8_t pad;
  int32_t a;
  int32_t b;
};
static_assert(sizeof(EvRecord) == 24, "EvRecord size");

void evlog_begin(uint32_t bootId);
void evlog_add(uint8_t code, int32_t a = 0, int32_t b = 0);
void evlog_post(uint8_t code, int32_t a = 0, int32_t b = 0);
void evlog_tick(uint32_t nowMs);
size_t evlog_unsent(EvRecord *out, size_t max);
size_t evlog_recent(EvRecord *out, size_t max);
void evlog_ack(uint32_t upTo);
size_t evlog_count();
const char *evlog_code_name(uint8_t code);
void evlog_print();
