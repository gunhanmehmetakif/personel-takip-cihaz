#include "admin_glue.h"
#include <Arduino.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <string.h>
#include "board.h"
#include "net.h"
#include "queue.h"
#include "session.h"
#include "settings.h"
#include "tone.h"
#include "ui.h"
#include "ui_admin.h"
#include "ui_setup.h"
#include "version.h"

#define PERSIST_DELAY_MS 2000 // slider moves are merged into one NVS write
#define RESTART_DELAY_MS 400
#define RESTART_IDLE_MAX_MS 3000 // wait this long at most for the session to go idle
#define RESET_WS_CLOSE_MS 300
#define WRONG_PER_STEP 5

static const uint32_t LOCK_STEP_MS[] = {30000, 60000, 120000, 300000};

static uint8_t s_wrong;      // wrong entries since the last lock / success
static uint8_t s_lockLevel;  // next lock duration index (RAM only: a restart resets it)
static uint32_t s_lockUntil; // millis(); 0 = not locked
static bool s_dirty;
static uint32_t s_persistAt;
static uint32_t s_restartAt;
static bool s_restartPending;
static uint8_t s_resetStage; // 0 = none, 1 = waiting for idle, 2 = socket closing
static uint32_t s_resetAt;
static uint32_t s_resetStart;

// base64url -> bytes; returns the decoded length, 0 on any error.
static size_t b64url_decode(const char *in, uint8_t *out, size_t cap)
{
  char tmp[96];
  size_t n = strlen(in);
  if (n == 0 || n + 4 >= sizeof(tmp)) return 0;
  for (size_t i = 0; i < n; i++) tmp[i] = in[i] == '-' ? '+' : (in[i] == '_' ? '/' : in[i]);
  while (n % 4) tmp[n++] = '=';
  tmp[n] = 0;
  size_t olen = 0;
  if (mbedtls_base64_decode(out, cap, &olen, (const uint8_t *)tmp, n) != 0) return 0;
  return olen;
}

static void mark_dirty()
{
  s_dirty = true;
  s_persistAt = millis() + PERSIST_DELAY_MS;
}

static void persist_now()
{
  if (!s_dirty) return;
  s_dirty = false;
  settings_save_state();
}

static uint32_t lock_left()
{
  if (!s_lockUntil) return 0;
  int32_t left = (int32_t)(s_lockUntil - millis());
  if (left <= 0)
  {
    s_lockUntil = 0;
    return 0;
  }
  return (uint32_t)left;
}

// ---- hooks ----------------------------------------------------------------------------------------------

static bool has_pin() { return g_set.pinSalt[0] && g_set.pinHash[0]; }

// Unpaired devices are never asked; a paired device without a PIN from the server is not asked either (contract 5, open point).
static bool pin_required() { return g_set.paired && has_pin(); }

static int pin_length() { return g_set.pinLen >= 4 && g_set.pinLen <= 6 ? g_set.pinLen : 4; }

static bool pin_check(const char *pin)
{
  if (lock_left()) return false;
  bool ok = false;
  uint8_t buf[64], want[48], got[32];
  size_t plen = strlen(pin);
  size_t saltLen = b64url_decode(g_set.pinSalt, buf, 48);
  size_t wantLen = b64url_decode(g_set.pinHash, want, sizeof(want));
  if (saltLen && wantLen == sizeof(got) && plen && plen <= 6)
  {
    memcpy(buf + saltLen, pin, plen);
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (info && mbedtls_md(info, buf, saltLen + plen, got) == 0)
    {
      uint8_t diff = 0;
      for (size_t i = 0; i < sizeof(got); i++) diff |= (uint8_t)(got[i] ^ want[i]);
      ok = diff == 0;
    }
  }
  memset(buf, 0, sizeof(buf));
  memset(got, 0, sizeof(got));

  if (ok)
  {
    s_wrong = 0;
    s_lockLevel = 0;
    return true;
  }
  if (++s_wrong >= WRONG_PER_STEP)
  {
    s_wrong = 0;
    uint8_t step = s_lockLevel < sizeof(LOCK_STEP_MS) / sizeof(LOCK_STEP_MS[0]) ? s_lockLevel : 3;
    if (s_lockLevel < 255) s_lockLevel++;
    s_lockUntil = millis() + LOCK_STEP_MS[step];
    if (!s_lockUntil) s_lockUntil = 1;
    Serial.printf("yonetim: %u sn kilit\n", (unsigned)(LOCK_STEP_MS[step] / 1000));
  }
  return false;
}

static void on_hold_complete()
{
  if (setup_active() || ui_result_active() || ui_enroll_active()) return;
  admin_open();
}

static void action(AdminAction a)
{
  switch (a)
  {
  case ADMIN_WIFI: setup_open(SETUP_WIFI_LIST); break;
  case ADMIN_SERVER: setup_open(SETUP_SERVER); break;
  case ADMIN_RESTART:
    Serial.println("yonetim: yeniden baslatma isteniyor");
    s_restartPending = true;
    s_restartAt = millis() + RESTART_DELAY_MS;
    break;
  case ADMIN_UNPAIR:
    session_unpair_user();
    setup_open(SETUP_PAIR);
    break;
  case ADMIN_FACTORY_RESET:
    Serial.println("yonetim: cihaz sifirlama isteniyor");
    s_resetStage = 1;
    s_resetStart = millis();
    break;
  case ADMIN_CLOSE: break;
  }
}

static int get_brightness() { return g_set.brightness < 10 ? 10 : g_set.brightness; }

static void set_brightness(int pct)
{
  pct = pct < 10 ? 10 : (pct > 100 ? 100 : pct);
  g_set.brightness = (uint8_t)pct;
  board_set_brightness(g_set.brightness);
  mark_dirty();
}

static int get_volume() { return g_set.volume; }

static void set_volume(int pct)
{
  pct = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
  g_set.volume = (uint8_t)pct;
  tone_set_volume(g_set.volume);
  mark_dirty();
}

static void info(AdminInfo &out)
{
  NetStatus ns = net_status();
  snprintf(out.deviceName, sizeof(out.deviceName), "%s", g_set.displayName[0] ? g_set.displayName : g_set.deviceName);
  snprintf(out.fw, sizeof(out.fw), "%s", FW_VERSION);
  snprintf(out.ip, sizeof(out.ip), "%s", ns.wifiUp ? ns.ip : "");
  snprintf(out.ssid, sizeof(out.ssid), "%s", g_set.ssid);
  out.rssi = ns.wifiUp ? ns.rssi : 0;
  out.wifiUp = ns.wifiUp;
  out.wifiReason = ns.wifiReason;
  out.wifiCode = ns.wifiCode;
  out.serverUp = session_link_ready();
  out.pending = queue_unacked();
  snprintf(out.server, sizeof(out.server), "%s", g_set.server);
}

static const AdminHooks s_hooks = {
    on_hold_complete, pin_required, pin_length, pin_check, lock_left, action,
    get_brightness, set_brightness, get_volume, set_volume, info,
};

// ---- public ----------------------------------------------------------------------------------------------

void admin_glue_begin() { admin_begin(s_hooks); }

static void factory_reset_tick(uint32_t now)
{
  if (s_resetStage == 1)
  {
    if (!session_idle() && (int32_t)(now - s_resetStart) < RESTART_IDLE_MAX_MS) return;
    net_ws_stop();
    s_resetAt = now + RESET_WS_CLOSE_MS;
    s_resetStage = 2;
    return;
  }
  if ((int32_t)(now - s_resetAt) < 0) return;
  s_resetStage = 0;
  s_dirty = false;
  s_restartPending = false;
  bool cfgOk = settings_clear_all();
  bool qOk = queue_erase_all();
  Serial.printf("yonetim: sifirlandi (ayarlar=%d kuyruk=%d), yeniden baslatiliyor\n", cfgOk, qOk);
  Serial.flush();
  ESP.restart();
}

void admin_glue_tick()
{
  admin_tick();
  uint32_t now = millis();
  if (s_resetStage)
  {
    factory_reset_tick(now);
    return;
  }
  if (s_dirty && (int32_t)(now - s_persistAt) >= 0) persist_now();
  if (s_restartPending && (int32_t)(now - s_restartAt) >= 0 &&
      (session_idle() || (int32_t)(now - s_restartAt) >= RESTART_IDLE_MAX_MS))
  {
    persist_now();
    Serial.println("yonetim: yeniden baslatiliyor");
    Serial.flush();
    ESP.restart();
  }
}
