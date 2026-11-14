#include "attendance.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "timekeeper.h"
#include "queue.h"

namespace
{
const char *NS = "att";
const char *KEY = "st";
const uint32_t MAGIC = 0x41545431; // "ATT1"
const uint16_t VERSION = 1;
const uint32_t DUP_SEC = 60;

struct Entry
{
  char id[32];
  uint32_t lastAt;   // unix, 0 = none
  uint16_t count;
  uint16_t pending;
  uint8_t shown;     // birthday celebration shown today
  uint8_t pad[3];
};

struct Blob
{
  uint32_t magic;
  uint16_t version;
  uint16_t n;
  uint16_t scans;
  uint16_t pad;
  char date[12];     // "YYYY-MM-DD" or empty when unknown
  Entry e[ROSTER_MAX];
};

Blob g;

void persist()
{
  Preferences p;
  if (!p.begin(NS, false)) return;
  p.putBytes(KEY, &g, sizeof(g));
  p.end();
}

void reset_state()
{
  memset(&g, 0, sizeof(g));
  g.magic = MAGIC;
  g.version = VERSION;
}

bool date_of(uint32_t unixSecs, char *out, struct tm *tmOut = nullptr)
{
  struct tm t;
  if (!unixSecs || !time_local(unixSecs, t)) return false;
  snprintf(out, 12, "%04d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  if (tmOut) *tmOut = t;
  return true;
}

// Rolls the day when the clock is known. Returns true when the state was reset.
bool ensure_day(uint32_t nowUnix)
{
  char d[12];
  if (!date_of(nowUnix, d)) return false;
  if (strcmp(d, g.date) == 0) return false;
  bool hadData = g.date[0] != 0;
  reset_state();
  strlcpy(g.date, d, sizeof(g.date));
  persist();
  if (hadData) Serial.printf("[att] yeni gun %s, sayim sifirlandi\n", d);
  return true;
}

Entry *find(const char *id)
{
  for (uint16_t i = 0; i < g.n; i++)
    if (strcmp(g.e[i].id, id) == 0) return &g.e[i];
  return nullptr;
}

Entry *get_or_create(const char *id)
{
  Entry *e = find(id);
  if (e) return e;
  if (g.n < ROSTER_MAX) e = &g.e[g.n++];
  else
  {
    // reuse an idle slot; prefer one without the birthday flag
    for (int pass = 0; pass < 2 && !e; pass++)
      for (uint16_t i = 0; i < g.n; i++)
        if (g.e[i].count == 0 && g.e[i].pending == 0 && (pass == 1 || !g.e[i].shown)) { e = &g.e[i]; break; }
  }
  if (!e)
  {
    Serial.println("[att] sayim tablosu dolu");
    return nullptr;
  }
  memset(e, 0, sizeof(*e));
  strlcpy(e->id, id, sizeof(e->id));
  return e;
}

// Applies a {date,count,lastAt} object; ignored unless date is today. True when it changed the entry.
bool apply_today(Entry &e, const cJSON *today)
{
  if (!cJSON_IsObject(today)) return false;
  const cJSON *dt = cJSON_GetObjectItem(today, "date");
  const cJSON *ct = cJSON_GetObjectItem(today, "count");
  if (!cJSON_IsString(dt) || !dt->valuestring || strcmp(dt->valuestring, g.date) != 0) return false;
  if (!cJSON_IsNumber(ct)) return false;
  const cJSON *la = cJSON_GetObjectItem(today, "lastAt");
  uint32_t last = cJSON_IsString(la) && la->valuestring ? iso_to_unix(la->valuestring) : 0;
  int c = (int)ct->valuedouble;
  if (c < 0) c = 0;
  if (c > 65535) c = 65535;
  if (e.count == (uint16_t)c && e.lastAt == last) return false;
  e.count = (uint16_t)c;
  e.lastAt = last;
  return true;
}
} // namespace

void att_begin()
{
  reset_state();
  Preferences p;
  if (p.begin(NS, true))
  {
    if (p.isKey(KEY) && p.getBytesLength(KEY) == sizeof(Blob))
    {
      static Blob tmp;
      p.getBytes(KEY, &tmp, sizeof(tmp));
      if (tmp.magic == MAGIC && tmp.version == VERSION && tmp.n <= ROSTER_MAX)
      {
        tmp.date[sizeof(tmp.date) - 1] = 0;
        for (uint16_t i = 0; i < tmp.n; i++) tmp.e[i].id[sizeof(tmp.e[i].id) - 1] = 0;
        g = tmp;
      }
    }
    p.end();
  }
  Serial.printf("[att] yuklendi: gun=%s kisi=%u okutma=%u\n", g.date[0] ? g.date : "?", g.n, g.scans);
}

void att_clear()
{
  reset_state();
  Preferences p;
  if (p.begin(NS, false))
  {
    p.remove(KEY);
    p.end();
  }
}

AttView att_decide(const RosterPerson &p, uint32_t nowUnix)
{
  AttView v = {false, true, false};
  ensure_day(nowUnix);
  const Entry *e = find(p.id);
  uint16_t count = e ? e->count : 0;
  if (e && e->lastAt != 0 && nowUnix >= e->lastAt && nowUnix - e->lastAt < DUP_SEC)
  {
    v.duplicate = true;
    v.in = (count & 1) != 0; // direction of the last movement
    return v;
  }
  v.in = (count & 1) == 0;
  if (v.in && !(e && e->shown))
  {
    struct tm t;
    if (nowUnix && time_local(nowUnix, t) && roster_birthday_today(p, t)) v.birthday = true;
  }
  return v;
}

void att_commit(const RosterPerson &p, uint32_t nowUnix, const AttView &v)
{
  ensure_day(nowUnix);
  Entry *e = get_or_create(p.id);
  if (e)
  {
    if (e->count < 65535) e->count++;
    e->lastAt = nowUnix;
    if (e->pending < 65535) e->pending++;
    if (v.birthday) e->shown = 1;
  }
  if (g.scans < 65535) g.scans++;
  persist();
}

void att_note_other_scan(uint32_t nowUnix)
{
  ensure_day(nowUnix);
  if (g.scans < 65535) g.scans++;
  persist();
}

void att_on_scan_result(const char *uidHex, uint8_t flags, uint32_t recordUnix, const char *staffId, const cJSON *today)
{
  bool changed = false;
  char rd[12];
  bool fromToday = date_of(recordUnix, rd) && strcmp(rd, g.date) == 0;
  if ((flags & ATT_DIR_MASK) && fromToday && uidHex && uidHex[0])
  {
    const RosterPerson *rp = roster_by_uid(uidHex);
    Entry *re = rp ? find(rp->id) : nullptr;
    if (re && re->pending > 0)
    {
      re->pending--;
      changed = true;
    }
  }
  if (staffId && staffId[0])
  {
    Entry *e = find(staffId);
    if (!e && cJSON_IsObject(today))
    {
      e = get_or_create(staffId);
      if (e) changed = true;
    }
    if (e && e->pending == 0 && apply_today(*e, today)) changed = true;
  }
  if (changed) persist();
}

namespace
{
struct RebuildCtx
{
  uint16_t counted;
  uint16_t seen;
};

void rebuild_visit(const QueueRecord &r, void *ctx)
{
  RebuildCtx *c = (RebuildCtx *)ctx;
  if (!(r.flags & ATT_DIR_MASK) || !r.unixTime) return;
  char rd[12];
  if (!date_of(r.unixTime, rd) || strcmp(rd, g.date) != 0) return;
  c->seen++;
  char uid[2 * QUEUE_UID_MAX + 1];
  uint8_t n = r.uidLen < QUEUE_UID_MAX ? r.uidLen : QUEUE_UID_MAX;
  for (uint8_t i = 0; i < n; i++) snprintf(uid + i * 2, 3, "%02X", r.uid[i]);
  uid[n * 2] = 0;
  const RosterPerson *p = roster_by_uid(uid);
  if (!p) return;
  Entry *e = get_or_create(p->id);
  if (!e) return;
  if (e->pending < 65535) e->pending++;
  c->counted++;
}
} // namespace

void att_rebuild_pending(uint32_t nowUnix)
{
  ensure_day(nowUnix);
  if (!g.date[0]) return;
  uint16_t before[ROSTER_MAX];
  for (uint16_t i = 0; i < g.n; i++)
  {
    before[i] = g.e[i].pending;
    g.e[i].pending = 0;
  }
  uint16_t oldN = g.n;
  RebuildCtx c = {0, 0};
  queue_for_each_unacked(rebuild_visit, &c);
  bool changed = g.n != oldN;
  for (uint16_t i = 0; i < oldN && !changed; i++)
    if (before[i] != g.e[i].pending) changed = true;
  if (changed) persist();
  Serial.printf("[att] bekleyen sayim kuyruktan kuruldu: kayit=%u sayilan=%u degisti=%s\n", c.seen, c.counted,
                changed ? "evet" : "hayir");
}

bool att_on_checkin(const char *staffId, bool in, uint32_t atUnix, const cJSON *today)
{
  if (!staffId || !staffId[0]) return false;
  ensure_day(time_unix());
  char ad[12];
  if (atUnix && g.date[0] && date_of(atUnix, ad) && strcmp(ad, g.date) < 0)
  {
    Serial.println("[att] dunun tarihli checkin, sayima dokunulmadi");
    return false;
  }
  ensure_day(atUnix ? atUnix : time_unix());
  Entry *e = get_or_create(staffId);
  if (!e) return false;
  if (e->pending == 0 && apply_today(*e, today)) {}
  else if (e->pending != 0 || !cJSON_IsObject(today))
  {
    if (e->count < 65535) e->count++;
    e->lastAt = atUnix;
  }
  bool celebrate = false;
  if (in && !e->shown)
  {
    const RosterPerson *p = roster_by_id(staffId);
    struct tm t;
    if (p && atUnix && time_local(atUnix, t) && roster_birthday_today(*p, t))
    {
      e->shown = 1;
      celebrate = true;
    }
  }
  persist();
  return celebrate;
}

void att_on_day_state(const cJSON *d)
{
  if (!cJSON_IsObject(d)) return;
  const cJSON *dt = cJSON_GetObjectItem(d, "date");
  const cJSON *staff = cJSON_GetObjectItem(d, "staff");
  if (!cJSON_IsString(dt) || !dt->valuestring || !cJSON_IsArray(staff)) return;
  ensure_day(time_unix());
  if (strcmp(dt->valuestring, g.date) != 0) return;

  bool listed[ROSTER_MAX] = {};
  cJSON *it;
  cJSON_ArrayForEach(it, staff)
  {
    const cJSON *id = cJSON_GetObjectItem(it, "id");
    if (!cJSON_IsString(id) || !id->valuestring) continue;
    Entry *e = find(id->valuestring);
    if (!e)
    {
      const cJSON *ct = cJSON_GetObjectItem(it, "count");
      if (!cJSON_IsNumber(ct) || ct->valuedouble <= 0) continue;
      e = get_or_create(id->valuestring);
      if (!e) continue;
    }
    listed[e - g.e] = true;
    if (e->pending != 0) continue;
    cJSON *obj = cJSON_CreateObject(); // reuse apply_today's parsing
    if (!obj) continue;
    cJSON_AddStringToObject(obj, "date", g.date);
    cJSON_AddItemToObject(obj, "count", cJSON_Duplicate(cJSON_GetObjectItem(it, "count"), 0));
    cJSON_AddItemToObject(obj, "lastAt", cJSON_Duplicate(cJSON_GetObjectItem(it, "lastAt"), 0));
    apply_today(*e, obj);
    cJSON_Delete(obj);
  }
  for (uint16_t i = 0; i < g.n; i++)
    if (!listed[i] && g.e[i].pending == 0)
    {
      g.e[i].count = 0;
      g.e[i].lastAt = 0;
    }
  persist();
  Serial.printf("[att] dayState uygulandi: %u kisi\n", (unsigned)cJSON_GetArraySize(staff));
}

void att_tick(uint32_t nowUnix)
{
  if (!nowUnix) return;
  ensure_day(nowUnix);
}

uint16_t att_today_scans() { return g.scans; }

void att_print()
{
  Serial.printf("[att] gun=%s kisi=%u okutma=%u\n", g.date[0] ? g.date : "?", g.n, g.scans);
  for (uint16_t i = 0; i < g.n; i++)
  {
    const Entry &e = g.e[i];
    Serial.printf("  %s sayim=%u son=%lu bekleyen=%u kutlama=%u\n", e.id, e.count, (unsigned long)e.lastAt, e.pending,
                  e.shown);
  }
}
