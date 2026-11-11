// See nfc.h for the wiring table.
#include "nfc.h"
#include "pn532.h"
#include "tone.h"
#include <Wire.h>

#define NFC_SDA 17
#define NFC_SCL 18
#define NFC_HZ 100000
#define GONE_MS 500     // same UID unseen this long -> card removed
#define RETRY_MS 2000   // re-probe interval while the PN532 is missing
#define QUICK_RETRIES 3 // the first PN532 command after power-up sometimes drops: retry fast first
#define MAX_FAILS 5     // consecutive I2C failures before the chip counts as lost

static Pn532 pn(Wire1);
static QueueHandle_t s_events;
static NfcEvent s_ev; // task-owned scratch, too big for the stack
static NfcCard &card = s_ev.card;

struct Req
{
  DateTime dt;
};
static QueueHandle_t s_req;
static uint32_t s_lastClock;
static int s_fails;

struct Target
{
  uint8_t atqa[2];
  uint8_t sak;
  uint8_t uid[10];
  uint8_t uidLen;
};

// Per-window statistics, printed every 5 s and reset (nfc task only).
struct Stats
{
  uint32_t polls, cards, ok, write, noack, timeout, frame, app, big;
};
static Stats s_st;
static int s_lastListAErr;

// ------------------------------------------------------------ PN532 calls --

static int cmd(const uint8_t *c, size_t n, uint8_t *r, size_t rmax, size_t *rlen, uint32_t to)
{
  int e = pn.command(c, n, r, rmax, rlen, to);
  switch (e)
  {
  case PN_OK: s_st.ok++; break;
  case PN_ERR_WRITE: s_st.write++; break;
  case PN_ERR_NOACK: s_st.noack++; break;
  case PN_ERR_TIMEOUT: s_st.timeout++; break;
  case PN_ERR_FRAME: s_st.frame++; break;
  case PN_ERR_APP: s_st.app++; break;
  case PN_ERR_BIG: s_st.big++; break;
  }
  if (e == PN_ERR_WRITE || e == PN_ERR_NOACK || e == PN_ERR_TIMEOUT) s_fails++;
  else s_fails = 0;
  return e;
}

static bool rfField(bool on)
{
  uint8_t c[] = {0x32, 0x01, (uint8_t)(on ? 1 : 0)};
  uint8_t r[4];
  size_t rl;
  return cmd(c, sizeof(c), r, sizeof(r), &rl, 50) == PN_OK;
}

// Power-cycles the field so every card falls back to idle and can be listed again.
static void fieldCycle()
{
  rfField(false);
  delay(8);
  rfField(true);
}

static void releaseAll()
{
  uint8_t c[] = {0x52, 0x00};
  uint8_t r[4];
  size_t rl;
  cmd(c, sizeof(c), r, sizeof(r), &rl, 50);
}

static bool listA(Target &t)
{
  static const uint8_t c[] = {0x4A, 0x01, 0x00};
  uint8_t r[80];
  size_t rl = 0;
  int e = cmd(c, sizeof(c), r, sizeof(r), &rl, 150);
  s_st.polls++;
  if (e != s_lastListAErr)
  {
    if (e != PN_OK) Serial.printf("nfc: listA hata %d\n", e);
    s_lastListAErr = e;
  }
  if (e != PN_OK || rl < 7 || r[0] == 0) return false;
  memset(&t, 0, sizeof(t));
  size_t p = 2; // NbTg, Tg
  t.atqa[0] = r[p++];
  t.atqa[1] = r[p++];
  t.sak = r[p++];
  uint8_t idl = r[p++];
  if (idl > sizeof(t.uid) || p + idl > rl) return false;
  memcpy(t.uid, r + p, idl);
  t.uidLen = idl;
  return true;
}

// ----------------------------------------------------------------- helpers --

static void post(NfcEventType type)
{
  s_ev.type = type;
  xQueueSend(s_events, &s_ev, pdMS_TO_TICKS(100));
}

// I2C bus clear (NXP UM10204 3.1.16). Call only while Wire1 is not started. Returns true when the bus is free.
// logAlways: print a line even if the bus was already free (boot); otherwise only when it was stuck.
static bool busClear(bool logAlways)
{
  pinMode(NFC_SDA, INPUT_PULLUP);
  pinMode(NFC_SCL, INPUT_PULLUP);
  delayMicroseconds(10);
  int sda0 = digitalRead(NFC_SDA);
  int scl0 = digitalRead(NFC_SCL);
  if (sda0 && scl0)
  {
    if (logAlways) Serial.println("nfc: hat SDA=1 SCL=1 (serbest)");
    return true;
  }
  if (!scl0)
  {
    Serial.printf("nfc: hat SDA=%d SCL=0 (kurtarilamaz)\n", sda0);
    pinMode(NFC_SDA, INPUT);
    pinMode(NFC_SCL, INPUT);
    return false;
  }

  int pulses = 0;
  pinMode(NFC_SCL, OUTPUT_OPEN_DRAIN);
  digitalWrite(NFC_SCL, HIGH);
  while (pulses < 9 && !digitalRead(NFC_SDA))
  {
    digitalWrite(NFC_SCL, LOW);
    delayMicroseconds(5);
    digitalWrite(NFC_SCL, HIGH);
    delayMicroseconds(5);
    pulses++;
  }
  // STOP: SDA low -> high while SCL is high
  pinMode(NFC_SDA, OUTPUT_OPEN_DRAIN);
  digitalWrite(NFC_SDA, LOW);
  digitalWrite(NFC_SCL, HIGH);
  delayMicroseconds(5);
  digitalWrite(NFC_SDA, HIGH);
  delayMicroseconds(5);
  pinMode(NFC_SDA, INPUT_PULLUP);
  pinMode(NFC_SCL, INPUT_PULLUP);
  delayMicroseconds(10);
  int sda1 = digitalRead(NFC_SDA);
  bool busFree = sda1 && digitalRead(NFC_SCL);
  Serial.printf("nfc: hat SDA=%d SCL=%d -> %d darbe -> SDA=%d (%s)\n", sda0, scl0, pulses, sda1,
                busFree ? "kurtarildi" : "KURTARILAMADI");
  return busFree;
}

// Wire1 owner (nfc task) only: restart the bus after clearing it.
static void recoverBus()
{
  Wire1.end();
  busClear(false);
  Wire1.begin(NFC_SDA, NFC_SCL, NFC_HZ);
  Wire1.setTimeOut(100);
}

static void scanBus(char *out, size_t cap)
{
  out[0] = 0;
  size_t o = 0;
  int n = 0;
  static const uint8_t addrs[] = {0x24, 0x57, 0x68}; // PN532, 24C32, DS3231
  for (uint8_t a : addrs)
  {
    Wire1.beginTransmission(a);
    if (Wire1.endTransmission() == 0)
    {
      o += snprintf(out + o, cap - o, n ? " 0x%02X" : "0x%02X", a);
      n++;
    }
  }
  if (!n) snprintf(out, cap, "(bos)");
}

static bool s_rtcValid; // from the last once-a-second poll

// Fills the CLOCK fields of s_ev from one DS3231 read.
static RtcSnap pollRtc()
{
  RtcSnap s;
  bool ok = rtc_snapshot(s);
  s_ev.rtcFound = ok;
  s_ev.rtcOsf = ok && s.osf;
  s_ev.rtcValid = ok && !s.osf && s.timeOk;
  s_ev.rtcSecs = s_ev.rtcValid ? rtc_to_secs(s.dt) : 0;
  s_ev.rtcTemp = s.tempCenti;
  s_rtcValid = s_ev.rtcValid;
  return s;
}

static void handleRequest(const Req &rq)
{
  if (rtc_set(rq.dt))
    Serial.printf("rtc: ayarlandi %04u-%02u-%02u %02u:%02u:%02u\n", (unsigned)rq.dt.year, (unsigned)rq.dt.month,
                  (unsigned)rq.dt.day, (unsigned)rq.dt.hour, (unsigned)rq.dt.minute, (unsigned)rq.dt.second);
  else Serial.println("rtc: HATA saat yazilamadi (DS3231 yok?)");
  pollRtc();
  post(NFC_EV_CLOCK);
  s_lastClock = millis();
}

// Requests and the once-a-second clock poll run between PN532 polls.
static void service()
{
  Req rq;
  while (xQueueReceive(s_req, &rq, 0) == pdTRUE) handleRequest(rq);
  uint32_t now = millis();
  if (now - s_lastClock >= 1000)
  {
    s_lastClock = now;
    pollRtc();
    post(NFC_EV_CLOCK);
  }
}

static bool bringUp()
{
  char scan[40];
  scanBus(scan, sizeof(scan));
  snprintf(s_ev.scan, sizeof(s_ev.scan), "Wire1: %s", scan);

  s_ev.found = false;
  s_ev.fw[0] = 0;
  if (pn.present())
  {
    static const uint8_t fwc[] = {0x02};
    uint8_t r[8];
    size_t rl = 0;
    if (pn.command(fwc, 1, r, sizeof(r), &rl, 100) == PN_OK && rl >= 4)
    {
      static const uint8_t sam[] = {0x14, 0x01, 0x14, 0x01};
      // MxRtyPassiveActivation = 2: InListPassiveTarget returns on its own when nothing is there.
      static const uint8_t rty[] = {0x32, 0x05, 0xFF, 0x01, 0x02};
      size_t l2;
      uint8_t t[4];
      if (pn.command(sam, sizeof(sam), t, sizeof(t), &l2, 100) == PN_OK &&
          pn.command(rty, sizeof(rty), t, sizeof(t), &l2, 100) == PN_OK)
      {
        snprintf(s_ev.fw, sizeof(s_ev.fw), "PN5%02X v%u.%u (IC 0x%02X)", r[0], r[1], r[2], r[0]);
        s_ev.found = true;
      }
    }
  }
  return s_ev.found;
}

static void onCard(const Target &t, uint32_t now, uint32_t seq)
{
  memset(&card, 0, sizeof(card));
  card.seq = seq;
  card.atMs = now;
  card.uidLen = t.uidLen;
  memcpy(card.uid, t.uid, t.uidLen);
  memcpy(card.atqa, t.atqa, 2);
  card.sak = t.sak;
  card.randomUid = t.uidLen == 4 && t.uid[0] == 0x08; // PRD 6.4.1
  for (uint8_t i = 0; i < t.uidLen; i++) snprintf(card.uidHex + i * 2, 3, "%02X", t.uid[i]);

  RtcSnap snap;
  if (s_rtcValid && rtc_snapshot(snap) && snap.timeOk && !snap.osf)
  {
    card.hasTime = true;
    card.rtcSecs = rtc_to_secs(snap.dt);
  }
  tone_play(card.randomUid ? TONE_ERR : TONE_READ);
  Serial.printf("nfc: kart #%u uid=%s sak=%02X atqa=%02X%02X%s\n", (unsigned)seq, card.uidHex, card.sak,
                card.atqa[0], card.atqa[1], card.randomUid ? " (rastgele uid)" : "");
  post(NFC_EV_CARD);
}

static void nfc_task(void *)
{
  Wire1.setBufferSize(320);
  busClear(true);
  Wire1.begin(NFC_SDA, NFC_SCL, NFC_HZ);
  Wire1.setTimeOut(100); // PN532 stretches the clock

  bool up = false;
  bool firstReport = true;
  bool lastFound = false;
  char lastScan[48] = "";
  bool present = false;
  uint8_t curKey[10];
  uint8_t curKeyLen = 0;
  uint32_t lastSeen = 0, reads = 0, lastStat = millis();
  int quickTries = 0;

  for (;;)
  {
    service();
    if (!up)
    {
      up = bringUp();
      if (firstReport || up != lastFound || strcmp(lastScan, s_ev.scan) != 0)
      {
        Serial.printf("nfc: %s | PN532 %s %s\n", s_ev.scan, up ? "bulundu" : "YOK", s_ev.fw);
        post(NFC_EV_STATUS);
        firstReport = false;
        lastFound = up;
        strcpy(lastScan, s_ev.scan);
      }
      s_fails = 0;
      if (!up)
      {
        recoverBus();
        uint32_t waitMs = quickTries++ < QUICK_RETRIES ? 200 : RETRY_MS;
        for (uint32_t i = 0; i < waitMs / 100; i++) // keep the clock and requests alive meanwhile
        {
          vTaskDelay(pdMS_TO_TICKS(100));
          service();
        }
        continue;
      }
      quickTries = 0;
    }

    uint32_t now = millis();
    Target t;
    bool a = listA(t);

    if (s_fails >= MAX_FAILS)
    {
      up = false;
      present = false;
      s_ev.found = false;
      s_ev.fw[0] = 0;
      snprintf(s_ev.scan, sizeof(s_ev.scan), "Wire1: ?");
      Serial.println("nfc: PN532 yanit vermiyor, yeniden deneniyor");
      post(NFC_EV_STATUS);
      lastFound = false;
      recoverBus();
      continue;
    }

    if (now - lastStat >= 5000)
    {
      Serial.printf("nfc: stat yoklama=%u kart=%u ok=%u write=%u noack=%u timeout=%u frame=%u app=%u big=%u fails=%d stack=%u\n",
                    (unsigned)s_st.polls, (unsigned)s_st.cards, (unsigned)s_st.ok, (unsigned)s_st.write,
                    (unsigned)s_st.noack, (unsigned)s_st.timeout, (unsigned)s_st.frame, (unsigned)s_st.app,
                    (unsigned)s_st.big, s_fails, (unsigned)uxTaskGetStackHighWaterMark(NULL));
      memset(&s_st, 0, sizeof(s_st));
      lastStat = now;
    }

    if (a)
    {
      s_st.cards++;
      bool same = present && t.uidLen == curKeyLen && memcmp(t.uid, curKey, t.uidLen) == 0;
      lastSeen = now;
      if (!same)
      {
        memcpy(curKey, t.uid, t.uidLen);
        curKeyLen = t.uidLen;
        present = true;
        onCard(t, now, ++reads);
      }
      releaseAll();
      fieldCycle();
    }
    else if (present && now - lastSeen > GONE_MS)
    {
      present = false;
      Serial.println("nfc: kart kalkti");
      post(NFC_EV_REMOVED);
    }

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

bool nfc_request_settime(const DateTime &dt)
{
  Req rq = {dt};
  return s_req && xQueueSend(s_req, &rq, 0) == pdTRUE;
}

void nfc_start(QueueHandle_t events)
{
  s_events = events;
  s_req = xQueueCreate(4, sizeof(Req));
  xTaskCreatePinnedToCore(nfc_task, "nfc", 8192, NULL, 2, NULL, 0);
}
