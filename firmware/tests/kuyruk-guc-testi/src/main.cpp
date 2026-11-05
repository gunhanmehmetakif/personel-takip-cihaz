// Power-cut stress test for the offline queue (queue.cpp) on a raw flash partition ring log.
// Results live in NVS (namespace "qtest2"), never in the queue partition, so a broken queue cannot erase them.
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Preferences.h>
#include "queue.h"

#define GFX_BL 1

static Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    45 /* cs */, 47 /* sck */, 21 /* d0 */, 48 /* d1 */, 40 /* d2 */, 39 /* d3 */);
static Arduino_GFX *g = new Arduino_NV3041A(bus, GFX_NOT_DEFINED /* RST */, 0 /* rotation */, true /* IPS */);
static Arduino_GFX *gfx = new Arduino_Canvas(480 /* width */, 272 /* height */, g);

enum FailKind : uint8_t
{
  K_PART,
  K_CORRUPT,
  K_CURSOR,
  K_GAP,
  K_LOST,
  K_COUNT
};
static const char *const kKindName[K_COUNT] = {"PART", "CORRUPT", "CURSOR", "GAP", "LOST"};
static const char *const kKindKey[K_COUNT] = {"fPart", "fCorrupt", "fCursor", "fGap", "fLost"};

struct HistEntry
{
  uint32_t boot;
  uint8_t mask; // bit per FailKind, 0 = OK
  uint8_t torn;
  uint16_t unacked;
};
static const int kHistMax = 20;

static const uint32_t kWriteIntervalMs = 50;
static const uint32_t kOver5Us = 5000;
static const uint32_t kOver50Us = 50000;
static const uint32_t kCheckpointEvery = 40;
static const uint32_t kAckThreshold = 2000;
static const uint32_t kAckBatch = 500;
static const uint32_t kNvsFlushMs = 5000;
static const uint32_t kRedrawMs = 500;

static Preferences prefs;

// Persistent totals (mirrors of NVS values)
static uint32_t nBoots, nPass, nFail, nTorn, nMaxUs, nOver5, nOver50;
static uint32_t nKind[K_COUNT];

// This boot
static uint32_t bootId;
static uint8_t bootMask;
static QueueRecovery rec;

// Writer state
static bool writerStopped;
static const char *stopReason = "";
static uint32_t lastSeq;
static uint32_t sinceCk;
static uint32_t writes, sumUs, maxUs, pendingOver5, pendingOver50;
static uint32_t acks, ackBatchMaxUs, ackRecMaxUs;
static uint32_t erases, eraseMaxUs;
static uint32_t nextWriteMs, lastFlushMs, lastDrawMs;

static void ckReset()
{
  prefs.putBool("ckValid", false);
}

static void ckSave(uint32_t boot, uint32_t seq)
{
  prefs.putUInt("ckBoot", boot);
  prefs.putUInt("ckSeq", seq);
  prefs.putBool("ckValid", true);
}

static void loadTotals()
{
  nBoots = prefs.getUInt("boots", 0);
  nPass = prefs.getUInt("pass", 0);
  nFail = prefs.getUInt("fail", 0);
  nTorn = prefs.getUInt("torn", 0);
  nMaxUs = prefs.getUInt("maxUs", 0);
  nOver5 = prefs.getUInt("over5", 0);
  nOver50 = prefs.getUInt("over50", 0);
  for (int k = 0; k < K_COUNT; k++) nKind[k] = prefs.getUInt(kKindKey[k], 0);
}

static int loadHist(HistEntry *h)
{
  int n = prefs.getUChar("histN", 0);
  if (n > kHistMax) n = kHistMax;
  if (n && prefs.getBytes("hist", h, n * sizeof(HistEntry)) != n * sizeof(HistEntry)) return 0;
  return n;
}

static void pushHist(const HistEntry &e)
{
  HistEntry h[kHistMax];
  int n = loadHist(h);
  if (n == kHistMax)
  {
    memmove(h, h + 1, (kHistMax - 1) * sizeof(HistEntry));
    n--;
  }
  h[n++] = e;
  prefs.putBytes("hist", h, n * sizeof(HistEntry));
  prefs.putUChar("histN", n);
}

static void kindsToString(uint8_t mask, char *out, size_t n)
{
  out[0] = 0;
  for (int k = 0; k < K_COUNT; k++)
  {
    if (!(mask & (1 << k))) continue;
    if (out[0]) strlcat(out, "+", n);
    strlcat(out, kKindName[k], n);
  }
}

static float avgMs()
{
  return writes ? sumUs / 1000.0f / writes : 0.0f;
}

static void draw()
{
  char buf[64], kinds[64];
  gfx->fillScreen(BLACK);

  if (bootMask == 0)
  {
    gfx->setTextColor(GREEN);
    gfx->setTextSize(8);
    gfx->setCursor(8, 4);
    gfx->print("OK");
  }
  else
  {
    kindsToString(bootMask, kinds, sizeof(kinds));
    snprintf(buf, sizeof(buf), "HATA %s", kinds);
    int size = 480 / (6 * (int)strlen(buf));
    if (size > 5) size = 5;
    if (size < 1) size = 1;
    gfx->setTextColor(RED);
    gfx->setTextSize(size);
    gfx->setCursor(4, 8);
    gfx->print(buf);
  }

  gfx->setTextSize(2);
  int y = 74;
  auto line = [&](uint16_t color, const char *s)
  {
    gfx->setTextColor(color);
    gfx->setCursor(8, y);
    gfx->print(s);
    y += 18;
  };

  snprintf(buf, sizeof(buf), "KUYRUK TESTI  boot #%u", (unsigned)bootId);
  line(CYAN, buf);
  snprintf(buf, sizeof(buf), "OK:%u  HATA:%u  TORN:%u", (unsigned)nPass, (unsigned)nFail, (unsigned)nTorn);
  line(nFail ? ORANGE : WHITE, buf);
  snprintf(buf, sizeof(buf), "kuyruk:%u  seq:%u", (unsigned)queue_unacked(), (unsigned)lastSeq);
  line(WHITE, buf);
  snprintf(buf, sizeof(buf), "yaz ort %.2f maks %.1f ms", avgMs(), maxUs / 1000.0f);
  line(WHITE, buf);
  snprintf(buf, sizeof(buf), ">5ms:%u >50ms:%u tum:%.1f", (unsigned)(nOver5 + pendingOver5),
           (unsigned)(nOver50 + pendingOver50), nMaxUs / 1000.0f);
  line(YELLOW, buf);
  snprintf(buf, sizeof(buf), "ack n:%u 500:%.1f 1:%.2f ms", (unsigned)acks, ackBatchMaxUs / 1000.0f,
           ackRecMaxUs / 1000.0f);
  line(WHITE, buf);
  snprintf(buf, sizeof(buf), "silme n:%u maks %.1f ms", (unsigned)erases, eraseMaxUs / 1000.0f);
  line(WHITE, buf);
  snprintf(buf, sizeof(buf), "kurt %ums  sek %u/%u", (unsigned)rec.recoveryMs, (unsigned)queue_sectors_used(),
           (unsigned)queue_sectors_free());
  line(WHITE, buf);
  snprintf(buf, sizeof(buf), "P:%u C:%u R:%u G:%u L:%u", (unsigned)nKind[K_PART], (unsigned)nKind[K_CORRUPT],
           (unsigned)nKind[K_CURSOR], (unsigned)nKind[K_GAP], (unsigned)nKind[K_LOST]);
  line(nFail ? ORANGE : WHITE, buf);
  if (writerStopped)
  {
    snprintf(buf, sizeof(buf), "DURDU: %s", stopReason);
    line(RED, buf);
  }
  gfx->flush();
}

static void printReport()
{
  char kinds[64];
  Serial.println("=== KUYRUK TESTI RAPOR ===");
  Serial.printf("boot=%u pass=%u fail=%u torn=%u\n", (unsigned)nBoots, (unsigned)nPass, (unsigned)nFail, (unsigned)nTorn);
  for (int k = 0; k < K_COUNT; k++) Serial.printf("  %s=%u\n", kKindName[k], (unsigned)nKind[k]);
  Serial.printf("append all-time: max=%.2f ms, >5ms=%u, >50ms=%u\n", nMaxUs / 1000.0f, (unsigned)(nOver5 + pendingOver5),
                (unsigned)(nOver50 + pendingOver50));
  Serial.printf("this run: writes=%u append avg=%.3f max=%.2f ms, unacked=%u\n", (unsigned)writes, avgMs(),
                maxUs / 1000.0f, (unsigned)queue_unacked());
  Serial.printf("ack: batches=%u batchMax(500)=%.2f ms recMax=%.3f ms\n", (unsigned)acks, ackBatchMaxUs / 1000.0f,
                ackRecMaxUs / 1000.0f);
  Serial.printf("erase: n=%u max=%.2f ms\n", (unsigned)erases, eraseMaxUs / 1000.0f);
  Serial.printf("recovery: %u ms, records=%u unacked=%u torn=%u dead=%u\n", (unsigned)rec.recoveryMs,
                (unsigned)rec.records, (unsigned)rec.unacked, (unsigned)rec.tornTails, (unsigned)rec.deadSlots);
  Serial.printf("sectors: used=%u free=%u needErase=%u%s%s\n", (unsigned)queue_sectors_used(),
                (unsigned)queue_sectors_free(), (unsigned)queue_sectors_need_erase(),
                writerStopped ? ", writer stopped: " : "", writerStopped ? stopReason : "");
  HistEntry h[kHistMax];
  int n = loadHist(h);
  Serial.printf("last %d boots (oldest first):\n", n);
  for (int i = 0; i < n; i++)
  {
    kindsToString(h[i].mask, kinds, sizeof(kinds));
    Serial.printf("  #%u %s torn=%u unacked=%u\n", (unsigned)h[i].boot, h[i].mask ? kinds : "OK", h[i].torn, h[i].unacked);
  }
}

static void fullReset()
{
  Serial.println("RESET: erasing queue and clearing");
  queue_erase_all();
  prefs.clear();
  prefs.end();
  delay(100);
  ESP.restart();
}

static void handleSerial()
{
  while (Serial.available())
  {
    int c = Serial.read();
    if (c == 'r') printReport();
    if (c == 'x') fullReset();
  }
}

static void splash(const char *msg)
{
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE);
  gfx->setTextSize(3);
  gfx->setCursor(8, 100);
  gfx->print("KUYRUK TESTI");
  gfx->setTextSize(2);
  gfx->setCursor(8, 140);
  gfx->print(msg);
  gfx->flush();
}

static void saveBootResult()
{
  if (bootMask) nFail++;
  else nPass++;
  for (int k = 0; k < K_COUNT; k++)
    if (bootMask & (1 << k))
    {
      nKind[k]++;
      prefs.putUInt(kKindKey[k], nKind[k]);
    }
  nTorn += rec.tornTails;
  prefs.putUInt("pass", nPass);
  prefs.putUInt("fail", nFail);
  prefs.putUInt("torn", nTorn);
  HistEntry e = {bootId, bootMask, (uint8_t)rec.tornTails, (uint16_t)rec.unacked};
  pushHist(e);
}

void setup()
{
  // The NS4168 has no enable pin; leave its I2S lines floating and it amplifies the QSPI noise.
  const uint8_t parked[] = {2, 41, 42};
  for (uint8_t p : parked)
  {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }

  Serial.setTxBufferSize(4096);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0); // never block when no host is attached

  if (gfx->begin())
  {
    gfx->fillScreen(BLACK);
    pinMode(GFX_BL, OUTPUT);
    digitalWrite(GFX_BL, HIGH);
    splash("kontrol ediliyor...");
  }

  prefs.begin("qtest2", false);
  bool first = !prefs.getBool("init", false);
  if (first) prefs.clear();
  loadTotals();

  nBoots++;
  prefs.putUInt("boots", nBoots);
  bootId = nBoots;

  bootMask = 0;
  memset(&rec, 0, sizeof(rec));
  if (!queue_init())
  {
    bootMask |= 1 << K_PART;
    writerStopped = true;
    stopReason = "PART";
  }
  else
  {
    if (first)
    {
      splash("bolum siliniyor...");
      queue_erase_all();
      prefs.putBool("init", true);
      ckReset();
    }

    rec = queue_recover();
    if (rec.corrupt) bootMask |= 1 << K_CORRUPT;
    if (rec.cursorBad) bootMask |= 1 << K_CURSOR;
    if (rec.gap) bootMask |= 1 << K_GAP;

    // The test never acks the newest record, so it must still be there and not older than the checkpoint.
    if (prefs.getBool("ckValid", false))
    {
      uint32_t ckBoot = prefs.getUInt("ckBoot", 0), ckSeq = prefs.getUInt("ckSeq", 0);
      bool newestOk = rec.hasNewest && (rec.newestBoot > ckBoot || (rec.newestBoot == ckBoot && rec.newestSeq >= ckSeq));
      if (!newestOk) bootMask |= 1 << K_LOST;
    }

    if (bootMask & ((1 << K_CORRUPT) | (1 << K_CURSOR) | (1 << K_GAP)))
    {
      // Start the next boot from a clean queue; the evidence stays in the NVS counters.
      uint32_t torn = rec.tornTails, dead = rec.deadSlots, ms = rec.recoveryMs;
      splash("bolum siliniyor...");
      queue_erase_all();
      ckReset();
      rec = queue_recover();
      rec.tornTails = torn;
      rec.deadSlots = dead;
      rec.recoveryMs = ms;
    }
  }

  saveBootResult(); // before the writer starts

  nextWriteMs = lastFlushMs = millis();
  lastDrawMs = 0;
}

static void flushNvs(uint32_t now)
{
  lastFlushMs = now;
  if (maxUs > nMaxUs)
  {
    nMaxUs = maxUs;
    prefs.putUInt("maxUs", nMaxUs);
  }
  if (pendingOver5)
  {
    nOver5 += pendingOver5;
    pendingOver5 = 0;
    prefs.putUInt("over5", nOver5);
  }
  if (pendingOver50)
  {
    nOver50 += pendingOver50;
    pendingOver50 = 0;
    prefs.putUInt("over50", nOver50);
  }
}

static void stopWriter(const char *why)
{
  writerStopped = true;
  stopReason = why;
  flushNvs(millis());
}

static void doWrite()
{
  QueueRecord r;
  memset(&r, 0, sizeof(r));
  r.bootId = bootId;
  r.seq = lastSeq + 1;
  r.uptimeMs = millis();
  r.uidLen = 7;
  for (int i = 0; i < 7; i++) r.uid[i] = (uint8_t)(r.seq * 31 + i);

  uint32_t t0 = micros();
  QueueResult res = queue_append(r);
  uint32_t dt = micros() - t0;
  if (res != Q_OK)
  {
    stopWriter(res == Q_FULL ? "KUYRUK DOLU" : "YAZMA HATASI");
    return;
  }
  lastSeq = r.seq;
  writes++;
  sumUs += dt;
  if (dt > maxUs) maxUs = dt;
  if (dt > kOver5Us) pendingOver5++;
  if (dt > kOver50Us) pendingOver50++;

  if (++sinceCk >= kCheckpointEvery)
  {
    sinceCk = 0;
    ckSave(bootId, lastSeq);
  }

  if (queue_unacked() > kAckThreshold)
  {
    uint32_t n = queue_unacked() - 1; // never ack the newest record
    if (n > kAckBatch) n = kAckBatch;
    uint32_t recUs = 0;
    t0 = micros();
    int done = queue_ack(n, &recUs);
    dt = micros() - t0;
    if (done < 0)
    {
      stopWriter("ACK HATASI");
      return;
    }
    acks++;
    if (done == (int)kAckBatch && dt > ackBatchMaxUs) ackBatchMaxUs = dt;
    if (recUs > ackRecMaxUs) ackRecMaxUs = recUs;
  }
}

void loop()
{
  uint32_t now = millis();
  handleSerial();

  if (!writerStopped && (int32_t)(now - nextWriteMs) >= 0)
  {
    nextWriteMs += kWriteIntervalMs;
    if ((int32_t)(now - nextWriteMs) > 0) nextWriteMs = now + kWriteIntervalMs;
    doWrite();
  }

  if (now - lastFlushMs >= kNvsFlushMs) flushNvs(now);

  bool idle = writerStopped || (int32_t)(nextWriteMs - now) > 15;

  if (idle)
  {
    uint32_t eraseUs = 0;
    int e = queue_maintain(&eraseUs);
    if (e > 0)
    {
      erases++;
      if (eraseUs > eraseMaxUs) eraseMaxUs = eraseUs;
    }
  }

  if (now - lastDrawMs >= kRedrawMs && idle)
  {
    lastDrawMs = now;
    draw();
  }
  delay(1);
}
