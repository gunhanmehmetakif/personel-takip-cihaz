/*******************************************************************************
 * Personel takip cihazi - device firmware: card reader, local result from the staff list, offline queue,
 * WebSocket session (docs/cihaz-api-sozlesmesi.md, v3).
 *
 *   PN532 (I2C) on P4:  GND, 3.3V, SDA IO17, SCL IO18      (Wire1, 0x24)
 *   Clock: SNTP / server time only (no RTC chip is used)
 *   MAX98357A:          BCLK IO9 (P2), LRC IO14 (P2), DIN IO16 (P3), VIN 5V
 *   Touch (GT911):      Wire on IO8/IO4
 *   On-board NS4168:    IO2/IO41/IO42 parked LOW (else the amp hisses)
 *
 * Core 1: LVGL, protocol (session.cpp), queue writes (this file's loop).
 * Core 0: nfc task, tone task, net task (WiFi / TLS / WebSocket).
 ******************************************************************************/
#include <Arduino.h>
#include <Preferences.h>
#include "admin_glue.h"
#include "attendance.h"
#include "board.h"
#include "cli.h"
#include "evlog.h"
#include "net.h"
#include "nfc.h"
#include "qr.h"
#include "queue.h"
#include "roster.h"
#include "session.h"
#include "settings.h"
#include "timekeeper.h"
#include "tone.h"
#include "ui.h"
#include "ui_setup.h"
#include "version.h"

#define STATUS_MS 30000
#define MAINT_MIN_SECTORS 3 // fewer sectors to erase are not worth a screen
#define MAINT_STEP_MS 30
#define MAINT_EST_MS 60 // one erase + one loop turn, for the "seconds left" estimate

static QueueHandle_t s_events;    // nfc task -> loop
static QueueHandle_t s_netEvents; // net task -> loop
static bool s_queueOk;
static uint32_t s_bootId;
static QueueRecovery s_queueRecovery;
static char s_rstNow[16], s_rstPrev[16];
static bool s_ready; // setup() got as far as starting the tasks
static bool s_maint, s_maintFailed;
static uint32_t s_maintTotal;

const char *boot_reset_name() { return s_rstNow; }
const char *boot_prev_reset_name() { return s_rstPrev; }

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
  case ESP_RST_USB: return "USB";
  case ESP_RST_JTAG: return "JTAG";
  case ESP_RST_SDIO: return "SDIO";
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
  auto save_reset = [&prefs]()
  {
    String prev = prefs.getString("rst", "-");
    snprintf(s_rstPrev, sizeof(s_rstPrev), "%s", prev.c_str());
    prefs.putString("rst", s_rstNow);
    Serial.printf("boot: onceki reset sebebi = %s\n", s_rstPrev);
  };

  if (!queue_init())
  {
    Serial.println("queue: bolum yok!");
    s_bootId = boots + 1;
    prefs.putUInt("boots", s_bootId);
    save_reset();
    prefs.end();
    return;
  }

  QueueRecovery rec = queue_recover();
  s_queueRecovery = rec;
  // bootId must never go backwards relative to what is already in the queue.
  s_bootId = boots + 1;
  if (rec.hasNewest && s_bootId <= rec.newestBoot) s_bootId = rec.newestBoot + 1;
  prefs.putUInt("boots", s_bootId);
  save_reset();
  prefs.end();

  s_queueOk = true;
  Serial.printf("queue: kayit=%u bekleyen=%u bos blok=%u silinecek=%u kurtarma=%u ms torn=%u olu=%u boot #%u\n",
                (unsigned)rec.records, (unsigned)rec.unacked, (unsigned)rec.sectorsFree,
                (unsigned)rec.sectorsNeedErase, (unsigned)rec.recoveryMs, (unsigned)rec.tornTails,
                (unsigned)rec.deadSlots, (unsigned)s_bootId);
}

static void maint_show(uint32_t need)
{
  uint32_t total = s_maintTotal ? s_maintTotal : 1;
  if (need > total) need = total;
  int pct = (int)((total - need) * 100 / total);
  int secs = (int)((need * MAINT_EST_MS + 999) / 1000);
  ui_show_maintenance(pct, secs < 1 && need ? 1 : secs);
}

// Flash erase stalls both cores for milliseconds: only when nothing is going on. A large pile of sectors to erase
// (first boot, after a cleared queue) gets the maintenance screen with a progress bar.
static void maintenance_tick()
{
  static uint32_t last;
  if (!s_queueOk) return;
  uint32_t now = millis();
  uint32_t need = queue_sectors_need_erase();
  if (s_maint && need == 0)
  {
    s_maint = false;
    ui_hide_maintenance();
    session_set_maintenance(false);
    return;
  }
  if (!s_maint && !s_maintFailed && need >= MAINT_MIN_SECTORS && session_idle())
  {
    s_maint = true;
    s_maintTotal = need;
    session_set_maintenance(true);
    maint_show(need);
    last = now;
    return; // the loop draws the screen once before the first erase
  }
  if (now - last < (uint32_t)(s_maint ? MAINT_STEP_MS : 100) || !session_idle()) return;
  last = now;
  int r = queue_maintain(nullptr);
  if (r < 0 && s_maint)
  {
    s_maint = false;
    s_maintFailed = true; // do not loop on a failing erase
    ui_hide_maintenance();
    session_set_maintenance(false);
    return;
  }
  if (s_maint) maint_show(queue_sectors_need_erase());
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
  Serial.printf("sistem: heap=%u (en buyuk blok %u) psram=%u lvgl=%.1f yenileme/sn kuyruk=%u\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)ESP.getFreePsram(), fps, (unsigned)(s_queueOk ? queue_unacked() : 0));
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
  delay(1500);              // let the USB monitor attach so the boot lines are not lost
  Serial.printf("cihaz: basliyor (Arduino-ESP32 %s, IDF %s)\n", ESP.getSdkVersion(), IDF_VER);
  snprintf(s_rstNow, sizeof(s_rstNow), "%s", resetName(esp_reset_reason()));
  Serial.printf("boot: reset sebebi = %s, heap=%u psram=%u\n", s_rstNow,
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());

  if (!board_begin())
  {
    Serial.println("cihaz: panel acilamadi");
    return;
  }
  Serial.printf("boot: panel hazir, psram=%u\n", (unsigned)ESP.getFreePsram());
  ui_build();
  setup_begin();
  admin_glue_begin();

  settings_load();
  roster_load();
  att_begin();
  time_begin();
  queue_setup();
  evlog_begin(s_bootId);
  if (s_queueRecovery.gap || s_queueRecovery.cursorBad)
    evlog_add(EV_QUEUE_GAP, (s_queueRecovery.gap ? 1 : 0) | (s_queueRecovery.cursorBad ? 2 : 0));
  if (s_queueRecovery.badSlots) evlog_add(EV_QUEUE_BAD_SLOT, s_queueRecovery.badSlots);
  if (s_queueRecovery.structural)
    evlog_add(EV_QUEUE_REBUILT, s_queueRecovery.rebuiltOk ? s_queueRecovery.rebuiltRecovered : 0,
              s_queueRecovery.rebuiltOk ? s_queueRecovery.rebuiltLost : -1);
  esp_reset_reason_t reason = esp_reset_reason();
  int resetCode = reason == ESP_RST_POWERON ? 0 : reason == ESP_RST_SW ? 1 :
                  reason == ESP_RST_PANIC ? 2 :
                  (reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT || reason == ESP_RST_WDT) ? 3 :
                  reason == ESP_RST_BROWNOUT ? 4 : reason == ESP_RST_USB ? 5 : 6;
  int major = 0, minor = 0, patch = 0;
  sscanf(FW_VERSION, "%d.%d.%d", &major, &minor, &patch);
  evlog_add(EV_BOOT, resetCode, major * 10000 + minor * 100 + patch);
  session_begin(s_bootId, s_queueOk);
  qr_begin();
  cli_begin(s_queueOk);

  s_events = xQueueCreate(6, sizeof(NfcEvent));
  s_netEvents = xQueueCreate(8, sizeof(NetEvent));
  tone_begin();
  nfc_start(s_events);
  net_begin(s_netEvents);

  Serial.printf("boot: wifi=%s sunucu=%s eslesme=%s\n", g_set.ssid[0] ? g_set.ssid : "(yok)",
                g_set.server[0] ? g_set.server : "(yok)", g_set.paired ? g_set.deviceId : "(yok)");
  net_wifi(g_set.ssid, g_set.pass);
  if (g_set.paired) net_ws_start(g_set.wsUrl, g_set.token);
  setup_open(SETUP_BOOT);
  Serial.println("komutlar icin 'help' yazin");
  s_ready = true;
}

void loop()
{
  if (!s_ready)
  {
    delay(100);
    return;
  }
  static NfcEvent ev;
  if (s_events)
  {
    while (xQueueReceive(s_events, &ev, 0) == pdTRUE)
    {
      switch (ev.type)
      {
      case NFC_EV_CARD: session_on_card(ev.card); break;
      case NFC_EV_REMOVED: session_on_card_removed(); break;
      case NFC_EV_STATUS: session_on_nfc_status(ev.found); break;
      }
    }
  }
  static NetEvent nev;
  if (s_netEvents)
  {
    while (xQueueReceive(s_netEvents, &nev, 0) == pdTRUE) session_on_net(nev);
  }
  cli_poll();
  time_poll();
  session_tick();
  setup_tick();
  admin_glue_tick();
  qr_tick();
  ui_tick();

  uint32_t wait = board_poll();
  print_status();

  maintenance_tick();

  delay(wait > 20 ? 20 : (wait < 2 ? 2 : wait));
}

#ifdef DEV_ALLOW_PLAINTEXT_LAN
uint32_t boot_current_id() { return s_bootId; }
#endif
