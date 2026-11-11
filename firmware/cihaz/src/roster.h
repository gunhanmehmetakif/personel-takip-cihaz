#pragma once
#include <stdint.h>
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

enum RosterResult : uint8_t { ROSTER_OK, ROSTER_OLD, ROSTER_SYNC, ROSTER_INVALID, ROSTER_STORE_ERROR };

void roster_load();
void roster_clear();
bool roster_ready();
uint32_t roster_version();
uint8_t roster_count();
const RosterPerson *roster_by_uid(const char *uid);
bool roster_has_id(const char *id);
// True at most once per person per local day: roster ready, person active, birthday set and equal to today's
// Europe/Istanbul month-day (Feb 29 is celebrated on Feb 28 in non-leap years), clock known. Display only.
bool roster_birthday_claim(const char *staffId);
RosterResult roster_snapshot(const cJSON *d);
RosterResult roster_delta(const cJSON *d);
