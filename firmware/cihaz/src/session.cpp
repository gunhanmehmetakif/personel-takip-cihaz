#include "session.h"
#include <Arduino.h>
#include <cJSON.h>
#include <esp_mac.h>
#include "board.h"
#include "queue.h"
#include "roster.h"
#include "settings.h"
#include "timekeeper.h"
#include "tone.h"
#include "ui.h"
#include "ui_setup.h"
#include "ui_text.h"
#include "url.h"
#include "version.h"

#define LIVE_WAIT_MS 3000     // contract 2.6: no scanResult in 3 s -> "Kaydedildi"
#define RESEND_MS 5000        // drain: no scanResult in 5 s -> send the same record again
#define REPORT_MS 60000
#define IDLE_AFTER_CARD_MS 2000
#define ENROLL_WINDOW_S 60

static uint32_t s_bootId;
static bool s_queueOk;
static bool s_nfcOk;
static bool s_wsUp, s_welcomed;
static bool s_revoked;      // 401: token revoked, waiting for a new pairing
static bool s_pairing;      // POST /pair in flight
static uint32_t s_lastCardMs;
static bool s_cardPresent;
static uint32_t s_nextReport;
static uint32_t s_rebootAt, s_unpairAt;
static uint32_t s_identUntil, s_nextBeep;
static bool s_protoBlocked;  // server closed with 4426 and no welcome since
static bool s_maintenance;   // queue maintenance screen is up (it owns SCR_INFO)
static bool s_rosterIssue;
static int s_lastBelowMin = -1;

struct Inflight
{
  bool active;
  bool live; // a card is waiting on this answer
  uint32_t boot, seq;
  uint32_t sentMs;
};
static Inflight s_in;

struct Enroll
{
  bool active;
  char sessionId[32];
  char staff[64];
  uint32_t expiresUnix;
  uint32_t startMs;
};
static Enroll s_enr;

// ---- small helpers -------------------------------------------------------------------

static void jesc(char *dst, size_t cap, const char *src)
{
  size_t o = 0;
  for (; *src && o + 8 < cap; src++)
  {
    unsigned char c = (unsigned char)*src;
    if (c == '"' || c == '\\')
    {
      dst[o++] = '\\';
      dst[o++] = (char)c;
    }
    else if (c < 0x20) o += snprintf(dst + o, cap - o, "\\u%04x", c);
    else dst[o++] = (char)c;
  }
  dst[o] = 0;
}

static const char *jstr(const cJSON *obj, const char *key)
{
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  return cJSON_IsString(v) && v->valuestring ? v->valuestring : nullptr;
}

static bool jint(const cJSON *obj, const char *key, int &out)
{
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  if (!cJSON_IsNumber(v)) return false;
  out = v->valueint;
  return true;
}

static void hhmm(uint32_t unixSecs, char *out, size_t cap)
{
  struct tm tm;
  if (!unixSecs) unixSecs = time_unix();
  if (time_local(unixSecs, tm)) snprintf(out, cap, "%02d:%02d", tm.tm_hour, tm.tm_min);
  else out[0] = 0;
}

static void send_json(const char *type, const char *text, const char *summary)
{
  if (net_send(text)) Serial.printf("ws >> %s %s\n", type, summary);
  else Serial.printf("ws >> %s atildi (kuyruk dolu)\n", type);
}

static void scan_id(char *out, size_t cap, uint32_t boot, uint32_t seq) { snprintf(out, cap, "%u-%06u", (unsigned)boot, (unsigned)seq); }

static void show(ResultKind kind, const char *name = "", const char *time = "", bool birthday = false)
{
  ResultView v;
  memset(&v, 0, sizeof(v));
  v.kind = kind;
  v.birthday = birthday;
  snprintf(v.name, sizeof(v.name), "%s", name);
  snprintf(v.time, sizeof(v.time), "%s", time);
  ui_show_result(v, (uint32_t)g_set.resultScreenSec * 1000u);
}

static void apply_settings()
{
  tone_set_volume(g_set.volume);
  board_set_brightness(g_set.brightness);
  ui_set_device_name(g_set.displayName[0] ? g_set.displayName : g_set.deviceName);
}

static void device_mac(char *out, size_t cap)
{
  uint8_t m[6] = {0};
  esp_read_mac(m, ESP_MAC_WIFI_STA);
  snprintf(out, cap, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

// ---- firmware version flags (contract 2.5) ------------------------------------------------

// "x.y.z" (three numeric parts, nothing else) -> out[3]; false on anything else.
static bool semver_parse(const char *s, uint32_t out[3])
{
  if (!s) return false;
  for (int i = 0; i < 3; i++)
  {
    if (*s < '0' || *s > '9') return false;
    uint32_t v = 0;
    for (; *s >= '0' && *s <= '9'; s++)
    {
      v = v * 10 + (uint32_t)(*s - '0');
      if (v > 99999) return false;
    }
    out[i] = v;
    if (i < 2)
    {
      if (*s != '.') return false;
      s++;
    }
  }
  return *s == 0;
}

// <0, 0, >0 like strcmp; false when either side is not a version.
static bool semver_cmp(const char *a, const char *b, int &out)
{
  uint32_t x[3], y[3];
  if (!semver_parse(a, x) || !semver_parse(b, y)) return false;
  out = 0;
  for (int i = 0; i < 3 && out == 0; i++) out = x[i] < y[i] ? -1 : (x[i] > y[i] ? 1 : 0);
  return true;
}

// Applies "update required" / "update available" from the stored min / latest and the 4426 close.
// The required screen is re-asserted while it applies: the maintenance screen shares SCR_INFO and may have closed it.
static void refresh_fw_flags()
{
  static int lastAvail = -1;
  int c = 0;
  bool belowMin = s_protoBlocked || (g_set.fwMin[0] && semver_cmp(FW_VERSION, g_set.fwMin, c) && c < 0);
  bool avail = !belowMin && g_set.fwLatest[0] && semver_cmp(FW_VERSION, g_set.fwLatest, c) && c < 0;
  if (belowMin)
  {
    if (!s_maintenance) ui_show_update_required(FW_VERSION);
  }
  else if (s_lastBelowMin != 0) ui_hide_update_required();
  if (s_lastBelowMin != (int)belowMin) Serial.printf("surum: guncelleme gerekli=%s\n", belowMin ? "evet" : "hayir");
  s_lastBelowMin = belowMin;
  if (lastAvail != (int)avail)
  {
    lastAvail = avail;
    ui_set_update_available(avail);
    Serial.printf("surum: guncelleme var=%s (en yeni=%s en az=%s)\n", avail ? "evet" : "hayir",
                  g_set.fwLatest[0] ? g_set.fwLatest : "?", g_set.fwMin[0] ? g_set.fwMin : "?");
  }
}

// ---- state (contract 2.5) --------------------------------------------------------------

static void enroll_cancel_pressed()
{
  if (!s_enr.active) return;
  char sid[64], text[160];
  jesc(sid, sizeof(sid), s_enr.sessionId);
  snprintf(text, sizeof(text), "{\"t\":\"enrollCancel\",\"d\":{\"sessionId\":\"%s\"}}", sid);
  send_json("enrollCancel", text, s_enr.sessionId);
  // The server answers with mode "normal"; hide now so the button feels instant.
  s_enr.active = false;
  ui_enroll_hide();
}

static void enroll_clear()
{
  s_enr.active = false;
  ui_enroll_hide();
}

static void apply_state(const cJSON *st)
{
  int version;
  if (!jint(st, "version", version) || version < 0) return;
  uint32_t ver = (uint32_t)version;
  if (g_set.stateVersion && ver < g_set.stateVersion)
  {
    Serial.printf("state: eski surum %u yoksayildi (elde %u)\n", (unsigned)ver, (unsigned)g_set.stateVersion);
    return;
  }
  bool newer = ver > g_set.stateVersion || g_set.stateVersion == 0;

  if (newer)
  {
    const cJSON *cfg = cJSON_GetObjectItemCaseSensitive(st, "config");
    if (cJSON_IsObject(cfg))
    {
      int v;
      const char *s;
      if ((s = jstr(cfg, "displayName")) && s[0]) snprintf(g_set.displayName, sizeof(g_set.displayName), "%s", s);
      if (jint(cfg, "brightness", v) && v >= 0 && v <= 100) g_set.brightness = (uint8_t)v;
      if (jint(cfg, "volume", v) && v >= 0 && v <= 100) g_set.volume = (uint8_t)v;
      if (jint(cfg, "resultScreenSec", v) && v >= 1 && v <= 10) g_set.resultScreenSec = (uint8_t)v;
      const cJSON *qr = cJSON_GetObjectItemCaseSensitive(cfg, "qr");
      if (cJSON_IsObject(qr))
      {
        const cJSON *en = cJSON_GetObjectItemCaseSensitive(qr, "enabled");
        if (cJSON_IsBool(en)) g_set.qrEnabled = cJSON_IsTrue(en);
        if (jint(qr, "periodSec", v) && v >= 5 && v <= 120) g_set.qrPeriodSec = (uint8_t)v;
      }
      const cJSON *pin = cJSON_GetObjectItemCaseSensitive(cfg, "adminPin");
      if (cJSON_IsObject(pin))
      {
        const char *salt = jstr(pin, "salt");
        const char *hash = jstr(pin, "hash");
        if (salt && hash)
        {
          snprintf(g_set.pinSalt, sizeof(g_set.pinSalt), "%s", salt);
          snprintf(g_set.pinHash, sizeof(g_set.pinHash), "%s", hash);
          g_set.pinLen = jint(pin, "length", v) && v >= 4 && v <= 6 ? (uint8_t)v : 4;
        }
      }
    }
    const cJSON *fw = cJSON_GetObjectItemCaseSensitive(st, "firmware");
    if (cJSON_IsObject(fw))
    {
      uint32_t tmp[3];
      const char *latest = jstr(fw, "latest");
      const char *min = jstr(fw, "min");
      if (latest && semver_parse(latest, tmp) && strlen(latest) < sizeof(g_set.fwLatest))
        snprintf(g_set.fwLatest, sizeof(g_set.fwLatest), "%s", latest);
      if (min && semver_parse(min, tmp) && strlen(min) < sizeof(g_set.fwMin))
        snprintf(g_set.fwMin, sizeof(g_set.fwMin), "%s", min);
    }
    g_set.stateVersion = ver;
    settings_save_state();
    apply_settings();
    refresh_fw_flags();
  }

  // mode / enroll are transient: never stored, applied for the current or a newer version.
  const char *mode = jstr(st, "mode");
  const cJSON *en = cJSON_GetObjectItemCaseSensitive(st, "enroll");
  if (mode && strcmp(mode, "enroll") == 0 && cJSON_IsObject(en))
  {
    const char *sid = jstr(en, "sessionId");
    const char *name = jstr(en, "staffName");
    const char *exp = jstr(en, "expiresAt");
    if (sid && name)
    {
      bool fresh = !s_enr.active || strcmp(s_enr.sessionId, sid) != 0;
      s_enr.active = true;
      snprintf(s_enr.sessionId, sizeof(s_enr.sessionId), "%s", sid);
      snprintf(s_enr.staff, sizeof(s_enr.staff), "%s", name);
      s_enr.expiresUnix = exp ? iso_to_unix(exp) : 0;
      if (fresh) s_enr.startMs = millis();
    }
  }
  else if (s_enr.active)
  {
    enroll_clear();
  }
  Serial.printf("state: surum=%u mod=%s%s%s ad=\"%s\" parlaklik=%u ses=%u sonucSn=%u%s\n", (unsigned)ver,
                mode ? mode : "?", s_enr.active ? " kisi=" : "", s_enr.active ? s_enr.staff : "", g_set.displayName,
                (unsigned)g_set.brightness, (unsigned)g_set.volume, (unsigned)g_set.resultScreenSec,
                newer ? " (uygulandi)" : " (ayni surum, yalniz mod)");
}

static int enroll_secs_left()
{
  int left = ENROLL_WINDOW_S - (int)((millis() - s_enr.startMs) / 1000);
  uint32_t now = time_unix();
  if (s_enr.expiresUnix && now)
  {
    int byClock = (int)s_enr.expiresUnix - (int)now;
    if (byClock >= 0 && byClock <= ENROLL_WINDOW_S + 5) left = byClock;
  }
  return left;
}

// ---- outgoing messages -----------------------------------------------------------------

static void send_hello()
{
  NetStatus ns = net_status();
  char dt[40], devTime[64];
  uint32_t now = time_unix();
  if (now)
  {
    time_iso_local(now, dt, sizeof(dt));
    snprintf(devTime, sizeof(devTime), "\"%s\"", dt);
  }
  else snprintf(devTime, sizeof(devTime), "null");
  char text[512];
  snprintf(text, sizeof(text),
           "{\"t\":\"hello\",\"d\":{\"model\":\"%s\",\"fw\":\"%s\",\"capabilities\":[\"nfc\",\"qr\",\"audio\",\"localRoster\"],"
           "\"deviceTime\":%s,\"timeSynced\":%s,\"bootId\":%u,\"queueLength\":%u,\"stateVersion\":%u,"
           "\"rssi\":%d,\"localIp\":\"%s\"}}",
           HW_MODEL, FW_VERSION, devTime, time_synced() ? "true" : "false", (unsigned)s_bootId,
           (unsigned)(s_queueOk ? queue_unacked() : 0), (unsigned)g_set.stateVersion, ns.rssi, ns.ip);
  char sum[96];
  snprintf(sum, sizeof(sum), "boot=%u kuyruk=%u surum=%u rssi=%d", (unsigned)s_bootId,
           (unsigned)(s_queueOk ? queue_unacked() : 0), (unsigned)g_set.stateVersion, ns.rssi);
  send_json("hello", text, sum);
}

static void send_report()
{
  NetStatus ns = net_status();
  char text[300];
  snprintf(text, sizeof(text),
           "{\"t\":\"report\",\"d\":{\"rssi\":%d,\"freeHeap\":%u,\"freePsram\":%u,\"queueLength\":%u,"
           "\"uptimeSec\":%u,\"nfcOk\":%s,\"fw\":\"%s\"}}",
           ns.rssi, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram(),
           (unsigned)(s_queueOk ? queue_unacked() : 0), (unsigned)(millis() / 1000), s_nfcOk ? "true" : "false",
           FW_VERSION);
  char sum[96];
  snprintf(sum, sizeof(sum), "rssi=%d heap=%u kuyruk=%u", ns.rssi, (unsigned)ESP.getFreeHeap(),
           (unsigned)(s_queueOk ? queue_unacked() : 0));
  send_json("report", text, sum);
}

static void send_ack(const char *commandId, bool ok)
{
  char id[64], text[160];
  jesc(id, sizeof(id), commandId);
  snprintf(text, sizeof(text), "{\"t\":\"ack\",\"d\":{\"commandId\":\"%s\",\"ok\":%s}}", id, ok ? "true" : "false");
  send_json("ack", text, commandId);
}

// Builds the scan message for a queue record. False when the record has no time yet (same boot, clock unknown).
static bool build_scan(const QueueRecord &r, bool queued, char *text, size_t cap, char *summary, size_t scap)
{
  char id[24], uid[24] = "";
  scan_id(id, sizeof(id), r.bootId, r.seq);
  for (uint8_t i = 0; i < r.uidLen && i < QUEUE_UID_MAX; i++) snprintf(uid + i * 2, 3, "%02X", r.uid[i]);

  uint32_t t = r.unixTime;
  bool unknown = false;
  if (!t)
  {
    uint32_t now = time_unix();
    if (r.bootId == s_bootId)
    {
      if (!now) return false; // contract 2.6: wait for a clock, then back-date by uptime
      uint32_t ageS = (millis() - r.uptimeMs) / 1000;
      t = now > ageS ? now - ageS : now;
    }
    else unknown = true; // clock was never acquired before that reboot
  }
  char at[40];
  if (unknown) snprintf(at, sizeof(at), "null");
  else
  {
    char iso[32];
    time_iso_local(t, iso, sizeof(iso));
    snprintf(at, sizeof(at), "\"%s\"", iso);
  }
  snprintf(text, cap,
           "{\"t\":\"scan\",\"d\":{\"scanId\":\"%s\",\"uid\":\"%s\",\"scannedAt\":%s,\"bootId\":%u,\"uptimeMs\":%u,"
           "\"queued\":%s%s}}",
           id, uid, at, (unsigned)r.bootId, (unsigned)r.uptimeMs, queued ? "true" : "false",
           unknown ? ",\"timeUnknown\":true" : "");
  snprintf(summary, scap, "%s uid=%s queued=%s%s", id, uid, queued ? "true" : "false", unknown ? " timeUnknown" : "");
  return true;
}

// ---- scan flow (PRD 6.4: write first, then send) -----------------------------------------

static bool link_ready() { return s_wsUp && s_welcomed; }

bool session_link_ready() { return link_ready(); }

void session_on_card(const NfcCard &card)
{
  s_lastCardMs = millis();
  s_cardPresent = true;
  if (setup_active()) return; // setup screen open: no scan, no result
  if (card.randomUid)
  {
    Serial.printf("kart: uid=%s rastgele UID, kuyruga yazilmadi\n", card.uidHex);
    show(RES_RANDOM);
    return;
  }
  if (!g_set.paired)
  {
    Serial.printf("kart: uid=%s cihaz eslesmemis, kuyruga yazilmadi\n", card.uidHex);
    show(RES_UNPAIRED);
    return;
  }
  if (!s_queueOk)
  {
    show(RES_QUEUE_ERROR);
    return;
  }

  QueueRecord r;
  memset(&r, 0, sizeof(r));
  static uint32_t seq;
  r.bootId = s_bootId;
  r.seq = ++seq;
  r.uptimeMs = card.atMs;
  r.uidLen = card.uidLen;
  memcpy(r.uid, card.uid, card.uidLen);
  r.unixTime = time_unix(); // UTC, 0 while no clock source is known

  uint32_t t0 = micros();
  QueueResult res = queue_append(r);
  uint32_t us = micros() - t0;
  if (res != Q_OK) seq--;
  Serial.printf("kart: uid=%s sira=%u-%06u zaman=%s ekleme=%u us sonuc=%d bekleyen=%u\n", card.uidHex,
                (unsigned)r.bootId, (unsigned)r.seq, r.unixTime ? "var" : "yok", (unsigned)us, (int)res,
                (unsigned)queue_unacked());
  if (res != Q_OK)
  {
    show(res == Q_FULL ? RES_QUEUE_FULL : RES_QUEUE_ERROR);
    return;
  }

  // Only a lone record may be answered live: acks are strictly oldest-first, so with a backlog
  // the drain has to deliver the older ones before this one.
  if (link_ready() && queue_unacked() == 1 && !s_in.active)
  {
    char text[320], sum[96];
    if (build_scan(r, false, text, sizeof(text), sum, sizeof(sum)))
    {
      s_in = {true, true, r.bootId, r.seq, millis()};
      send_json("scan", text, sum);
      return; // the result (or the 3 s timeout) decides what the screen shows
    }
  }
  show(RES_SAVED);
}

void session_on_card_removed() { s_cardPresent = false; }
void session_on_nfc_status(bool found) { s_nfcOk = found; }

static void on_scan_result(const cJSON *d)
{
  const char *sid = jstr(d, "scanId");
  const char *status = jstr(d, "status");
  if (!sid || !status) return;
  const char *staff = jstr(d, "staffName");
  const char *dir = jstr(d, "direction");
  Serial.printf("ws << scanResult %s %s%s%s%s%s\n", sid, status, staff ? " " : "", staff ? staff : "", dir ? " " : "",
                dir ? dir : "");

  // The head of the queue is the only record that may be acked.
  QueueRecord head;
  bool match = false;
  if (s_queueOk && queue_peek(head))
  {
    char hid[24];
    scan_id(hid, sizeof(hid), head.bootId, head.seq);
    match = strcmp(hid, sid) == 0;
  }
  if (!match)
  {
    Serial.println("scanResult: kuyrugun basindaki kayit degil, yoksayildi");
    return;
  }
  bool wasLive = s_in.active && s_in.live && s_in.boot == head.bootId && s_in.seq == head.seq;
  if (s_in.active && s_in.boot == head.bootId && s_in.seq == head.seq) s_in.active = false;
  int acked = queue_ack(1, nullptr);
  if (acked != 1) Serial.printf("kuyruk: ack hatasi (%d)\n", acked);
  if (!wasLive) return; // drained results are never shown

  if (strcmp(status, "recorded") == 0 || strcmp(status, "duplicate") == 0)
  {
    char tm[8];
    const char *ra = jstr(d, "recordedAt");
    hhmm(ra ? iso_to_unix(ra) : 0, tm, sizeof(tm));
    bool out = dir && strcmp(dir, "out") == 0;
    // Birthday greeting: display only, entries ("in") of a fresh "recorded" result, once per person per day.
    const char *sidStaff = jstr(d, "staffId");
    bool bday = dir && strcmp(dir, "in") == 0 && strcmp(status, "recorded") == 0 && sidStaff && roster_birthday_claim(sidStaff);
    show(out ? RES_OUT : RES_IN, staff ? staff : "", tm, bday);
    tone_play(out ? TONE_OUT : (bday ? TONE_BIRTHDAY : TONE_IN));
  }
  else if (strcmp(status, "unknownCard") == 0)
  {
    show(RES_UNKNOWN);
    tone_play(TONE_ERR);
  }
  else if (strcmp(status, "inactiveStaff") == 0)
  {
    show(RES_INACTIVE, staff ? staff : "");
    tone_play(TONE_ERR);
  }
  else if (strcmp(status, "enrolled") == 0)
  {
    show(RES_ENROLLED, staff ? staff : "");
  }
  else if (strcmp(status, "enrollConflict") == 0)
  {
    const char *other = jstr(d, "otherStaffName");
    show(RES_CONFLICT, other ? other : "");
    tone_play(TONE_ERR);
  }
  // "rejected" and anything newer: acked above, nothing on screen (contract 2.6)
}

static void drain_tick()
{
  if (!link_ready() || !s_queueOk || queue_unacked() == 0) return;
  uint32_t now = millis();
  if (s_in.active)
  {
    if (now - s_in.sentMs < RESEND_MS) return;
    Serial.println("kuyruk: scanResult gelmedi, ayni kayit yeniden gonderiliyor");
    s_in.active = false;
  }
  if (now - s_lastCardMs < 1000) return;
  QueueRecord r;
  if (!queue_peek(r)) return;
  char text[320], sum[96];
  if (!build_scan(r, true, text, sizeof(text), sum, sizeof(sum))) return; // no clock yet
  s_in = {true, false, r.bootId, r.seq, now};
  send_json("scan", text, sum);
}

// ---- incoming messages ------------------------------------------------------------------

static void on_command(const cJSON *d)
{
  const char *id = jstr(d, "commandId");
  const char *name = jstr(d, "name");
  if (!id || !name) return;
  Serial.printf("ws << command %s %s\n", id, name);
  if (strcmp(name, "reboot") == 0)
  {
    send_ack(id, true);
    s_rebootAt = millis() + 500; // let the ack leave first
  }
  else if (strcmp(name, "identify") == 0)
  {
    send_ack(id, true);
    ui_identify(true);
    s_identUntil = millis() + 4000;
    s_nextBeep = millis();
  }
  else if (strcmp(name, "unpair") == 0)
  {
    send_ack(id, true);
    s_unpairAt = millis() + 400;
  }
  else
  {
    send_ack(id, false); // otaUpdate (C5) and anything newer
  }
}

static void on_checkin(const cJSON *d)
{
  const char *name = jstr(d, "staffName");
  const char *dir = jstr(d, "direction");
  const char *at = jstr(d, "at");
  const char *src = jstr(d, "source");
  Serial.printf("ws << checkin %s %s %s\n", name ? name : "?", dir ? dir : "?", src ? src : "?");
  char tm[8];
  hhmm(at ? iso_to_unix(at) : 0, tm, sizeof(tm));
  bool out = dir && strcmp(dir, "out") == 0;
  const char *sidStaff = jstr(d, "staffId");
  bool bday = dir && strcmp(dir, "in") == 0 && sidStaff && roster_birthday_claim(sidStaff);
  show(out ? RES_OUT : RES_IN, name ? name : "", tm, bday);
  tone_play(out ? TONE_OUT : (bday ? TONE_BIRTHDAY : TONE_IN));
}

static void on_roster(const char *type, const cJSON *d)
{
  RosterResult result = !cJSON_IsObject(d) ? ROSTER_INVALID
                        : strcmp(type, "rosterSnapshot") == 0 ? roster_snapshot(d) : roster_delta(d);
  const cJSON *v = cJSON_IsObject(d) ? cJSON_GetObjectItemCaseSensitive(d, "version") : nullptr;
  char version[16];
  if (cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble <= 4294967295.0 &&
      v->valuedouble == (double)(uint32_t)v->valuedouble)
    snprintf(version, sizeof(version), "%u", (unsigned)(uint32_t)v->valuedouble);
  else snprintf(version, sizeof(version), "?");
  const char *outcome = result == ROSTER_OK ? "ok" : result == ROSTER_OLD ? "old"
                        : result == ROSTER_SYNC ? "sync" : result == ROSTER_INVALID ? "invalid" : "storeError";
  Serial.printf("ws << %s v%s %u kisi %s\n", type, version, (unsigned)roster_count(), outcome);
  if (result == ROSTER_OK) s_rosterIssue = false;
  else if (result == ROSTER_SYNC) send_json("rosterSync", "{\"t\":\"rosterSync\",\"d\":{}}", "");
  else if (result == ROSTER_INVALID || result == ROSTER_STORE_ERROR)
  {
    s_rosterIssue = true;
    const char *message = result == ROSTER_INVALID ? "Invalid roster data" : "Roster storage failed";
    char reply[128];
    snprintf(reply, sizeof(reply), "{\"t\":\"rosterError\",\"d\":{\"code\":\"invalidRoster\",\"message\":\"%s\"}}", message);
    send_json("rosterError", reply, outcome);
  }
}

static void on_text(const char *text)
{
  cJSON *root = cJSON_Parse(text);
  if (!root)
  {
    Serial.println("ws << (gecersiz JSON, yoksayildi)");
    return;
  }
  const char *t = jstr(root, "t");
  const cJSON *d = cJSON_GetObjectItemCaseSensitive(root, "d");
  if (!t) Serial.println("ws << (t alani yok)");
  else if (strcmp(t, "rosterSnapshot") == 0 || strcmp(t, "rosterDelta") == 0) on_roster(t, d);
  else if (!cJSON_IsObject(d)) Serial.printf("ws << %s (d yok)\n", t);
  else if (strcmp(t, "welcome") == 0)
  {
    const char *st = jstr(d, "serverTime");
    const char *name = jstr(d, "deviceName");
    Serial.printf("ws << welcome %s\n", name ? name : "");
    if (st) time_from_server(st);
    if (name && strcmp(name, g_set.deviceName) != 0)
    {
      snprintf(g_set.deviceName, sizeof(g_set.deviceName), "%s", name);
      settings_save_pairing();
    }
    const cJSON *state = cJSON_GetObjectItemCaseSensitive(d, "state");
    if (cJSON_IsObject(state)) apply_state(state);
    s_welcomed = true;
    s_protoBlocked = false; // a welcome proves the protocol is accepted
    refresh_fw_flags();
    s_nextReport = millis() + REPORT_MS;
    ui_set_device_name(g_set.displayName[0] ? g_set.displayName : g_set.deviceName);
  }
  else if (strcmp(t, "state") == 0)
  {
    apply_state(d);
  }
  else if (strcmp(t, "scanResult") == 0) on_scan_result(d);
  else if (strcmp(t, "checkin") == 0) on_checkin(d);
  else if (strcmp(t, "command") == 0) on_command(d);
  else if (strcmp(t, "rosterError") == 0)
  {
    s_rosterIssue = true;
    Serial.println("ws << rosterError");
  }
  else if (strcmp(t, "error") == 0)
  {
    const char *code = jstr(d, "code");
    const char *msg = jstr(d, "message");
    Serial.printf("ws << error %s %s\n", code ? code : "?", msg ? msg : "");
  }
  else Serial.printf("ws << %s (bilinmeyen tur, yoksayildi)\n", t);
  cJSON_Delete(root);
}

// ---- pairing ----------------------------------------------------------------------------

static bool valid_id(const char *s, size_t minLen, size_t maxLen, bool upperOnly)
{
  size_t n = strlen(s);
  if (n < minLen || n > maxLen) return false;
  for (size_t i = 0; i < n; i++)
  {
    char c = s[i];
    bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    if (!upperOnly) ok = ok || (c >= 'a' && c <= 'z') || c == '-' || c == '_';
    if (!ok) return false;
  }
  return true;
}

static PairOutcome pair_outcome(NetEvent &ev)
{
  s_pairing = false;
  if (ev.v != 200)
  {
    const char *why = ev.v == 400 ? "gecersiz istek"
                      : ev.v == 404 ? "kod gecersiz, suresi gecmis ya da kullanilmis"
                      : ev.v == 429 ? "cok fazla deneme, 10 dk sonra tekrar deneyin"
                      : ev.v == 503 ? "sunucu hizmet disi"
                                    : "baglanti hatasi";
    Serial.printf("pair: BASARISIZ (%d) %s%s%s\n", ev.v, why, ev.v <= 0 && ev.text ? ": " : "",
                  ev.v <= 0 && ev.text ? ev.text : "");
    // A 4xx is the server rejecting the code; everything else (transport, TLS, timeout, 5xx) is "unreachable".
    return (ev.v >= 400 && ev.v < 500) ? PAIR_CODE_INVALID : PAIR_UNREACHABLE;
  }
  cJSON *root = cJSON_Parse(ev.text ? ev.text : "");
  const char *devId = root ? jstr(root, "deviceId") : nullptr;
  const char *token = root ? jstr(root, "token") : nullptr;
  const char *qrSecret = root ? jstr(root, "qrSecret") : nullptr;
  const char *wsUrl = root ? jstr(root, "wsUrl") : nullptr;
  const char *qrBase = root ? jstr(root, "qrBaseUrl") : nullptr;
  const char *name = root ? jstr(root, "deviceName") : nullptr;
  const char *serverTime = root ? jstr(root, "serverTime") : nullptr;

  UrlParts wu, qu;
  bool ok = devId && token && qrSecret && wsUrl && qrBase && valid_id(devId, 4, 12, true) &&
            strlen(token) >= 20 && strlen(token) < sizeof(g_set.token) && strlen(qrSecret) < sizeof(g_set.qrSecret) &&
            strlen(wsUrl) < sizeof(g_set.wsUrl) && strlen(qrBase) < sizeof(g_set.qrBaseUrl) &&
            url_parse(wsUrl, wu) && wu.ws && url_policy_ok(wu) && url_parse(qrBase, qu) && !qu.ws && url_policy_ok(qu);
  if (!ok)
  {
    Serial.println("pair: BASARISIZ, sunucu yaniti gecersiz ya da adresler ilkeye uymuyor");
    cJSON_Delete(root);
    return PAIR_UNREACHABLE;
  }

  settings_clear_pairing();
  snprintf(g_set.deviceId, sizeof(g_set.deviceId), "%s", devId);
  snprintf(g_set.deviceName, sizeof(g_set.deviceName), "%s", name ? name : "");
  snprintf(g_set.token, sizeof(g_set.token), "%s", token);
  snprintf(g_set.qrSecret, sizeof(g_set.qrSecret), "%s", qrSecret);
  snprintf(g_set.wsUrl, sizeof(g_set.wsUrl), "%s", wsUrl);
  snprintf(g_set.qrBaseUrl, sizeof(g_set.qrBaseUrl), "%s", qrBase);
  settings_save_pairing();
  if (serverTime) time_from_server(serverTime);
  cJSON_Delete(root);

  s_revoked = false;
  Serial.printf("pair: TAMAM deviceId=%s ad=\"%s\" ws=%s\n", g_set.deviceId, g_set.deviceName, g_set.wsUrl);
  apply_settings();
  net_ws_start(g_set.wsUrl, g_set.token);
  return PAIR_OK;
}

static void on_pair_result(NetEvent &ev) { setup_on_pair_result(pair_outcome(ev)); }

PairStart session_pair_begin(const char *code)
{
  NetStatus ns = net_status();
  if (!g_set.server[0]) return PS_NO_SERVER;
  if (!ns.wifiUp) return PS_NO_WIFI;
  if (s_pairing) return PS_BUSY;
  char mac[20];
  device_mac(mac, sizeof(mac));
  if (!net_pair(g_set.server, code, mac, FW_VERSION)) return PS_QUEUE_FULL;
  s_pairing = true;
  return PS_STARTED;
}

#ifdef DEV_ALLOW_PLAINTEXT_LAN
void session_pair(const char *code)
{
  switch (session_pair_begin(code))
  {
  case PS_STARTED: Serial.println("pair: istek gonderildi"); break;
  case PS_NO_SERVER: Serial.println("pair: once 'server <url>' ayarlayin"); break;
  case PS_NO_WIFI: Serial.println("pair: WiFi bagli degil"); break;
  case PS_BUSY: Serial.println("pair: onceki istek suruyor"); break;
  case PS_QUEUE_FULL: Serial.println("pair: istek kuyrugu dolu"); break;
  }
}
#endif

static void unpair_local(const char *why)
{
  Serial.printf("eslesme: kaldiriliyor (%s)\n", why);
  net_ws_stop();
  settings_clear_pairing();
  s_wsUp = s_welcomed = false;
  s_in.active = false;
  enroll_clear();
  ui_identify(false);
}

void session_unpair_user()
{
  if (!g_set.paired) return;
  unpair_local("yonetim menusu");
  s_revoked = false;
}

#ifdef DEV_ALLOW_PLAINTEXT_LAN
void session_unpair()
{
  if (!g_set.paired) { Serial.println("unpair: zaten eslesmemis"); return; }
  unpair_local("seri komut");
  s_revoked = false;
}
#endif

// ---- events from the net task -----------------------------------------------------------

void session_on_net(NetEvent &ev)
{
  switch (ev.type)
  {
  case NE_WS_UP:
    s_wsUp = true;
    s_welcomed = false;
    Serial.println("ws: baglandi");
    send_hello();
    break;
  case NE_WS_DOWN:
  {
    bool wasLive = s_in.active && s_in.live;
    s_wsUp = s_welcomed = false;
    s_in.active = false;
    if (s_enr.active) enroll_clear();
    if (wasLive) show(RES_SAVED);
    Serial.printf("ws: kopuk (neden=%d http=%u oturum=%u ms)\n", ev.v, (unsigned)ev.aux, (unsigned)ev.ms);
    if (ev.v == WD_UNAUTHORIZED)
    {
      s_revoked = true;
      unpair_local("token gecersiz (HTTP 401)");
    }
    else if (ev.v == WD_PROTOCOL)
    {
      Serial.println("ws: 4426 protokol surumu desteklenmiyor, 10 dk'da bir denenecek");
      s_protoBlocked = true;
      refresh_fw_flags();
    }
    else if (ev.v == WD_REPLACED) Serial.println("ws: 4409 baska baglanti acildi, 30 sn beklenecek");
    break;
  }
  case NE_WS_TEXT:
    if (ev.text) on_text(ev.text);
    break;
  case NE_PAIR:
    on_pair_result(ev);
    break;
  case NE_SCAN:
    setup_on_scan(ev.v);
    break;
  case NE_WIFI_TRY:
    setup_on_wifi_try(ev.v == 1);
    break;
  }
  free(ev.text);
  ev.text = nullptr;
}

// ---- periodic work -------------------------------------------------------------------------

static void update_screen()
{
  static uint32_t last;
  uint32_t now = millis();
  if (now - last < 250) return;
  last = now;

  NetStatus ns = net_status();
  int level = ns.wifiUp ? (ui_wifi_level(ns.rssi) ? ui_wifi_level(ns.rssi) : 1) : 0;
  ui_set_status(level, s_wsUp && s_welcomed, s_queueOk ? queue_unacked() : 0);

  struct tm tm;
  bool known = time_local(time_unix(), tm);
  ui_set_clock(known, tm);
  refresh_fw_flags();

  if (s_revoked) ui_set_notice(NOTICE_ERROR, T_NOTICE_REVOKED);
  else if (!g_set.ssid[0]) ui_set_notice(NOTICE_WARN, T_NOTICE_NO_WIFI);
  else if (!g_set.paired) ui_set_notice(NOTICE_WARN, s_pairing ? T_NOTICE_PAIRING : T_NOTICE_UNPAIRED);
  else if (s_rosterIssue) ui_set_notice(NOTICE_ERROR, T_NOTICE_ROSTER);
  else ui_set_notice(NOTICE_IDLE, T_NOTICE_IDLE);

  if (s_enr.active)
  {
    int left = enroll_secs_left();
    if (left < 0) enroll_clear();
    else ui_enroll_show(s_enr.staff, left);
  }
}

void session_tick()
{
  uint32_t now = millis();

  if (s_in.active && s_in.live && now - s_in.sentMs >= LIVE_WAIT_MS)
  {
    s_in.live = false; // a late answer still acks the record, it just is not shown any more
    Serial.println("kart: 3 sn icinde sonuc gelmedi, 'Kaydedildi'");
    show(RES_SAVED);
  }
  drain_tick();

  if (s_welcomed && now >= s_nextReport)
  {
    s_nextReport = now + REPORT_MS;
    send_report();
  }
  if (s_rebootAt && now >= s_rebootAt)
  {
    Serial.println("komut: yeniden baslatiliyor");
    Serial.flush();
    ESP.restart();
  }
  if (s_unpairAt && now >= s_unpairAt)
  {
    s_unpairAt = 0;
    unpair_local("sunucu komutu");
  }
  if (s_identUntil)
  {
    if ((int32_t)(now - s_identUntil) >= 0) s_identUntil = 0;
    else if ((int32_t)(now - s_nextBeep) >= 0)
    {
      tone_play(TONE_READ);
      s_nextBeep = now + 800;
    }
  }
  update_screen();
}

bool session_idle()
{
  return !s_cardPresent && millis() - s_lastCardMs > IDLE_AFTER_CARD_MS && !(s_in.active && s_in.live) &&
         !ui_result_active();
}

void session_begin(uint32_t bootId, bool queueOk)
{
  s_bootId = bootId;
  s_queueOk = queueOk;
  ui_set_enroll_cancel_cb(enroll_cancel_pressed);
  apply_settings();
  refresh_fw_flags(); // stored min / latest apply before any server answer
}

void session_set_maintenance(bool on)
{
  s_maintenance = on;
  if (!on) refresh_fw_flags();
}

void session_print_status()
{
  NetStatus ns = net_status();
  Serial.printf("durum: wifi=%s ip=%s rssi=%d sunucu=%s\n", ns.wifiUp ? "bagli" : "yok", ns.wifiUp ? ns.ip : "-",
                ns.rssi, g_set.server[0] ? g_set.server : "(yok)");
  Serial.printf("durum: eslesme=%s deviceId=%s ad=\"%s\" ws=%s%s durumSurumu=%u\n", g_set.paired ? "var" : "yok",
                g_set.deviceId[0] ? g_set.deviceId : "-", g_set.deviceName, s_wsUp ? (s_welcomed ? "hazir" : "bagli") : "yok",
                s_revoked ? " (eslesme gecersiz)" : "", (unsigned)g_set.stateVersion);
  char b[40] = "-";
  if (time_unix()) time_iso_local(time_unix(), b, sizeof(b));
  Serial.printf("durum: saat=%s kaynak=%s senkron=%s kuyruk=%u boot=%u nfc=%s heap=%u psram=%u fw=%s\n", b,
                time_source_name(), time_synced() ? "evet" : "hayir", (unsigned)(s_queueOk ? queue_unacked() : 0),
                (unsigned)s_bootId, s_nfcOk ? "ok" : "yok", (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getFreePsram(), FW_VERSION);
}
