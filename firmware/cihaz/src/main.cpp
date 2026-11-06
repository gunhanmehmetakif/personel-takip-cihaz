/*******************************************************************************
 * Personel takip cihazi - step A: hardware on the new platform (Arduino-ESP32 3.3.x,
 * LVGL 9). Demo app: RTC clock, card -> beep -> offline queue, touch test.
 *
 *   PN532 (I2C) on P4:  GND, 3.3V, SDA IO17, SCL IO18      (Wire1, 0x24)
 *   DS3231 (0x68) on the same Wire1 bus
 *   MAX98357A:          BCLK IO9 (P2), LRC IO14 (P2), DIN IO16 (P3), VIN 5V
 *   Touch (GT911):      Wire on IO8/IO4
 *   On-board NS4168:    IO2/IO41/IO42 parked LOW (else the amp hisses)
 *
 * Core 1: LVGL + canvas flush + queue writes (this file's loop). Core 0: nfc task, tone task.
 ******************************************************************************/
#include <Arduino.h>
#include <Preferences.h>
#include "board.h"
#include "nfc.h"
#include "queue.h"
#include "tone.h"
#include "ui_demo.h"

#define UNIX_2000 946684800u // seconds from 1970 to 2000
#define STATUS_MS 10000
#define IDLE_AFTER_CARD_MS 2000 // queue_maintain() waits this long after a card

static QueueHandle_t s_events;
static bool s_queueOk;
static uint32_t s_bootId;
static uint32_t s_seq;
static uint32_t s_lastCardMs;

static const char *resetName(esp_reset_reason_t r)
{
  switch (r)
  {
  case ESP_RST_POWERON: return "POWERON";
  case ESP_RST_EXT: return "EXT";
  case ESP_RST_SW: return "SW";
  case ESP_RST_PANIC: return "PANIC";
  case ESP_RST_INT_WDT: return "INT_WDT";
  case ESP_RST_TASK_WDT: return "TASK_WDT";
  case ESP_RST_WDT: return "WDT";
  case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
  case ESP_RST_BROWNOUT: return "BROWNOUT";
  default: return "UNKNOWN";
  }
}

static void queue_setup()
{
  Preferences prefs;
  uint32_t boots = 0;
  if (prefs.begin("dev", false))
  {
    boots = prefs.getUInt("boots", 0);
  }

  if (!queue_init())
  {
    Serial.println("queue: bolum yok!");
    s_bootId = boots + 1;
    prefs.putUInt("boots", s_bootId);
    prefs.end();
    return;
  }

  QueueRecovery rec = queue_recover();
  if (rec.corrupt || rec.cursorBad || rec.gap)
  {
    // Demo device: start clean. The real app must decide what to do with unsent records.
    Serial.printf("queue: BOZUK (corrupt=%d cursor=%d gap=%d), siliniyor\n", rec.corrupt, rec.cursorBad, rec.gap);
    queue_erase_all();
    rec = queue_recover();
  }
  // bootId must never go backwards relative to what is already in the queue.
  s_bootId = boots + 1;
  if (rec.hasNewest && s_bootId <= rec.newestBoot) s_bootId = rec.newestBoot + 1;
  prefs.putUInt("boots", s_bootId);
  prefs.end();

  s_queueOk = true;
  Serial.printf("queue: kayit=%u bekleyen=%u bos blok=%u silinecek=%u kurtarma=%u ms torn=%u olu=%u boot #%u\n",
                (unsigned)rec.records, (unsigned)rec.unacked, (unsigned)rec.sectorsFree,
                (unsigned)rec.sectorsNeedErase, (unsigned)rec.recoveryMs, (unsigned)rec.tornTails,
                (unsigned)rec.deadSlots, (unsigned)s_bootId);
}

static void handle_card(const NfcCard &card)
{
  s_lastCardMs = millis();
  if (card.randomUid)
  {
    Serial.printf("kart: uid=%s rastgele UID, kuyruga yazilmadi\n", card.uidHex);
    ui_demo_card_result(card, CARD_RANDOM_UID, 0, queue_unacked());
    return;
  }
  if (!s_queueOk)
  {
    ui_demo_card_result(card, CARD_QUEUE_ERROR, 0, 0);
    return;
  }

  QueueRecord r;
  memset(&r, 0, sizeof(r));
  r.bootId = s_bootId;
  r.seq = ++s_seq;
  r.uptimeMs = card.atMs;
  r.uidLen = card.uidLen;
  memcpy(r.uid, card.uid, card.uidLen);
  // The DS3231 keeps Istanbul wall-clock time; stored as "seconds since 1970 as if it were UTC".
  r.unixTime = card.hasTime ? card.rtcSecs + UNIX_2000 : 0;

  uint32_t t0 = micros();
  QueueResult res = queue_append(r);
  uint32_t us = micros() - t0;
  if (res != Q_OK) s_seq--;
  Serial.printf("kart: uid=%s sira=%u.%u zaman=%s ekleme=%u us sonuc=%d bekleyen=%u\n", card.uidHex,
                (unsigned)r.bootId, (unsigned)r.seq, card.hasTime ? "var" : "yok", (unsigned)us, (int)res,
                (unsigned)queue_unacked());
  ui_demo_card_result(card, res == Q_OK ? CARD_QUEUED : (res == Q_FULL ? CARD_QUEUE_FULL : CARD_QUEUE_ERROR), us,
                      queue_unacked());
}

// Bench commands over serial: a = ack the whole queue, T<date time> = set the RTC
// (T2026-11-05 14:30:00 + newline), t / e = test beeps.
static void handle_serial()
{
  static char line[40];
  static int len = -1; // -1: not collecting a T line
  static uint32_t started;
  if (len >= 0 && millis() - started > 10000) len = -1;
  while (Serial.available())
  {
    int c = Serial.read();
    if (len >= 0)
    {
      if (c == '\r') continue;
      if (c != '\n')
      {
        if (len < (int)sizeof(line) - 1) line[len++] = (char)c;
        else len = (int)sizeof(line); // overflow marker
        continue;
      }
      bool over = len >= (int)sizeof(line);
      line[over ? 0 : len] = 0;
      len = -1;
      int y, mo, d, h, mi, s, used = 0;
      if (over || sscanf(line, "%d-%d-%d %d:%d:%d%n", &y, &mo, &d, &h, &mi, &s, &used) != 6 || line[used] != 0)
      {
        Serial.println("rtc: HATA bicim, beklenen T2026-11-05 14:30:00");
        continue;
      }
      DateTime dt = {(uint16_t)y, (uint8_t)mo, (uint8_t)d, (uint8_t)h, (uint8_t)mi, (uint8_t)s};
      if (y < 2000 || y > 2099 || !rtc_fields_ok(dt)) Serial.println("rtc: HATA aralik disi");
      else if (!nfc_request_settime(dt)) Serial.println("rtc: HATA mesgul, tekrar dene");
      continue;
    }
    if (c == 'T')
    {
      len = 0;
      started = millis();
    }
    else if (c == 't') tone_play(TONE_OK);
    else if (c == 'e') tone_play(TONE_ERR);
    else if (c == 'a' && s_queueOk)
    {
      int n = queue_ack(queue_unacked(), nullptr);
      Serial.printf("queue: %d kayit onaylandi, bekleyen=%u\n", n, (unsigned)queue_unacked());
    }
  }
}

static void print_status()
{
  static uint32_t last;
  uint32_t now = millis();
  if (now - last < STATUS_MS) return;
  uint32_t dt = now - last;
  last = now;
  BoardStats bs = board_take_stats();
  float fps = bs.refreshes * 1000.0f / dt;
  float perRender = bs.refreshes ? (float)bs.renderMs / bs.refreshes : 0;
  float perFlush = bs.refreshes ? (float)bs.flushMs / bs.refreshes : 0;
  Serial.printf("durum: heap=%u (en buyuk blok %u) psram=%u lvgl=%.1f yenileme/sn render=%.1f ms flush=%.1f ms kuyruk=%u\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)ESP.getFreePsram(), fps, perRender, perFlush, (unsigned)(s_queueOk ? queue_unacked() : 0));
}

void setup()
{
  // The NS4168 has no enable pin; leave its I2S lines floating and it amplifies the QSPI noise.
  const uint8_t parked[] = {2, 41, 42};
  for (uint8_t p : parked)
  {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }

  Serial.begin(115200);
  Serial.setTxTimeoutMs(0); // no USB host (device on its own): never block on a full CDC buffer
  delay(1500); // let the USB monitor attach so the boot lines are not lost
  Serial.printf("cihaz: basliyor (Arduino-ESP32 %s, IDF %s)\n", ESP.getSdkVersion(), IDF_VER);
  Serial.printf("boot: reset sebebi = %s, heap=%u psram=%u\n", resetName(esp_reset_reason()),
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());

  if (!board_begin())
  {
    Serial.println("cihaz: panel acilamadi");
    return;
  }
  Serial.printf("boot: panel hazir, psram=%u\n", (unsigned)ESP.getFreePsram());
  ui_demo_build();

  queue_setup();

  s_events = xQueueCreate(6, sizeof(NfcEvent));
  tone_begin();
  nfc_start(s_events);
}

void loop()
{
  static NfcEvent ev;
  if (s_events)
  {
    while (xQueueReceive(s_events, &ev, 0) == pdTRUE)
    {
      if (ev.type == NFC_EV_CARD) handle_card(ev.card);
      else ui_demo_on_event(ev);
    }
  }
  handle_serial();

  uint32_t wait = board_poll();
  print_status();

  // Flash erase stalls both cores for milliseconds: only when nothing is going on.
  static uint32_t lastMaint;
  uint32_t now = millis();
  if (s_queueOk && now - s_lastCardMs > IDLE_AFTER_CARD_MS && now - lastMaint >= 100)
  {
    lastMaint = now;
    queue_maintain(nullptr);
  }

  delay(wait > 20 ? 20 : (wait < 2 ? 2 : wait));
}
