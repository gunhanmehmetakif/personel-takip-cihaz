// Raw-partition ring log. See queue.h for the contract; format notes inline.
#include "queue.h"
#include <Arduino.h>
#include <string.h>
#include "esp_partition.h"
#include "evlog.h"

static const uint32_t kMagic = 0x31535150; // 'PQS1' little-endian
static const uint8_t kTagValid = 0xA5;
static const uint8_t kTagDead = 0x00;
static const int kFreeAheadMin = 2;

enum SecState : uint8_t
{
  SEC_FREE,
  SEC_USED,
  SEC_BAD // header neither erased nor valid, or an "erased" sector with leftovers: needs erase
};

enum SlotKind : uint8_t
{
  SLOT_EMPTY,
  SLOT_VALID,
  SLOT_DEAD,
  SLOT_INVALID
};

struct Sector
{
  SecState state;
  uint32_t seq;
  uint16_t fill;     // slots consumed (valid + dead); 127 for every non-head sector
  uint16_t valid;    // valid records
  uint16_t unacked;  // valid records with ackMark == 0xFF
};

static const esp_partition_t *part;
static uint32_t nSec;
static Sector secs[QUEUE_MAX_SECTORS];
static int headSec = -1;
static uint32_t maxSeq;
static uint32_t curSeq, curSlot; // ack cursor: next slot to examine, by sector seq
static uint32_t totRecords, totUnacked;
static bool readOnly;
static bool hasLast;
static uint32_t lastBoot, lastSeq;
static uint8_t buf[QUEUE_SECTOR_SIZE];

static uint16_t crc16(const uint8_t *p, size_t n)
{
  uint16_t crc = 0xFFFF;
  while (n--)
  {
    crc ^= (uint16_t)(*p++) << 8;
    for (int i = 0; i < 8; i++) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
  }
  return crc;
}

static uint32_t crc32(const uint8_t *p, size_t n)
{
  uint32_t crc = 0xFFFFFFFF;
  while (n--)
  {
    crc ^= *p++;
    for (int i = 0; i < 8; i++) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : (crc >> 1);
  }
  return ~crc;
}

static bool allFF(const uint8_t *p, size_t n)
{
  while (n--)
    if (*p++ != 0xFF) return false;
  return true;
}

static SlotKind classify(const uint8_t *slot)
{
  if (allFF(slot, QUEUE_SLOT_SIZE)) return SLOT_EMPTY;
  if (slot[1] == kTagDead) return SLOT_DEAD;
  if (slot[1] == kTagValid)
  {
    uint16_t stored;
    memcpy(&stored, slot + 30, 2);
    if (stored == crc16(slot + 1, 29)) return SLOT_VALID;
  }
  return SLOT_INVALID;
}

static bool headerValid(const uint8_t *h, uint32_t *seq)
{
  uint32_t magic, s, crc;
  memcpy(&magic, h, 4);
  memcpy(&s, h + 4, 4);
  memcpy(&crc, h + 8, 4);
  if (magic != kMagic || crc != crc32(h, 8)) return false;
  *seq = s;
  return true;
}

static size_t secOffset(uint32_t s) { return (size_t)s * QUEUE_SECTOR_SIZE; }
static size_t slotOffset(uint32_t s, uint32_t i) { return secOffset(s) + QUEUE_HEADER_SIZE + (size_t)i * QUEUE_SLOT_SIZE; }

static bool readSector(uint32_t s)
{
  return esp_partition_read(part, secOffset(s), buf, QUEUE_SECTOR_SIZE) == ESP_OK;
}

static int findBySeq(uint32_t seq)
{
  for (uint32_t i = 0; i < nSec; i++)
    if (secs[i].state == SEC_USED && secs[i].seq == seq) return (int)i;
  return -1;
}

// Used sector with the smallest seq strictly above `seq`, or -1.
static int oldestAbove(uint32_t seq)
{
  int best = -1;
  for (uint32_t i = 0; i < nSec; i++)
  {
    if (secs[i].state != SEC_USED) continue;
    if (secs[i].seq <= seq) continue;
    if (best < 0 || secs[i].seq < secs[best].seq) best = (int)i;
  }
  return best;
}

static uint32_t countState(SecState st)
{
  uint32_t n = 0;
  for (uint32_t i = 0; i < nSec; i++)
    if (secs[i].state == st) n++;
  return n;
}

bool queue_init()
{
  part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "queue");
  if (!part) return false;
  nSec = part->size / QUEUE_SECTOR_SIZE;
  if (nSec > QUEUE_MAX_SECTORS) nSec = QUEUE_MAX_SECTORS;
  return true;
}

bool queue_erase_all()
{
  if (!part) return false;
  bool ok = esp_partition_erase_range(part, 0, nSec * QUEUE_SECTOR_SIZE) == ESP_OK;
  memset(secs, 0, sizeof(secs));
  headSec = -1;
  maxSeq = 0;
  totRecords = totUnacked = 0;
  readOnly = false;
  hasLast = false;
  return ok;
}

static bool markDead(uint32_t s, uint32_t i)
{
  uint8_t dead = kTagDead;
  if (esp_partition_write(part, slotOffset(s, i) + 1, &dead, 1) != ESP_OK) return false;
  Sector &sec = secs[s];
  if (sec.valid) { sec.valid--; totRecords--; }
  if (sec.unacked) { sec.unacked--; totUnacked--; }
  evlog_add(EV_QUEUE_BAD_SLOT, 1);
  return true;
}

static bool rebuildQueue(QueueRecovery &r, const int *order, uint32_t nUsed)
{
  size_t capacity = (size_t)nSec * QUEUE_SLOTS_PER_SECTOR;
  QueueRecord *saved = (QueueRecord *)ps_malloc(capacity * sizeof(QueueRecord));
  if (!saved) return false;
  uint32_t count = 0;
  uint32_t lost = 0;
  bool seen[QUEUE_MAX_SECTORS] = {};
  for (uint32_t k = 0; k < nUsed + nSec; k++)
  {
    uint32_t s = k < nUsed ? (uint32_t)order[k] : k - nUsed;
    if (seen[s]) continue;
    seen[s] = true;
    if (!readSector(s)) { free(saved); return false; }
    if (allFF(buf, QUEUE_SECTOR_SIZE)) continue;
    for (uint32_t i = 0; i < QUEUE_SLOTS_PER_SECTOR; i++)
    {
      const uint8_t *slot = buf + QUEUE_HEADER_SIZE + i * QUEUE_SLOT_SIZE;
      SlotKind kind = classify(slot);
      if (kind == SLOT_VALID && slot[0] == 0xFF)
        memcpy(&saved[count++], slot, sizeof(QueueRecord));
      else if (kind == SLOT_INVALID && !allFF(slot, QUEUE_SLOT_SIZE) && slot[0] == 0xFF)
        lost++;
    }
  }
  if (!queue_erase_all()) { free(saved); return false; }
  for (uint32_t i = 0; i < count; i++)
  {
    if (queue_append(saved[i]) != Q_OK) { free(saved); return false; }
  }
  free(saved);
  r.rebuiltOk = true;
  r.rebuiltRecovered = count;
  r.rebuiltLost = lost;
  return true;
}

QueueRecovery queue_recover()
{
  QueueRecovery r;
  memset(&r, 0, sizeof(r));
  uint32_t t0 = millis();
  if (!part)
  {
    r.recoveryMs = 0;
    return r;
  }
  r.partOk = true;
  readOnly = false;
  hasLast = false;

  memset(secs, 0, sizeof(secs));
  headSec = -1;
  maxSeq = 0;
  totRecords = totUnacked = 0;

  // Pass 1: classify every sector.
  int order[QUEUE_MAX_SECTORS];
  uint32_t nUsed = 0;
  for (uint32_t s = 0; s < nSec; s++)
  {
    if (!readSector(s))
    {
      r.corrupt = true;
      r.structural = true;
      secs[s].state = SEC_BAD;
      continue;
    }
    if (allFF(buf, QUEUE_SECTOR_SIZE))
    {
      secs[s].state = SEC_FREE;
      continue;
    }
    uint32_t seq;
    if (headerValid(buf, &seq))
    {
      secs[s].state = SEC_USED;
      secs[s].seq = seq;
      if (seq > maxSeq) maxSeq = seq;
      order[nUsed++] = (int)s;
    }
    else
      secs[s].state = SEC_BAD; // retired, torn header, or partially erased: holds no unacked data, just needs erase
  }

  // Order by sectorSeq (insertion sort); duplicates are corruption.
  for (uint32_t i = 1; i < nUsed; i++)
  {
    int v = order[i];
    int j = (int)i - 1;
    while (j >= 0 && secs[order[j]].seq > secs[v].seq)
    {
      order[j + 1] = order[j];
      j--;
    }
    order[j + 1] = v;
  }
  for (uint32_t i = 1; i < nUsed; i++)
    if (secs[order[i]].seq == secs[order[i - 1]].seq) { r.corrupt = true; r.structural = true; }
  if (nUsed) headSec = order[nUsed - 1];

  // Pass 2: walk the queue in order.
  bool sawUnacked = false, havePrev = false, cursorSet = false;
  uint32_t prevBoot = 0, prevSeq = 0;
  for (uint32_t k = 0; k < nUsed; k++)
  {
    uint32_t s = order[k];
    bool isHead = (k == nUsed - 1);
    if (!readSector(s))
    {
      r.corrupt = true;
      r.structural = true;
      continue;
    }
    Sector &sec = secs[s];
    bool seenEmpty = false;
    sec.fill = isHead ? 0 : QUEUE_SLOTS_PER_SECTOR;
    for (uint32_t i = 0; i < QUEUE_SLOTS_PER_SECTOR; i++)
    {
      const uint8_t *slot = buf + QUEUE_HEADER_SIZE + i * QUEUE_SLOT_SIZE;
      SlotKind c = classify(slot);
      if (c == SLOT_EMPTY)
      {
        if (!isHead) { r.corrupt = true; r.structural = true; }
        seenEmpty = true;
        continue;
      }
      if (seenEmpty)
      {
        r.corrupt = true; // non-empty slot after an empty one
        r.structural = true;
        continue;
      }
      if (c == SLOT_INVALID)
      {
        bool tail = isHead && allFF(slot + QUEUE_SLOT_SIZE, (QUEUE_SLOTS_PER_SECTOR - 1 - i) * QUEUE_SLOT_SIZE);
        if (!tail)
        {
          r.corrupt = true;
          if (!r.structural)
          {
            uint8_t dead = kTagDead;
            if (esp_partition_write(part, slotOffset(s, i) + 1, &dead, 1) == ESP_OK)
            {
              r.badSlots++;
              r.deadSlots++;
              if (isHead) sec.fill = i + 1;
            }
            else { r.corrupt = true; readOnly = true; }
          }
          continue;
        }
        uint8_t dead = kTagDead; // only clears bits, so a torn 0xA5/0xFF tag can always reach 0x00
        if (esp_partition_write(part, slotOffset(s, i) + 1, &dead, 1) != ESP_OK)
        { r.corrupt = true; readOnly = true; }
        r.tornTails++;
        r.deadSlots++;
        sec.fill = i + 1;
        seenEmpty = true; // nothing but empties follows
        continue;
      }
      if (isHead) sec.fill = i + 1;
      if (c == SLOT_DEAD)
      {
        r.deadSlots++;
        continue;
      }

      QueueRecord rec;
      memcpy(&rec, slot, sizeof(rec));
      bool acked = rec.ackMark != 0xFF;
      sec.valid++;
      totRecords++;
      if (!acked)
      {
        sec.unacked++;
        totUnacked++;
        if (!sawUnacked)
        {
          sawUnacked = true;
          curSeq = sec.seq;
          curSlot = i;
          cursorSet = true;
        }
      }
      else if (sawUnacked)
        r.cursorBad = true;

      if (sawUnacked)
      {
        if (havePrev)
        {
          if (rec.bootId < prevBoot) r.gap = true;
          else if (rec.bootId == prevBoot && rec.seq != prevSeq + 1) r.gap = true;
        }
        havePrev = true;
        prevBoot = rec.bootId;
        prevSeq = rec.seq;
      }
      r.hasNewest = true;
      r.newestBoot = rec.bootId;
      r.newestSeq = rec.seq;
      hasLast = true;
      lastBoot = rec.bootId;
      lastSeq = rec.seq;
    }
  }
  if (!cursorSet && headSec >= 0)
  {
    curSeq = secs[headSec].seq;
    curSlot = secs[headSec].fill;
  }

  if (r.structural)
  {
    if (rebuildQueue(r, order, nUsed))
    {
      QueueRecovery rebuilt = queue_recover();
      rebuilt.structural = true;
      rebuilt.corrupt = true;
      rebuilt.rebuiltOk = true;
      rebuilt.rebuiltRecovered = r.rebuiltRecovered;
      rebuilt.rebuiltLost = r.rebuiltLost;
      rebuilt.recoveryMs = millis() - t0;
      return rebuilt;
    }
    readOnly = true;
  }

  r.records = totRecords;
  r.unacked = totUnacked;
  r.sectorsUsed = countState(SEC_USED);
  r.sectorsFree = countState(SEC_FREE);
  r.sectorsNeedErase = countState(SEC_BAD);
  r.recoveryMs = millis() - t0;
  return r;
}

// Opens the next free sector in ring order after the head.
static QueueResult openNextSector()
{
  uint32_t start = headSec >= 0 ? (uint32_t)headSec + 1 : 0;
  int pick = -1;
  for (uint32_t n = 0; n < nSec; n++)
  {
    uint32_t s = (start + n) % nSec;
    if (secs[s].state == SEC_FREE)
    {
      pick = (int)s;
      break;
    }
  }
  if (pick < 0) return Q_FULL;

  uint8_t hdr[QUEUE_HEADER_SIZE];
  memset(hdr, 0xFF, sizeof(hdr));
  uint32_t seq = maxSeq + 1;
  memcpy(hdr, &kMagic, 4);
  memcpy(hdr + 4, &seq, 4);
  uint32_t crc = crc32(hdr, 8);
  memcpy(hdr + 8, &crc, 4);
  if (esp_partition_write(part, secOffset(pick), hdr, sizeof(hdr)) != ESP_OK) return Q_IO;

  secs[pick].state = SEC_USED;
  secs[pick].seq = seq;
  secs[pick].fill = 0;
  secs[pick].valid = 0;
  secs[pick].unacked = 0;
  maxSeq = seq;
  headSec = pick;
  return Q_OK;
}

QueueResult queue_append(QueueRecord &rec)
{
  if (!part || readOnly) return Q_IO;
  if (headSec < 0 || secs[headSec].fill >= QUEUE_SLOTS_PER_SECTOR)
  {
    QueueResult r = openNextSector();
    if (r != Q_OK) return r;
  }
  rec.ackMark = 0xFF;
  rec.tag = kTagValid;
  rec.crc16 = crc16((const uint8_t *)&rec + 1, 29);

  Sector &sec = secs[headSec];
  if (esp_partition_write(part, slotOffset(headSec, sec.fill), &rec, sizeof(rec)) != ESP_OK) return Q_IO;
  sec.fill++;
  sec.valid++;
  sec.unacked++;
  totRecords++;
  totUnacked++;
  hasLast = true;
  lastBoot = rec.bootId;
  lastSeq = rec.seq;
  return Q_OK;
}

bool queue_peek(QueueRecord &out)
{
  if (!part || totUnacked == 0) return false;
  uint32_t seq = curSeq, slot = curSlot; // same walk as queue_ack, read-only
  for (;;)
  {
    int s = findBySeq(seq);
    if (s < 0)
    {
      s = oldestAbove(seq);
      if (s < 0) return false;
      seq = secs[s].seq;
      slot = 0;
    }
    if (slot >= secs[s].fill)
    {
      if (s == headSec) return false;
      int nx = oldestAbove(seq);
      if (nx < 0) return false;
      seq = secs[nx].seq;
      slot = 0;
      continue;
    }
    QueueRecord rec;
    if (esp_partition_read(part, slotOffset(s, slot), &rec, sizeof(rec)) != ESP_OK) return false;
    if (rec.tag == kTagValid && rec.ackMark == 0xFF)
    {
      if (classify((const uint8_t *)&rec) != SLOT_VALID)
      {
        if (readOnly || !markDead(s, slot)) return false;
        slot++;
        continue;
      }
      out = rec;
      return true;
    }
    slot++;
  }
}

int queue_ack(uint32_t n, uint32_t *maxRecUs)
{
  if (maxRecUs) *maxRecUs = 0;
  if (!part) return -1;
  uint32_t done = 0;
  while (done < n && totUnacked > 0)
  {
    int s = findBySeq(curSeq);
    if (s < 0)
    {
      s = oldestAbove(curSeq); // cursor sector was retired
      if (s < 0) break;
      curSeq = secs[s].seq;
      curSlot = 0;
    }
    if (curSlot >= secs[s].fill)
    {
      if (s == headSec) break;
      int nx = oldestAbove(curSeq);
      if (nx < 0) break;
      curSeq = secs[nx].seq;
      curSlot = 0;
      continue;
    }

    uint32_t t0 = micros();
    QueueRecord rec;
    if (esp_partition_read(part, slotOffset(s, curSlot), &rec, sizeof(rec)) != ESP_OK) return -1;
    if (rec.tag == kTagValid && rec.ackMark == 0xFF)
    {
      if (classify((const uint8_t *)&rec) != SLOT_VALID)
      {
        if (readOnly || !markDead(s, curSlot)) return -1;
        curSlot++;
        continue;
      }
      if (readOnly) return -1;
      uint8_t zero = 0;
      if (esp_partition_write(part, slotOffset(s, curSlot), &zero, 1) != ESP_OK) return -1;
      secs[s].unacked--;
      totUnacked--;
      done++;
      uint32_t dt = micros() - t0;
      if (maxRecUs && dt > *maxRecUs) *maxRecUs = dt;
    }
    curSlot++;
  }
  return (int)done;
}

int queue_maintain(uint32_t *eraseUs)
{
  if (eraseUs) *eraseUs = 0;
  if (!part || readOnly) return -1;

  int victim = -1;
  for (uint32_t s = 0; s < nSec && victim < 0; s++)
    if (secs[s].state == SEC_BAD) victim = (int)s; // no valid data lives here

  if (victim < 0 && countState(SEC_FREE) < (uint32_t)kFreeAheadMin)
  {
    for (uint32_t s = 0; s < nSec; s++)
    {
      if (secs[s].state != SEC_USED || (int)s == headSec || secs[s].unacked != 0) continue;
      if (victim < 0 || secs[s].seq < secs[victim].seq) victim = (int)s;
    }
    if (victim >= 0)
    {
      uint32_t zero = 0; // retire the header first so a cut erase can never look like live data
      if (esp_partition_write(part, secOffset(victim), &zero, 4) != ESP_OK) return -1;
      totRecords -= secs[victim].valid;
      secs[victim].state = SEC_BAD;
    }
  }
  if (victim < 0) return 0;

  uint32_t t0 = micros();
  esp_err_t e = esp_partition_erase_range(part, secOffset(victim), QUEUE_SECTOR_SIZE);
  uint32_t dt = micros() - t0;
  if (e != ESP_OK) return -1;
  memset(&secs[victim], 0, sizeof(Sector));
  secs[victim].state = SEC_FREE;
  if (eraseUs) *eraseUs = dt;
  return 1;
}

uint32_t queue_unacked() { return totUnacked; }
uint32_t queue_records() { return totRecords; }
uint32_t queue_dead_slots()
{
  if (!part) return 0;
  uint32_t count = 0;
  for (uint32_t s = 0; s < nSec; s++)
  {
    if (secs[s].state != SEC_USED) continue;
    if (!readSector(s)) continue;
    for (uint32_t i = 0; i < secs[s].fill; i++)
      if (buf[QUEUE_HEADER_SIZE + i * QUEUE_SLOT_SIZE + 1] == kTagDead) count++;
  }
  return count;
}
uint32_t queue_sectors_used() { return countState(SEC_USED); }
uint32_t queue_sectors_free() { return countState(SEC_FREE); }
uint32_t queue_sectors_need_erase() { return countState(SEC_BAD); }

bool queue_last_written(uint32_t &bootId, uint32_t &seq)
{
  if (!hasLast) return false;
  bootId = lastBoot;
  seq = lastSeq;
  return true;
}

uint32_t queue_for_each_unacked(QueueVisit fn, void *ctx)
{
  if (!part || !fn) return 0;
  uint32_t count = 0;
  int s = oldestAbove(0);
  while (s >= 0)
  {
    for (uint32_t i = 0; i < secs[s].fill; i++)
    {
      QueueRecord rec;
      if (esp_partition_read(part, slotOffset(s, i), &rec, sizeof(rec)) != ESP_OK) return count;
      if (rec.ackMark == 0xFF && classify((const uint8_t *)&rec) == SLOT_VALID)
      {
        fn(rec, ctx);
        count++;
      }
    }
    s = oldestAbove(secs[s].seq);
  }
  return count;
}

#ifdef DEV_ALLOW_PLAINTEXT_LAN
bool queue_debug_corrupt_newest()
{
  if (!part || readOnly) return false;
  int bestSec = -1;
  uint32_t bestSlot = 0;
  for (uint32_t s = 0; s < nSec; s++)
  {
    if (secs[s].state != SEC_USED) continue;
    for (uint32_t i = 0; i < secs[s].fill; i++)
    {
      QueueRecord rec;
      if (esp_partition_read(part, slotOffset(s, i), &rec, sizeof(rec)) != ESP_OK) return false;
      if (rec.tag == kTagValid && rec.ackMark == 0xFF &&
          (bestSec < 0 || secs[s].seq > secs[bestSec].seq ||
           (secs[s].seq == secs[bestSec].seq && i > bestSlot)))
      { bestSec = (int)s; bestSlot = i; }
    }
  }
  if (bestSec < 0) return false;
  QueueRecord rec;
  if (esp_partition_read(part, slotOffset(bestSec, bestSlot), &rec, sizeof(rec)) != ESP_OK) return false;
  const uint8_t *crc = (const uint8_t *)&rec + 30;
  uint32_t byte = crc[0] ? 0 : 1;
  if (!crc[byte]) return false;
  uint8_t value = crc[byte] & (crc[byte] - 1);
  return esp_partition_write(part, slotOffset(bestSec, bestSlot) + 30 + byte, &value, 1) == ESP_OK;
}

bool queue_debug_duplicate_sector()
{
  if (!part || readOnly || headSec < 0) return false;
  int freeSec = -1;
  for (uint32_t s = 0; s < nSec; s++)
    if (secs[s].state == SEC_FREE) { freeSec = (int)s; break; }
  if (freeSec < 0) return false;
  uint8_t hdr[QUEUE_HEADER_SIZE];
  if (esp_partition_read(part, secOffset(headSec), hdr, sizeof(hdr)) != ESP_OK) return false;
  if (esp_partition_write(part, secOffset(freeSec), hdr, sizeof(hdr)) != ESP_OK) return false;
  secs[freeSec].state = SEC_BAD;
  readOnly = true;
  return true;
}
#endif
