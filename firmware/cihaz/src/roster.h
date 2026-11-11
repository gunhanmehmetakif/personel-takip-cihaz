#pragma once
#include <stdint.h>
#include <time.h>
#include <cJSON.h>

struct RosterPerson
{
  char id[32];
  char name[64];
  bool active;
  uint8_t cardCount;
  char cards[4][21];
  char birthday[6]; // "MM-DD" or empty
};

enum RosterResult : uint8_t { ROSTER_OK, ROSTER_PARTIAL, ROSTER_OLD, ROSTER_SYNC, ROSTER_INVALID, ROSTER_STORE_ERROR };

#define ROSTER_MAX 50

void roster_load();
void roster_clear();                 // RAM + partition + staging
bool roster_ready();                 // a list has been applied/loaded (may be empty staff)
uint32_t roster_version();
uint8_t roster_count();
uint32_t roster_synced_at();         // unix of last apply, 0 unknown
const RosterPerson *roster_by_uid(const char *uid);
const RosterPerson *roster_by_id(const char *id);
bool roster_birthday_today(const RosterPerson &p, const struct tm &local); // MM-DD match, Feb 29 -> Feb 28 in non-leap years
RosterResult roster_snapshot_part(const cJSON *d);
RosterResult roster_delta(const cJSON *d);
bool roster_tick(uint32_t nowMs);    // true once when a partial snapshot timed out (20 s since last part): staging dropped, caller sends rosterSync
const char *roster_last_error();     // short English reason of the last INVALID/STORE_ERROR for rosterError.message
