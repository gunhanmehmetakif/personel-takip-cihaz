#include "evlog.h"
#include <Preferences.h>
#include "timekeeper.h"

struct PendingEvent { uint8_t code; int32_t a, b; };
static EvRecord s_ring[64];
static size_t s_head, s_count;
static uint32_t s_next = 1, s_acked, s_dirtyAt;
static uint16_t s_boot;
static bool s_dirty;
static QueueHandle_t s_posts;

static void persist()
{
  Preferences prefs;
  if (!prefs.begin("evlog", false)) return;
  bool ok = prefs.putBytes("ring", s_ring, sizeof(s_ring)) == sizeof(s_ring);
  ok = prefs.putUInt("next", s_next) == sizeof(uint32_t) && ok;
  ok = prefs.putUInt("acked", s_acked) == sizeof(uint32_t) && ok;
  prefs.end();
  if (ok) s_dirty = false;
  else s_dirtyAt = millis(); // retry after the usual delay, not on every tick
}

void evlog_begin(uint32_t bootId)
{
  s_boot = (uint16_t)bootId;
  s_posts = xQueueCreate(16, sizeof(PendingEvent));
  Preferences prefs;
  if (!prefs.begin("evlog", true)) return;
  s_next = prefs.getUInt("next", 1);
  if (!s_next) s_next = 1;
  s_acked = prefs.getUInt("acked", 0);
  if (prefs.getBytesLength("ring") == sizeof(s_ring) &&
      prefs.getBytes("ring", s_ring, sizeof(s_ring)) == sizeof(s_ring))
  {
    uint32_t newest = 0;
    for (const EvRecord &r : s_ring) if (r.id > newest) newest = r.id;
    if (newest >= s_next) s_next = newest + 1;
    uint32_t oldest = UINT32_MAX;
    for (size_t i = 0; i < 64; i++)
      if (s_ring[i].id && s_ring[i].id < s_next && s_ring[i].id >= s_next - (s_next > 64 ? 64 : s_next))
      {
        s_count++;
        if (s_ring[i].id < oldest) { oldest = s_ring[i].id; s_head = i; }
      }
  }
  prefs.end();
}

void evlog_add(uint8_t code, int32_t a, int32_t b)
{
  size_t pos = (s_head + s_count) % 64;
  if (s_count == 64) { pos = s_head; s_head = (s_head + 1) % 64; }
  else s_count++;
  s_ring[pos] = {s_next++, time_unix(), millis(), s_boot, code, 0, a, b};
  if (!s_dirty) s_dirtyAt = millis();
  s_dirty = true;
  if (code == EV_BOOT || code == EV_QUEUE_WIPED) persist();
}

void evlog_post(uint8_t code, int32_t a, int32_t b)
{
  PendingEvent ev{code, a, b};
  if (s_posts) xQueueSend(s_posts, &ev, 0);
}

void evlog_tick(uint32_t nowMs)
{
  PendingEvent ev;
  while (s_posts && xQueueReceive(s_posts, &ev, 0) == pdTRUE) evlog_add(ev.code, ev.a, ev.b);
  if (s_dirty && nowMs - s_dirtyAt >= 3000) persist();
}

size_t evlog_unsent(EvRecord *out, size_t max)
{
  size_t n = 0;
  for (size_t i = 0; i < s_count && n < max; i++)
  {
    const EvRecord &r = s_ring[(s_head + i) % 64];
    if (r.id > s_acked) out[n++] = r;
  }
  return n;
}

size_t evlog_recent(EvRecord *out, size_t max)
{
  if (!out) return 0;
  size_t n = max < s_count ? max : s_count;
  for (size_t i = 0; i < n; i++) out[i] = s_ring[(s_head + s_count - 1 - i) % 64];
  return n;
}

void evlog_ack(uint32_t upTo)
{
  if (upTo <= s_acked || upTo >= s_next) return;
  s_acked = upTo;
  if (!s_dirty) s_dirtyAt = millis();
  s_dirty = true;
}

size_t evlog_count() { return s_count; }

const char *evlog_code_name(uint8_t code)
{
  static const char *names[] = {"boot", "nfcLost", "nfcBack", "wifiDown", "wifiUp",
                                "wsDown", "wsUp", "timeSet", "queueFull", "queueWiped",
                                "rosterError", "enrollTimeout", "lowHeap",
                                "queueGap", "queueBadSlot", "queueRebuilt"};
  return code < sizeof(names) / sizeof(names[0]) ? names[code] : "unknown";
}

void evlog_print()
{
  Serial.printf("olay: kayit=%u gonderilen=%u sonraki=%u\n", (unsigned)s_count,
                (unsigned)s_acked, (unsigned)s_next);
  for (size_t i = 0; i < s_count; i++)
  {
    const EvRecord &r = s_ring[(s_head + i) % 64];
    Serial.printf("olay: id=%u boot=%u saat=%u up=%u kod=%s a=%ld b=%ld\n",
                  (unsigned)r.id, (unsigned)r.boot, (unsigned)r.unixTime,
                  (unsigned)r.upMs, evlog_code_name(r.code), (long)r.a, (long)r.b);
  }
}
