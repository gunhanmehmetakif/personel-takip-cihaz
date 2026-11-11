#include "roster.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "esp_partition.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "settings.h"
#include "timekeeper.h"

// Storage: partition "roster" holds two 32 KB copies (A/B). Each copy: sector 0 = header (32 B), payload from +4096.
// Write order: erase the older copy, write payload, write header last (a copy without a valid header is ignored).
#define ROSTER_COPY_SIZE 0x8000u
#define ROSTER_PAYLOAD_OFF 0x1000u
#define ROSTER_JSON_MAX 16384u
#define ROSTER_MAGIC 0x52535452u // "RTSR"
#define ROSTER_PART_TIMEOUT_MS 20000u
#define ROSTER_PARTS_MAX 8

struct RosterHeader
{
  uint32_t magic;
  uint32_t seq;
  uint32_t len;
  uint32_t payloadCrc;
  uint32_t ctxHash; // crc of deviceId + server
  uint32_t syncedAt;
  uint32_t version;
  uint32_t headerCrc; // over the first 7 words
};
static_assert(sizeof(RosterHeader) == 32, "header size");

static RosterPerson s_people[ROSTER_MAX]; // applied list
static RosterPerson *s_stage;             // PSRAM: snapshot collection
static RosterPerson *s_work;              // PSRAM: delta working copy
static char *s_buf;                       // PSRAM: canonical JSON buffer
static uint8_t s_count;
static uint32_t s_version;
static uint32_t s_syncedAt;
static bool s_ready;

static const esp_partition_t *s_part;
static int s_cur = -1;     // slot holding the current list (or newest valid header), -1 none
static uint32_t s_seq;     // highest seq seen/written
static uint32_t s_len;     // payload length / crc of the applied list
static uint32_t s_crc;

static bool s_stActive;
static uint32_t s_stVersion;
static uint8_t s_stParts, s_stNext;
static uint8_t s_stCount;
static uint32_t s_stLastMs;

static const char *s_err = "";

static RosterResult fail(RosterResult r, const char *msg)
{
  s_err = msg;
  return r;
}

const char *roster_last_error() { return s_err; }

static void *psram_alloc(size_t n)
{
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = heap_caps_malloc(n, MALLOC_CAP_8BIT);
  return p;
}

static bool ensure_mem()
{
  if (!s_stage) s_stage = (RosterPerson *)psram_alloc(sizeof(RosterPerson) * ROSTER_MAX);
  if (!s_work) s_work = (RosterPerson *)psram_alloc(sizeof(RosterPerson) * ROSTER_MAX);
  if (!s_buf) s_buf = (char *)psram_alloc(ROSTER_JSON_MAX + 1);
  return s_stage && s_work && s_buf;
}

static bool ensure_part()
{
  if (!s_part) s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x41, "roster");
  return s_part != nullptr;
}

static uint32_t crc32(const void *p, size_t n) { return esp_rom_crc32_le(0, (const uint8_t *)p, n); }

static uint32_t context_hash()
{
  uint32_t c = esp_rom_crc32_le(0, (const uint8_t *)g_set.deviceId, strlen(g_set.deviceId) + 1);
  return esp_rom_crc32_le(c, (const uint8_t *)g_set.server, strlen(g_set.server));
}

static bool number(const cJSON *o, const char *key, uint32_t &v)
{
  const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, key);
  if (!cJSON_IsNumber(n) || n->valuedouble < 0 || n->valuedouble > 4294967295.0) return false;
  v = (uint32_t)n->valuedouble;
  return (double)v == n->valuedouble;
}

static bool uid_ok(const char *s)
{
  size_t n = strlen(s);
  if (n != 8 && n != 14 && n != 20) return false;
  if (n == 8 && s[0] == '0' && s[1] == '8') return false;
  for (size_t i = 0; i < n; i++)
    if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'A' && s[i] <= 'F'))) return false;
  return true;
}

// Strict "MM-DD"; February accepts 29.
static bool birthday_ok(const char *s)
{
  if (strlen(s) != 5 || s[2] != '-') return false;
  for (int i : {0, 1, 3, 4}) if (s[i] < '0' || s[i] > '9') return false;
  int m = (s[0] - '0') * 10 + (s[1] - '0');
  int d = (s[3] - '0') * 10 + (s[4] - '0');
  static const uint8_t days[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m >= 1 && m <= 12 && d >= 1 && d <= days[m - 1];
}

static bool person_read(const cJSON *j, RosterPerson &p)
{
  if (!cJSON_IsObject(j)) return false;
  const cJSON *id = cJSON_GetObjectItemCaseSensitive(j, "id");
  const cJSON *name = cJSON_GetObjectItemCaseSensitive(j, "name");
  const cJSON *active = cJSON_GetObjectItemCaseSensitive(j, "active");
  const cJSON *cards = cJSON_GetObjectItemCaseSensitive(j, "cards");
  if (!cJSON_IsString(id) || !id->valuestring || !*id->valuestring || strlen(id->valuestring) > 31 ||
      !cJSON_IsString(name) || !name->valuestring || !*name->valuestring || strlen(name->valuestring) > 63 ||
      !cJSON_IsBool(active) || !cJSON_IsArray(cards) || cJSON_GetArraySize(cards) > 4) return false;
  memset(&p, 0, sizeof(p));
  strcpy(p.id, id->valuestring);
  strcpy(p.name, name->valuestring);
  p.active = cJSON_IsTrue(active);
  int count = cJSON_GetArraySize(cards);
  for (int i = 0; i < count; i++)
  {
    const cJSON *card = cJSON_GetArrayItem(cards, i);
    if (!cJSON_IsString(card) || !card->valuestring || !uid_ok(card->valuestring)) return false;
    strcpy(p.cards[p.cardCount++], card->valuestring);
  }
  const cJSON *bd = cJSON_GetObjectItemCaseSensitive(j, "birthday");
  if (bd && !cJSON_IsNull(bd))
  {
    if (!cJSON_IsString(bd) || !bd->valuestring) return false;
    if (*bd->valuestring && !birthday_ok(bd->valuestring)) return false;
    if (*bd->valuestring) strcpy(p.birthday, bd->valuestring);
  }
  return true;
}

static bool unique(const RosterPerson *people, int count)
{
  for (int i = 0; i < count; i++)
    for (int j = 0; j <= i; j++)
    {
      if (j < i && strcmp(people[i].id, people[j].id) == 0) return false;
      for (int a = 0; a < people[i].cardCount; a++)
        for (int b = 0; b < people[j].cardCount; b++)
          if ((j < i || b < a) && strcmp(people[i].cards[a], people[j].cards[b]) == 0) return false;
    }
  return true;
}

// ---- canonical JSON {"version":N,"staff":[...]} into s_buf ----

struct Out
{
  char *p;
  size_t n;
  bool over;
};

static void put(Out &o, const char *s, size_t len)
{
  if (o.over || o.n + len > ROSTER_JSON_MAX) { o.over = true; return; }
  memcpy(o.p + o.n, s, len);
  o.n += len;
}
static void put(Out &o, const char *s) { put(o, s, strlen(s)); }

static void put_str(Out &o, const char *s)
{
  put(o, "\"", 1);
  for (; *s; s++)
  {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { char e[2] = {'\\', (char)c}; put(o, e, 2); }
    else if (c < 0x20) { char e[7]; snprintf(e, sizeof(e), "\\u%04x", c); put(o, e, 6); }
    else put(o, (const char *)&c, 1);
  }
  put(o, "\"", 1);
}

// Returns payload length or -1 when it exceeds the limit.
static int serialize(const RosterPerson *people, int count, uint32_t version)
{
  Out o = {s_buf, 0, false};
  char tmp[24];
  snprintf(tmp, sizeof(tmp), "%lu", (unsigned long)version);
  put(o, "{\"version\":");
  put(o, tmp);
  put(o, ",\"staff\":[");
  for (int i = 0; i < count; i++)
  {
    const RosterPerson &p = people[i];
    if (i) put(o, ",");
    put(o, "{\"id\":");
    put_str(o, p.id);
    put(o, ",\"name\":");
    put_str(o, p.name);
    put(o, p.active ? ",\"active\":true" : ",\"active\":false");
    if (p.birthday[0]) { put(o, ",\"birthday\":"); put_str(o, p.birthday); }
    put(o, ",\"cards\":[");
    for (int c = 0; c < p.cardCount; c++)
    {
      if (c) put(o, ",");
      put_str(o, p.cards[c]);
    }
    put(o, "]}");
  }
  put(o, "]}");
  if (o.over) return -1;
  s_buf[o.n] = 0;
  return (int)o.n;
}

// ---- partition ----

static uint32_t slot_base(int slot) { return (uint32_t)slot * ROSTER_COPY_SIZE; }

static bool header_read(int slot, RosterHeader &h)
{
  if (esp_partition_read(s_part, slot_base(slot), &h, sizeof(h)) != ESP_OK) return false;
  return h.magic == ROSTER_MAGIC && h.headerCrc == crc32(&h, sizeof(h) - 4) && h.len > 0 && h.len <= ROSTER_JSON_MAX;
}

static bool store_write(int len, uint32_t crc, uint32_t version, uint32_t syncedAt)
{
  if (!ensure_part()) return false;
  int target = (s_cur == 0) ? 1 : 0;
  uint32_t base = slot_base(target);
  if (esp_partition_erase_range(s_part, base, ROSTER_COPY_SIZE) != ESP_OK) return false;
  if (esp_partition_write(s_part, base + ROSTER_PAYLOAD_OFF, s_buf, len) != ESP_OK) return false;
  RosterHeader h = {ROSTER_MAGIC, s_seq + 1, (uint32_t)len, crc, context_hash(), syncedAt, version, 0};
  h.headerCrc = crc32(&h, sizeof(h) - 4);
  if (esp_partition_write(s_part, base, &h, sizeof(h)) != ESP_OK) return false;
  s_seq++;
  s_cur = target;
  return true;
}

static RosterResult commit(uint32_t version, const RosterPerson *people, int count)
{
  if (!ensure_mem()) return fail(ROSTER_STORE_ERROR, "out of memory");
  int len = serialize(people, count, version);
  if (len < 0) return fail(ROSTER_INVALID, "roster too large");
  uint32_t crc = crc32(s_buf, len);
  if (s_ready && version == s_version && (uint32_t)len == s_len && crc == s_crc) return ROSTER_OK; // nothing changed
  uint32_t now = time_unix();
  if (!store_write(len, crc, version, now)) return fail(ROSTER_STORE_ERROR, "partition write failed");
  memcpy(s_people, people, count * sizeof(RosterPerson));
  s_count = count;
  s_version = version;
  s_syncedAt = now;
  s_len = len;
  s_crc = crc;
  s_ready = true;
  return ROSTER_OK;
}

// ---- accessors ----

bool roster_ready() { return s_ready; }
uint32_t roster_version() { return s_version; }
uint8_t roster_count() { return s_count; }
uint32_t roster_synced_at() { return s_syncedAt; }

const RosterPerson *roster_by_uid(const char *uid)
{
  if (!s_ready || !uid) return nullptr;
  for (int i = 0; i < s_count; i++)
    for (int c = 0; c < s_people[i].cardCount; c++)
      if (strcmp(s_people[i].cards[c], uid) == 0) return &s_people[i];
  return nullptr;
}

const RosterPerson *roster_by_id(const char *id)
{
  if (!s_ready || !id) return nullptr;
  for (int i = 0; i < s_count; i++) if (strcmp(s_people[i].id, id) == 0) return &s_people[i];
  return nullptr;
}

bool roster_birthday_today(const RosterPerson &p, const struct tm &local)
{
  if (!p.birthday[0]) return false;
  int year = local.tm_year + 1900, month = local.tm_mon + 1, day = local.tm_mday;
  int bm = (p.birthday[0] - '0') * 10 + (p.birthday[1] - '0');
  int bd = (p.birthday[3] - '0') * 10 + (p.birthday[4] - '0');
  bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  if (bm == 2 && bd == 29 && !leap) bd = 28;
  return bm == month && bd == day;
}

// ---- snapshot / delta ----

static void stage_drop() { s_stActive = false; s_stCount = 0; s_stNext = 0; }

RosterResult roster_snapshot_part(const cJSON *d)
{
  uint32_t version;
  const cJSON *staff = cJSON_GetObjectItemCaseSensitive(d, "staff");
  if (!number(d, "version", version) || !cJSON_IsArray(staff))
  {
    stage_drop();
    return fail(ROSTER_INVALID, "bad snapshot fields");
  }
  uint32_t part = 1, parts = 1;
  bool hasPart = cJSON_GetObjectItemCaseSensitive(d, "part") != nullptr;
  bool hasParts = cJSON_GetObjectItemCaseSensitive(d, "parts") != nullptr;
  if (hasPart != hasParts || (hasPart && (!number(d, "part", part) || !number(d, "parts", parts))) ||
      parts < 1 || parts > ROSTER_PARTS_MAX || part < 1 || part > parts)
  {
    stage_drop();
    return fail(ROSTER_INVALID, "bad part numbering");
  }
  if (!ensure_mem()) { stage_drop(); return fail(ROSTER_STORE_ERROR, "out of memory"); }

  if (part == 1)
  {
    stage_drop();
    s_stActive = true;
    s_stVersion = version;
    s_stParts = parts;
    s_stNext = 1;
  }
  else if (!s_stActive || version != s_stVersion || parts != s_stParts || part != s_stNext)
  {
    stage_drop();
    return fail(ROSTER_SYNC, "snapshot part out of order");
  }

  int n = cJSON_GetArraySize(staff);
  if (s_stCount + n > ROSTER_MAX) { stage_drop(); return fail(ROSTER_INVALID, "too many staff"); }
  for (int i = 0; i < n; i++)
    if (!person_read(cJSON_GetArrayItem(staff, i), s_stage[s_stCount + i]))
    {
      stage_drop();
      return fail(ROSTER_INVALID, "bad staff entry");
    }
  s_stCount += n;
  s_stNext = part + 1;
  s_stLastMs = millis();
  if (part < parts) return ROSTER_PARTIAL;

  int count = s_stCount;
  bool uniq = unique(s_stage, count);
  stage_drop();
  if (!uniq) return fail(ROSTER_INVALID, "duplicate id or card");
  return commit(version, s_stage, count);
}

RosterResult roster_delta(const cJSON *d)
{
  uint32_t base, version;
  if (!number(d, "baseVersion", base) || !number(d, "version", version)) return fail(ROSTER_INVALID, "bad delta fields");
  if (s_ready && version <= s_version) return ROSTER_OLD;
  if (!s_ready || base != s_version || base == UINT32_MAX || version != base + 1) return ROSTER_SYNC;
  const cJSON *upsert = cJSON_GetObjectItemCaseSensitive(d, "upsert");
  const cJSON *removed = cJSON_GetObjectItemCaseSensitive(d, "removed");
  if (!cJSON_IsArray(upsert) || !cJSON_IsArray(removed) || cJSON_GetArraySize(upsert) > ROSTER_MAX ||
      cJSON_GetArraySize(removed) > ROSTER_MAX) return fail(ROSTER_INVALID, "bad delta arrays");
  if (!ensure_mem()) return fail(ROSTER_STORE_ERROR, "out of memory");
  memcpy(s_work, s_people, s_count * sizeof(RosterPerson));
  int count = s_count;
  for (int i = 0; i < cJSON_GetArraySize(removed); i++)
  {
    const cJSON *id = cJSON_GetArrayItem(removed, i);
    if (!cJSON_IsString(id) || !id->valuestring || !*id->valuestring || strlen(id->valuestring) > 31)
      return fail(ROSTER_INVALID, "bad removed id");
    for (int j = i + 1; j < cJSON_GetArraySize(removed); j++)
    {
      const cJSON *other = cJSON_GetArrayItem(removed, j);
      if (cJSON_IsString(other) && other->valuestring && strcmp(id->valuestring, other->valuestring) == 0)
        return fail(ROSTER_INVALID, "duplicate removed id");
    }
    for (int j = 0; j < count; j++) if (strcmp(s_work[j].id, id->valuestring) == 0)
    {
      memmove(&s_work[j], &s_work[j + 1], (count - j - 1) * sizeof(RosterPerson));
      count--;
      break;
    }
  }
  for (int i = 0; i < cJSON_GetArraySize(upsert); i++)
  {
    RosterPerson p;
    if (!person_read(cJSON_GetArrayItem(upsert, i), p)) return fail(ROSTER_INVALID, "bad upsert entry");
    for (int j = 0; j < i; j++)
    {
      const char *other = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(upsert, j), "id")->valuestring;
      if (strcmp(other, p.id) == 0) return fail(ROSTER_INVALID, "duplicate upsert id");
    }
    int at = 0;
    while (at < count && strcmp(s_work[at].id, p.id) != 0) at++;
    if (at == count && count == ROSTER_MAX) return fail(ROSTER_INVALID, "too many staff");
    s_work[at] = p;
    if (at == count) count++;
  }
  if (!unique(s_work, count)) return fail(ROSTER_INVALID, "duplicate id or card");
  return commit(version, s_work, count);
}

bool roster_tick(uint32_t nowMs)
{
  if (!s_stActive || nowMs - s_stLastMs < ROSTER_PART_TIMEOUT_MS) return false;
  stage_drop();
  return true;
}

// ---- lifecycle ----

void roster_clear()
{
  s_count = 0;
  s_version = 0;
  s_syncedAt = 0;
  s_ready = false;
  s_len = 0;
  s_crc = 0;
  stage_drop();
  if (ensure_part())
  {
    esp_partition_erase_range(s_part, 0, ROSTER_COPY_SIZE * 2);
    s_cur = -1;
    s_seq = 0;
  }
}

static bool load_slot(int slot, const RosterHeader &h)
{
  if (h.ctxHash != context_hash()) return false;
  if (esp_partition_read(s_part, slot_base(slot) + ROSTER_PAYLOAD_OFF, s_buf, h.len) != ESP_OK) return false;
  if (crc32(s_buf, h.len) != h.payloadCrc) return false;
  s_buf[h.len] = 0;
  bool ok = false;
  cJSON *j = cJSON_ParseWithLength(s_buf, h.len);
  uint32_t version;
  const cJSON *staff = cJSON_GetObjectItemCaseSensitive(j, "staff");
  if (j && number(j, "version", version) && cJSON_IsArray(staff) && cJSON_GetArraySize(staff) <= ROSTER_MAX)
  {
    int count = cJSON_GetArraySize(staff);
    ok = true;
    for (int i = 0; i < count; i++) if (!person_read(cJSON_GetArrayItem(staff, i), s_work[i])) { ok = false; break; }
    if (ok && unique(s_work, count))
    {
      memcpy(s_people, s_work, count * sizeof(RosterPerson));
      s_count = count;
      s_version = version;
      s_syncedAt = h.syncedAt;
      s_len = h.len;
      s_crc = h.payloadCrc;
      s_ready = true;
    }
    else ok = false;
  }
  cJSON_Delete(j);
  return ok;
}

void roster_load()
{
  s_ready = false;
  s_count = 0;
  s_version = 0;
  s_syncedAt = 0;
  stage_drop();
  s_cur = -1;
  s_seq = 0;

  // Drop the pre-v3 NVS copy of the list.
  Preferences pref;
  if (pref.begin("cfg", false))
  {
    if (pref.isKey("roster")) pref.remove("roster");
    pref.end();
  }

  if (!ensure_part() || !ensure_mem()) return;
  RosterHeader h[2];
  bool valid[2];
  for (int i = 0; i < 2; i++)
  {
    valid[i] = header_read(i, h[i]);
    if (valid[i] && h[i].seq > s_seq) { s_seq = h[i].seq; s_cur = i; }
  }
  if (!g_set.paired) return;
  int order[2] = {0, 1};
  if (valid[1] && (!valid[0] || h[1].seq > h[0].seq)) { order[0] = 1; order[1] = 0; }
  for (int k = 0; k < 2; k++)
  {
    int slot = order[k];
    if (valid[slot] && load_slot(slot, h[slot])) { s_cur = slot; return; }
  }
}
