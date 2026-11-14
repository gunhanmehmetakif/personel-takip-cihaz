#pragma once
// Power-loss-safe offline queue: raw-partition ring log (no filesystem).
// Appends are single 32-byte writes; erases happen only in queue_maintain().
#include <stddef.h>
#include <stdint.h>

#define QUEUE_UID_MAX 10
#define QUEUE_SECTOR_SIZE 4096
#define QUEUE_HEADER_SIZE 32
#define QUEUE_SLOT_SIZE 32
#define QUEUE_SLOTS_PER_SECTOR ((QUEUE_SECTOR_SIZE - QUEUE_HEADER_SIZE) / QUEUE_SLOT_SIZE) // 127
#define QUEUE_MAX_SECTORS 96

// One record slot as stored in flash. Callers fill bootId, seq, unixTime, uptimeMs, uidLen, uid, flags.
struct __attribute__((packed)) QueueRecord
{
  uint8_t ackMark; // 0xFF = unacked, anything else = acked (outside the CRC)
  uint8_t tag;     // 0xA5 valid, 0x00 dead, 0xFF empty
  uint8_t uidLen;
  uint8_t flags;
  uint32_t bootId;
  uint32_t seq;
  uint32_t unixTime; // UTC seconds since 1970, 0 = unknown
  uint32_t uptimeMs;
  uint8_t uid[QUEUE_UID_MAX];
  uint16_t crc16; // CRC-16/CCITT over bytes 1..29
};
static_assert(sizeof(QueueRecord) == QUEUE_SLOT_SIZE, "QueueRecord must be 32 bytes");

enum QueueResult : int8_t
{
  Q_OK = 0,
  Q_FULL = -1,
  Q_IO = -2
};

struct QueueRecovery
{
  bool partOk;    // queue partition found
  bool corrupt;   // bad header/slot anywhere except a torn tail
  bool cursorBad; // an acked record follows an unacked one
  bool gap;       // (bootId, seq) ordering / contiguity violated
  uint32_t records;
  uint32_t unacked;
  uint32_t tornTails; // torn tails marked dead this run (0 or 1)
  uint32_t badSlots;
  bool structural;
  bool rebuiltOk;
  uint32_t rebuiltRecovered;
  uint32_t rebuiltLost;
  uint32_t deadSlots;
  uint32_t sectorsUsed;
  uint32_t sectorsFree;
  uint32_t sectorsNeedErase;
  bool hasNewest;
  uint32_t newestBoot;
  uint32_t newestSeq;
  uint32_t recoveryMs;
};

// Locates the partition. Returns false when it does not exist.
bool queue_init();

// Erases the whole partition and resets the in-RAM state (follow with queue_recover()).
bool queue_erase_all();

// Scans the partition, repairs a torn tail, rebuilds RAM state. Call once after queue_init().
QueueRecovery queue_recover();

// Fills tag/ackMark/crc and writes one slot. Q_OK only after the write succeeded.
QueueResult queue_append(QueueRecord &rec);

// Copies the oldest valid unacked record, retiring CRC-bad slots. False when there is none.
bool queue_peek(QueueRecord &out);

typedef void (*QueueVisit)(const QueueRecord &r, void *ctx);
// Visits every valid (CRC ok) unacked record, oldest first. Read-only. Returns the number visited.
uint32_t queue_for_each_unacked(QueueVisit fn, void *ctx);

// Acks up to n oldest unacked records, strictly in order. Returns the number acked or -1 on I/O error.
// maxRecUs (optional) receives the slowest single-record ack in microseconds.
int queue_ack(uint32_t n, uint32_t *maxRecUs);

// Idle-time housekeeping: at most one sector erase per call. Returns 1 if a sector was erased,
// 0 if nothing to do, -1 on I/O error. eraseUs (optional) receives the erase duration.
int queue_maintain(uint32_t *eraseUs);

uint32_t queue_unacked();
uint32_t queue_records();
uint32_t queue_dead_slots();
uint32_t queue_sectors_used();
uint32_t queue_sectors_free();
uint32_t queue_sectors_need_erase();
bool queue_last_written(uint32_t &bootId, uint32_t &seq);
#ifdef DEV_ALLOW_PLAINTEXT_LAN
bool queue_debug_corrupt_newest();
bool queue_debug_duplicate_sector();
#endif
