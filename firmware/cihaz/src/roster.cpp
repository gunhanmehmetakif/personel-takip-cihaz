#include "roster.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "settings.h"
#include "timekeeper.h"
#include <time.h>

static RosterPerson s_people[32];
static RosterPerson s_next[32];
static uint8_t s_count;
static uint32_t s_version;
static bool s_ready;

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

static bool size_ok(const cJSON *d)
{
  char *s = cJSON_PrintUnformatted(d);
  if (!s) return false;
  bool ok = strlen(s) <= 3584;
  cJSON_free(s);
  return ok;
}

static RosterResult commit(uint32_t version, int count)
{
  cJSON *j = cJSON_CreateObject();
  cJSON_AddNumberToObject(j, "version", version);
  cJSON *staff = cJSON_AddArrayToObject(j, "staff");
  for (int i = 0; i < count; i++)
  {
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "id", s_next[i].id);
    cJSON_AddStringToObject(p, "name", s_next[i].name);
    cJSON_AddBoolToObject(p, "active", s_next[i].active);
    if (s_next[i].birthday[0]) cJSON_AddStringToObject(p, "birthday", s_next[i].birthday);
    cJSON *cards = cJSON_AddArrayToObject(p, "cards");
    for (int c = 0; c < s_next[i].cardCount; c++) cJSON_AddItemToArray(cards, cJSON_CreateString(s_next[i].cards[c]));
    cJSON_AddItemToArray(staff, p);
  }
  if (!size_ok(j)) { cJSON_Delete(j); return ROSTER_INVALID; }
  cJSON *wrap = cJSON_CreateObject();
  cJSON_AddStringToObject(wrap, "deviceId", g_set.deviceId);
  cJSON_AddStringToObject(wrap, "server", g_set.server);
  cJSON_AddItemToObject(wrap, "roster", j);
  char *blob = cJSON_PrintUnformatted(wrap);
  cJSON_Delete(wrap);
  if (!blob) return ROSTER_STORE_ERROR;
  Preferences pref;
  bool ok = pref.begin("cfg", false);
  if (ok)
  {
    String old = pref.getString("roster", "");
    if (old != blob) ok = pref.putString("roster", blob) == strlen(blob);
    pref.end();
  }
  cJSON_free(blob);
  if (!ok) return ROSTER_STORE_ERROR;
  memcpy(s_people, s_next, count * sizeof(RosterPerson));
  s_count = count;
  s_version = version;
  s_ready = true;
  return ROSTER_OK;
}

bool roster_ready() { return s_ready; }
uint32_t roster_version() { return s_version; }
uint8_t roster_count() { return s_count; }
const RosterPerson *roster_by_uid(const char *uid)
{
  if (!s_ready || !uid) return nullptr;
  for (int i = 0; i < s_count; i++)
    for (int c = 0; c < s_people[i].cardCount; c++)
      if (strcmp(s_people[i].cards[c], uid) == 0) return &s_people[i];
  return nullptr;
}
bool roster_has_id(const char *id)
{
  if (!s_ready || !id) return false;
  for (int i = 0; i < s_count; i++) if (strcmp(s_people[i].id, id) == 0) return true;
  return false;
}

// In-RAM only: after a reset the same day may celebrate again.
struct BirthdayClaim { char id[32]; uint16_t year; uint8_t month; uint8_t day; };
static BirthdayClaim s_claims[32];
static uint8_t s_claimCount;

bool roster_birthday_claim(const char *staffId)
{
  if (!s_ready || !staffId || !*staffId) return false;
  uint32_t now = time_unix();
  struct tm tm;
  if (!now || !time_local(now, tm)) return false;
  const RosterPerson *p = nullptr;
  for (int i = 0; i < s_count; i++) if (strcmp(s_people[i].id, staffId) == 0) { p = &s_people[i]; break; }
  if (!p || !p->active || !p->birthday[0]) return false;
  int year = tm.tm_year + 1900, month = tm.tm_mon + 1, day = tm.tm_mday;
  int bm = (p->birthday[0] - '0') * 10 + (p->birthday[1] - '0');
  int bd = (p->birthday[3] - '0') * 10 + (p->birthday[4] - '0');
  bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  if (bm == 2 && bd == 29 && !leap) bd = 28;
  if (bm != month || bd != day) return false;

  int slot = -1;
  for (int i = 0; i < s_claimCount; i++) if (strcmp(s_claims[i].id, staffId) == 0) { slot = i; break; }
  if (slot >= 0)
  {
    if (s_claims[slot].year == year && s_claims[slot].month == month && s_claims[slot].day == day) return false;
  }
  else if (s_claimCount < 32) slot = s_claimCount++;
  else
  {
    // Table full: drop entries from other days first, else reuse slot 0.
    slot = 0;
    for (int i = 0; i < 32; i++)
      if (s_claims[i].year != year || s_claims[i].month != month || s_claims[i].day != day) { slot = i; break; }
  }
  snprintf(s_claims[slot].id, sizeof(s_claims[slot].id), "%s", staffId);
  s_claims[slot].year = year;
  s_claims[slot].month = month;
  s_claims[slot].day = day;
  return true;
}

RosterResult roster_snapshot(const cJSON *d)
{
  uint32_t version;
  const cJSON *staff = cJSON_GetObjectItemCaseSensitive(d, "staff");
  if (!number(d, "version", version) || !cJSON_IsArray(staff) || cJSON_GetArraySize(staff) > 32 || !size_ok(d)) return ROSTER_INVALID;
  int count = cJSON_GetArraySize(staff);
  for (int i = 0; i < count; i++) if (!person_read(cJSON_GetArrayItem(staff, i), s_next[i])) return ROSTER_INVALID;
  if (!unique(s_next, count)) return ROSTER_INVALID;
  return commit(version, count);
}

RosterResult roster_delta(const cJSON *d)
{
  uint32_t base, version;
  if (!number(d, "baseVersion", base) || !number(d, "version", version)) return ROSTER_INVALID;
  if (s_ready && version <= s_version) return ROSTER_OLD;
  if (!s_ready || base != s_version || base == UINT32_MAX || version != base + 1) return ROSTER_SYNC;
  const cJSON *upsert = cJSON_GetObjectItemCaseSensitive(d, "upsert");
  const cJSON *removed = cJSON_GetObjectItemCaseSensitive(d, "removed");
  if (!cJSON_IsArray(upsert) || !cJSON_IsArray(removed) || cJSON_GetArraySize(upsert) > 32 ||
      cJSON_GetArraySize(removed) > 32) return ROSTER_INVALID;
  memcpy(s_next, s_people, s_count * sizeof(RosterPerson));
  int count = s_count;
  for (int i = 0; i < cJSON_GetArraySize(removed); i++)
  {
    const cJSON *id = cJSON_GetArrayItem(removed, i);
    if (!cJSON_IsString(id) || !id->valuestring || !*id->valuestring || strlen(id->valuestring) > 31) return ROSTER_INVALID;
    for (int j = i + 1; j < cJSON_GetArraySize(removed); j++)
    {
      const cJSON *other = cJSON_GetArrayItem(removed, j);
      if (cJSON_IsString(other) && other->valuestring && strcmp(id->valuestring, other->valuestring) == 0) return ROSTER_INVALID;
    }
    for (int j = 0; j < count; j++) if (strcmp(s_next[j].id, id->valuestring) == 0)
    {
      memmove(&s_next[j], &s_next[j + 1], (count - j - 1) * sizeof(RosterPerson));
      count--;
      break;
    }
  }
  for (int i = 0; i < cJSON_GetArraySize(upsert); i++)
  {
    RosterPerson p;
    if (!person_read(cJSON_GetArrayItem(upsert, i), p)) return ROSTER_INVALID;
    for (int j = 0; j < i; j++)
    {
      const char *other = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(upsert, j), "id")->valuestring;
      if (strcmp(other, p.id) == 0) return ROSTER_INVALID;
    }
    int at = 0;
    while (at < count && strcmp(s_next[at].id, p.id) != 0) at++;
    if (at == count && count == 32) return ROSTER_INVALID;
    s_next[at] = p;
    if (at == count) count++;
  }
  if (!unique(s_next, count)) return ROSTER_INVALID;
  return commit(version, count);
}

void roster_clear()
{
  s_count = 0;
  s_version = 0;
  s_ready = false;
  Preferences pref;
  if (pref.begin("cfg", false)) { pref.remove("roster"); pref.end(); }
}

void roster_load()
{
  s_ready = false;
  if (!g_set.paired) return;
  Preferences pref;
  if (!pref.begin("cfg", true)) return;
  String blob = pref.getString("roster", "");
  pref.end();
  if (!blob.length() || blob.length() > 3900) return;
  cJSON *wrap = cJSON_Parse(blob.c_str());
  const cJSON *id = cJSON_GetObjectItemCaseSensitive(wrap, "deviceId");
  const cJSON *server = cJSON_GetObjectItemCaseSensitive(wrap, "server");
  const cJSON *data = cJSON_GetObjectItemCaseSensitive(wrap, "roster");
  if (cJSON_IsString(id) && cJSON_IsString(server) && id->valuestring && server->valuestring &&
      strcmp(id->valuestring, g_set.deviceId) == 0 && strcmp(server->valuestring, g_set.server) == 0 &&
      cJSON_IsObject(data))
  {
    uint32_t version;
    const cJSON *staff = cJSON_GetObjectItemCaseSensitive(data, "staff");
    if (number(data, "version", version) && cJSON_IsArray(staff) && cJSON_GetArraySize(staff) <= 32 && size_ok(data))
    {
      int count = cJSON_GetArraySize(staff);
      bool ok = true;
      for (int i = 0; i < count; i++) if (!person_read(cJSON_GetArrayItem(staff, i), s_next[i])) { ok = false; break; }
      if (ok && unique(s_next, count))
      {
        memcpy(s_people, s_next, count * sizeof(RosterPerson));
        s_count = count;
        s_version = version;
        s_ready = true;
      }
    }
  }
  cJSON_Delete(wrap);
}
