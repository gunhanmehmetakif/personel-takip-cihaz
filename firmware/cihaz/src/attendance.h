/*******************************************************************************
 * attendance.h - the device's own count of today's movements per staff
 * (contract section 2.12): next direction, 60 s duplicate rule, birthday shown flag.
 * Main loop task only. Persisted in NVS namespace "att" (one blob).
 ******************************************************************************/
#pragma once
#include <stdint.h>
#include <cJSON.h>
#include "roster.h"

struct AttView { bool duplicate; bool in; bool birthday; };

void att_begin();                                        // load from NVS
void att_clear();                                        // forget everything (unpair / device reset)
AttView att_decide(const RosterPerson &p, uint32_t nowUnix);       // no state change; birthday = in && !duplicate && roster_birthday_today && !shown
void att_commit(const RosterPerson &p, uint32_t nowUnix, const AttView &v); // after the queue write: count++, lastAt=now, pending++, shown|=v.birthday, scans++, persist
void att_note_other_scan(uint32_t nowUnix);              // unknown / inactive card written to the queue: scans++ only
// Server answer for a queued record of this staff (recordUnix = record time): pending-- if the record is from today (floor 0); then apply today (may be NULL).
void att_on_scan_result(const char *staffId, uint32_t recordUnix, const cJSON *today);
// QR checkin: if pending==0 apply today; else count++, lastAt=atUnix. Returns true when a birthday celebration should be shown (direction in, first time today, birthday today) and marks it shown.
bool att_on_checkin(const char *staffId, bool in, uint32_t atUnix, const cJSON *today);
void att_on_day_state(const cJSON *d);                   // section 2.12 dayState payload
void att_tick(uint32_t nowUnix);                         // day rollover; cheap, call ~1/s
uint16_t att_today_scans();                              // scans written today (all kinds)
void att_print();                                        // Serial dump for the dev CLI
