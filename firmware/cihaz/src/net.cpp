#include "net.h"
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include "timekeeper.h"
#include "url.h"
#include "version.h"

// The ESP-IDF certificate bundle linked into mbedtls (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE).
extern const uint8_t s_bundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t s_bundleEnd[] asm("_binary_x509_crt_bundle_end");
#define BUNDLE_SIZE ((size_t)(s_bundleEnd - s_bundleStart))

#define PING_MS 15000
#define PONG_TIMEOUT_MS 10000
#define ATTEMPT_TIMEOUT_MS 20000
#define STABLE_MS 60000 // connected this long: the backoff counter resets
#define SHORT_SESSION_MS 10000
#define SHORT_SESSION_WAIT_MS 30000
#define MAX_TEXT 6144
#define REPLACED_WAIT_MS 30000    // close code 4409
#define PROTOCOL_RETRY_MS 600000  // close code 4426

static QueueHandle_t s_events;
static QueueHandle_t s_cmds;

// ---- status shared with the main loop ------------------------------------------
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static NetStatus s_status;
static volatile bool s_wifiLostFlag;
static volatile bool s_gotIpFlag;

NetStatus net_status()
{
  NetStatus s;
  portENTER_CRITICAL(&s_mux);
  s = s_status;
  portEXIT_CRITICAL(&s_mux);
  return s;
}

static void setStatus(bool wifiUp, int rssi, const char *ip, bool wsUp)
{
  portENTER_CRITICAL(&s_mux);
  s_status.wifiUp = wifiUp;
  s_status.rssi = rssi;
  if (ip) snprintf(s_status.ip, sizeof(s_status.ip), "%s", ip);
  s_status.wsUp = wsUp;
  portEXIT_CRITICAL(&s_mux);
}

static uint32_t s_wsConnects; // WStype_CONNECTED count of the main session since boot (under s_mux)

static void setWsUp(bool up)
{
  portENTER_CRITICAL(&s_mux);
  s_status.wsUp = up;
  portEXIT_CRITICAL(&s_mux);
}

uint32_t net_ws_reconnects()
{
  portENTER_CRITICAL(&s_mux);
  uint32_t n = s_wsConnects > 0 ? s_wsConnects - 1 : 0;
  portEXIT_CRITICAL(&s_mux);
  return n;
}

// ---- scan results (filled by the net task, copied out by the main loop) ----------
#define SCAN_MAX 24
static NetScanItem s_scanItems[SCAN_MAX];
static int s_scanCount;

int net_scan_results(NetScanItem *out, int max)
{
  portENTER_CRITICAL(&s_mux);
  int n = s_scanCount < max ? s_scanCount : max;
  memcpy(out, s_scanItems, sizeof(NetScanItem) * n);
  portEXIT_CRITICAL(&s_mux);
  return n;
}

// ---- commands -------------------------------------------------------------------
enum NetCmdType : uint8_t
{
  NC_WIFI,
  NC_WS_START,
  NC_WS_STOP,
  NC_SEND,
  NC_PAIR,
  NC_WSTEST,
  NC_WIFI_TRY,
  NC_SCAN
};

struct NetCmd
{
  NetCmdType type;
  char *a, *b, *c, *d;
};

static bool enqueue(NetCmdType t, const char *a = nullptr, const char *b = nullptr, const char *c = nullptr,
                    const char *d = nullptr)
{
  if (!s_cmds) return false;
  NetCmd cmd = {t, a ? strdup(a) : nullptr, b ? strdup(b) : nullptr, c ? strdup(c) : nullptr, d ? strdup(d) : nullptr};
  if (xQueueSend(s_cmds, &cmd, 0) == pdTRUE) return true;
  free(cmd.a);
  free(cmd.b);
  free(cmd.c);
  free(cmd.d);
  return false;
}

bool net_wifi(const char *ssid, const char *pass) { return enqueue(NC_WIFI, ssid, pass ? pass : ""); }
bool net_wifi_try(const char *ssid, const char *pass) { return enqueue(NC_WIFI_TRY, ssid, pass ? pass : ""); }
bool net_scan_start() { return enqueue(NC_SCAN); }
bool net_ws_start(const char *url, const char *token) { return enqueue(NC_WS_START, url, token); }
bool net_ws_stop() { return enqueue(NC_WS_STOP); }
bool net_send(const char *text) { return enqueue(NC_SEND, text); }
bool net_pair(const char *serverBase, const char *code, const char *mac, const char *fw)
{
  return enqueue(NC_PAIR, serverBase, code, mac, fw);
}
bool net_wstest(const char *url) { return enqueue(NC_WSTEST, url); }

static void post(NetEventType type, int v = 0, uint32_t ms = 0, uint32_t aux = 0, char *text = nullptr)
{
  NetEvent ev = {type, v, ms, aux, text};
  if (xQueueSend(s_events, &ev, pdMS_TO_TICKS(200)) != pdTRUE)
  {
    Serial.printf("net: olay kuyrugu dolu, %d atildi\n", (int)type);
    free(text);
  }
}

// ---- WebSocket client with a peek at the library internals -----------------------
class Wsc : public WebSocketsClient
{
public:
  bool notConnected() const { return _client.status == WSC_NOT_CONNECTED; }
  uint16_t closeCode() const { return _client.closeCode; } // local patch, see lib/WebSockets/PATCHES.md
  void tlsError(char *buf, size_t cap)
  {
    buf[0] = 0;
    if (_client.ssl) _client.ssl->lastError(buf, cap);
  }
  // library leaves lastPing at 0 on connect, so the first loop can fake a pong timeout; restart the heartbeat clock here (first ping after PING_MS)
  void heartbeatArm() { _client.lastPing = millis(); _client.pongReceived = true; _client.pongTimeoutCount = 0; }
};

static void beginWs(Wsc &ws, const UrlParts &u, const char *token)
{
  ws.setReconnectInterval(0); // we run our own backoff; the first loop() of a fresh object connects at once
  if (u.tls)
  {
    // The bundle must be passed explicitly: with none the library falls back to setInsecure().
    ws.beginSslWithBundle(u.host, u.port, u.path, s_bundleStart, BUNDLE_SIZE, "");
  }
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  else
  {
    ws.begin(u.host, u.port, u.path, "");
  }
#endif
  if (token)
  {
    char h[160];
    snprintf(h, sizeof(h), "Authorization: Bearer %s", token); // also replaces the default "Origin: file://"
    ws.setExtraHeaders(h);
  }
}

// ---- the session -----------------------------------------------------------------
static const uint8_t BACKOFF_S[] = {1, 2, 4, 8, 16, 30};

static struct
{
  Wsc *ws;
  bool wanted;
  char url[128];
  char token[96];
  UrlParts u;
  uint32_t nextAttempt;
  uint8_t backoff;
  bool up;
  uint32_t upSince;
  uint32_t attemptStart;
  bool down; // set by the event callback
  WsDown reason;
  uint32_t httpCode;
  bool hold; // nextAttempt is a contract pause (4409 / 4426): a WiFi reconnect must not cut it short
} S;

static void onWsEvent(WStype_t type, uint8_t *payload, size_t length)
{
  switch (type)
  {
  case WStype_CONNECTED:
    if (S.ws) S.ws->heartbeatArm();
    S.up = true;
    S.upSince = millis();
    s_wifiLostFlag = false;
    portENTER_CRITICAL(&s_mux);
    s_wsConnects++;
    portEXIT_CRITICAL(&s_mux);
    setWsUp(true);
    post(NE_WS_UP);
    break;
  case WStype_DISCONNECTED:
    Serial.printf("ws: kopma sebebi \"%.*s\"\n", (int)length, payload ? (const char *)payload : "");
    if (S.ws) S.ws->setReconnectInterval(0xFFFFFFFFUL); // object is deleted by endAttempt; stop the library reconnecting inside this loop()
    S.down = true;
    S.reason = WD_LOST;
    S.httpCode = 0;
    if (payload && length)
    {
      // The library reports a refused handshake as "HTTP <status>"; nothing else carries a reason.
      const char *p = strstr((const char *)payload, "HTTP ");
      if (p)
      {
        S.httpCode = (uint32_t)atoi(p + 5);
        S.reason = S.httpCode == 401 ? WD_UNAUTHORIZED : WD_HTTP;
      }
    }
    if (S.reason == WD_LOST && S.ws)
    {
      uint16_t code = S.ws->closeCode();
      if (code) Serial.printf("ws: kapatma kodu %u\n", (unsigned)code);
      if (code == 4409) S.reason = WD_REPLACED;
      else if (code == 4426) S.reason = WD_PROTOCOL;
    }
    break;
  case WStype_TEXT:
    if (length > MAX_TEXT)
    {
      Serial.printf("ws: %u bayt cerceve atildi\n", (unsigned)length);
    }
    else
    {
      char *t = (char *)malloc(length + 1);
      if (!t) break;
      memcpy(t, payload, length);
      t[length] = 0;
      post(NE_WS_TEXT, 0, 0, 0, t);
    }
    break;
  case WStype_BIN:
  case WStype_FRAGMENT_TEXT_START:
  case WStype_FRAGMENT_BIN_START:
    Serial.println("ws: metin disi / parcali cerceve yoksayildi");
    break;
  default:
    break;
  }
}

static uint32_t jitter(uint32_t ms)
{
  return (uint32_t)((uint64_t)ms * (800 + esp_random() % 401) / 1000); // +-20 %
}

static void endAttempt(WsDown reason, uint32_t httpCode, const char *why)
{
  bool wasUp = S.up;
  uint32_t ms = wasUp ? millis() - S.upSince : 0;
  delete S.ws;
  S.ws = nullptr;
  S.up = false;
  S.down = false;
  setWsUp(false);
  post(NE_WS_DOWN, reason, ms, httpCode);

  if (reason == WD_UNAUTHORIZED)
  {
    S.wanted = false;
    Serial.println("ws: HTTP 401, token gecersiz, yeniden denenmeyecek");
    return;
  }
  uint32_t wait;
  S.hold = false;
  if (reason == WD_PROTOCOL || reason == WD_REPLACED)
  {
    wait = reason == WD_PROTOCOL ? PROTOCOL_RETRY_MS : REPLACED_WAIT_MS;
    S.hold = true;
  }
  else
  {
    wait = jitter(BACKOFF_S[S.backoff] * 1000u);
    if (S.backoff < sizeof(BACKOFF_S) - 1) S.backoff++;
    // Fallback for a close code that did not arrive: a session that dies within seconds is treated
    // like 4409 "replaced by another connection" and waits 30 s before the next attempt.
    if (wasUp && ms < SHORT_SESSION_MS && wait < SHORT_SESSION_WAIT_MS) wait = SHORT_SESSION_WAIT_MS;
  }
  S.nextAttempt = millis() + wait;
  Serial.printf("ws: kapandi (%s), %u ms sonra tekrar, oturum %u ms\n", why, (unsigned)wait, (unsigned)ms);
}

static void startAttempt()
{
  Serial.printf("ws: baglaniyor %s://%s:%u%s\n", S.u.tls ? "wss" : "ws", S.u.host, (unsigned)S.u.port, S.u.path);
  S.ws = new Wsc();
  S.up = false;
  S.down = false;
  S.attemptStart = millis();
  beginWs(*S.ws, S.u, S.token);
  S.ws->onEvent(onWsEvent);
  S.ws->enableHeartbeat(PING_MS, PONG_TIMEOUT_MS, 1);
}

static void pumpWs()
{
  S.ws->loop();
  if (S.down)
  {
    if (S.reason == WD_UNAUTHORIZED) endAttempt(WD_UNAUTHORIZED, 401, "el sikisma 401");
    else if (S.up) endAttempt(S.reason, S.httpCode, "baglanti koptu");
    else endAttempt(S.reason, S.httpCode, "el sikisma reddedildi");
    return;
  }
  if (s_wifiLostFlag && S.up)
  {
    s_wifiLostFlag = false;
    endAttempt(WD_LOST, 0, "wifi koptu");
    return;
  }
  if (!S.up)
  {
    if (S.ws->notConnected()) // right after a connect try: TCP or TLS failed
    {
      char err[100];
      S.ws->tlsError(err, sizeof(err));
      Serial.printf("ws: baglanti kurulamadi%s%s\n", err[0] ? ", TLS: " : "", err);
      endAttempt(WD_CONNECT_FAIL, 0, "baglanti kurulamadi");
    }
    else if (millis() - S.attemptStart > ATTEMPT_TIMEOUT_MS)
    {
      endAttempt(WD_TIMEOUT, 0, "zaman asimi");
    }
    return;
  }
  if (S.backoff && millis() - S.upSince >= STABLE_MS)
  {
    S.backoff = 0;
    Serial.println("ws: 60 sn kesintisiz, geri cekilme sifirlandi");
  }
}

// ---- pairing ---------------------------------------------------------------------
static void doPair(const NetCmd &c)
{
  UrlParts u;
  if (!url_parse(c.a, u) || u.ws || !url_policy_ok(u))
  {
    post(NE_PAIR, -1, 0, 0, strdup("sunucu adresi gecersiz"));
    return;
  }
  char url[160];
  snprintf(url, sizeof(url), "%s://%s:%u/api/device/v1/pair", u.tls ? "https" : "http", u.host, (unsigned)u.port);
  char body[200];
  snprintf(body, sizeof(body), "{\"code\":\"%s\",\"hardware\":{\"model\":\"%s\",\"mac\":\"%s\",\"fw\":\"%s\"}}", c.b,
           HW_MODEL, c.c, c.d);

  HTTPClient http;
  NetworkClientSecure secure;
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  NetworkClient plain;
#endif
  bool began = false;
  if (u.tls)
  {
    secure.setCACertBundle(s_bundleStart, BUNDLE_SIZE);
    began = http.begin(secure, url);
  }
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  else
  {
    began = http.begin(plain, url);
  }
#endif
  if (!began)
  {
    post(NE_PAIR, -1, 0, 0, strdup("HTTP istemcisi baslatilamadi"));
    return;
  }
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  http.addHeader("Content-Type", "application/json");
  Serial.printf("pair: POST %s://%s:%u/api/device/v1/pair\n", u.tls ? "https" : "http", u.host, (unsigned)u.port);
  int code = http.POST((uint8_t *)body, strlen(body));
  if (code <= 0)
  {
    char err[100] = "";
    if (u.tls) secure.lastError(err, sizeof(err));
    char msg[200];
    snprintf(msg, sizeof(msg), "%s%s%s", HTTPClient::errorToString(code).c_str(), err[0] ? " / TLS: " : "", err);
    http.end();
    post(NE_PAIR, code, 0, 0, strdup(msg));
    return;
  }
  String resp = http.getSize() > 3000 ? String("") : http.getString();
  http.end();
  post(NE_PAIR, code, 0, 0, strdup(resp.c_str()));
}

// ---- wss test --------------------------------------------------------------------
static void doWsTest(const char *urlStr)
{
  UrlParts u;
  if (!url_parse(urlStr, u) || !u.ws || !url_policy_ok(u))
  {
    Serial.println("wsstest: adres gecersiz (wss://host[:port][/yol] bekleniyor)");
    return;
  }
  uint32_t heapBefore = ESP.getFreeHeap();
  uint32_t t0 = millis();
  Wsc *ws = new Wsc();
  bool up = false, down = false, echoed = false;
  uint32_t hsMs = 0, echoMs = 0;
  char sent[40];
  snprintf(sent, sizeof(sent), "personel-takip-test-%u", (unsigned)millis());
  beginWs(*ws, u, nullptr);
  ws->onEvent([&](WStype_t type, uint8_t *payload, size_t length) {
    if (type == WStype_CONNECTED)
    {
      up = true;
      hsMs = millis() - t0;
    }
    else if (type == WStype_DISCONNECTED)
    {
      down = true;
    }
    else if (type == WStype_TEXT)
    {
      Serial.printf("wsstest: gelen metin (%u bayt): %.60s\n", (unsigned)length, (const char *)payload);
      if (length == strlen(sent) && memcmp(payload, sent, length) == 0)
      {
        echoed = true;
        echoMs = millis() - t0;
      }
    }
  });
  Serial.printf("wsstest: baglaniyor %s://%s:%u%s, bos heap=%u\n", u.tls ? "wss" : "ws", u.host, (unsigned)u.port,
                u.path, (unsigned)heapBefore);
  bool sentOnce = false, failed = false;
  uint32_t sentAt = 0;
  while (!echoed && !down && !failed && millis() - t0 < 20000)
  {
    ws->loop();
    if (!up && ws->notConnected())
    {
      char err[100];
      ws->tlsError(err, sizeof(err));
      Serial.printf("wsstest: BASARISIZ, baglanti kurulamadi%s%s\n", err[0] ? ", TLS: " : "", err);
      failed = true;
      break;
    }
    if (up && !sentOnce)
    {
      sentOnce = ws->sendTXT(sent);
      sentAt = millis();
    }
    if (sentOnce && millis() - sentAt > 8000) break;
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  uint32_t heapDuring = ESP.getFreeHeap();
  if (echoed)
    Serial.printf("wsstest: TAMAM el sikisma=%u ms, yanki %u ms (toplam), gonderilen=\"%s\"\n", (unsigned)hsMs,
                  (unsigned)echoMs, sent);
  else if (!failed)
    Serial.printf("wsstest: BASARISIZ %s\n", up ? "yanki gelmedi" : (down ? "el sikisma reddedildi" : "zaman asimi"));
  ws->disconnect();
  delete ws;
  vTaskDelay(pdMS_TO_TICKS(100));
  Serial.printf("wsstest: heap once=%u baglanti acikken=%u sonra=%u\n", (unsigned)heapBefore, (unsigned)heapDuring,
                (unsigned)ESP.getFreeHeap());
}

// ---- WiFi / SNTP -----------------------------------------------------------------
static bool s_sntpStarted;

// net_wifi_try(): an attempt that is reported once (NE_WIFI_TRY).
static struct
{
  bool active;
  uint32_t start;
} s_try;
static volatile bool s_discSeen;   // a STA disconnect event arrived (any reason)
static volatile uint32_t s_discMs; // millis() of the last one

#define TRY_IGNORE_MS 1500  // a disconnect event this soon after begin() belongs to the previous link
#define TRY_TIMEOUT_MS 20000

static void onWifiEvent(arduino_event_id_t id, arduino_event_info_t)
{
  if (id == ARDUINO_EVENT_WIFI_STA_GOT_IP) s_gotIpFlag = true;
  else if (id == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
  {
    s_wifiLostFlag = true;
    s_discMs = millis();
    s_discSeen = true;
  }
}

static void tryService()
{
  if (!s_try.active) return;
  uint32_t now = millis();
  bool failed = false;
  if (s_discSeen)
  {
    s_discSeen = false;
    if ((int32_t)(s_discMs - s_try.start) >= TRY_IGNORE_MS) failed = true;
  }
  if (!failed && now - s_try.start > TRY_TIMEOUT_MS) failed = true;
  if (failed)
  {
    s_try.active = false;
    WiFi.disconnect(false);
    Serial.println("wifi: deneme basarisiz");
    post(NE_WIFI_TRY, 0);
  }
}

// ---- scan ------------------------------------------------------------------------
static bool s_scanning;
static uint32_t s_scanStart;
#define SCAN_TIMEOUT_MS 15000

static void scanStart()
{
  WiFi.scanDelete();
  if (WiFi.scanNetworks(true, false) == WIFI_SCAN_FAILED)
  {
    Serial.println("tarama: baslatilamadi");
    post(NE_SCAN, -1);
    return;
  }
  s_scanning = true;
  s_scanStart = millis();
}

static void scanService()
{
  if (!s_scanning) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING)
  {
    if (millis() - s_scanStart > SCAN_TIMEOUT_MS)
    {
      s_scanning = false;
      WiFi.scanDelete();
      post(NE_SCAN, -1);
    }
    return;
  }
  s_scanning = false;
  if (n < 0)
  {
    WiFi.scanDelete();
    post(NE_SCAN, -1);
    return;
  }
  static NetScanItem tmp[SCAN_MAX];
  int cnt = 0;
  for (int i = 0; i < n; i++)
  {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0 || ssid.length() > 32) continue;
    int rssi = WiFi.RSSI(i);
    int dup = -1;
    for (int k = 0; k < cnt; k++)
      if (strcmp(tmp[k].ssid, ssid.c_str()) == 0) { dup = k; break; }
    if (dup >= 0)
    {
      if (rssi > tmp[dup].rssi) tmp[dup].rssi = (int8_t)rssi;
      continue;
    }
    if (cnt >= SCAN_MAX) continue;
    snprintf(tmp[cnt].ssid, sizeof(tmp[cnt].ssid), "%s", ssid.c_str());
    tmp[cnt].rssi = (int8_t)(rssi < -127 ? -127 : rssi);
    tmp[cnt].secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    cnt++;
  }
  WiFi.scanDelete();
  for (int i = 1; i < cnt; i++) // strongest first
  {
    NetScanItem v = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j].rssi < v.rssi)
    {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = v;
  }
  portENTER_CRITICAL(&s_mux);
  memcpy(s_scanItems, tmp, sizeof(NetScanItem) * cnt);
  s_scanCount = cnt;
  portEXIT_CRITICAL(&s_mux);
  Serial.printf("tarama: %d ag bulundu (%d benzersiz)\n", n, cnt);
  post(NE_SCAN, cnt);
}

static void sntpCb(struct timeval *) { time_note_ntp(); }

static void wifiService()
{
  static uint32_t lastRssi;
  if (s_gotIpFlag)
  {
    s_gotIpFlag = false;
    String ip = WiFi.localIP().toString();
    setStatus(true, WiFi.RSSI(), ip.c_str(), net_status().wsUp);
    Serial.printf("wifi: baglandi ip=%s rssi=%d\n", ip.c_str(), WiFi.RSSI());
    if (!s_sntpStarted)
    {
      s_sntpStarted = true;
      sntp_set_time_sync_notification_cb(sntpCb);
      configTzTime(TZ_ISTANBUL, "pool.ntp.org");
    }
    if (!S.hold) S.nextAttempt = millis(); // wifi is back: do not sit out an old backoff
    if (s_try.active)
    {
      s_try.active = false;
      post(NE_WIFI_TRY, 1);
    }
  }
  if (WiFi.status() != WL_CONNECTED)
  {
    if (net_status().wifiUp)
    {
      setStatus(false, 0, "", net_status().wsUp);
      Serial.println("wifi: baglanti yok");
    }
    return;
  }
  if (millis() - lastRssi > 2000)
  {
    lastRssi = millis();
    setStatus(true, WiFi.RSSI(), nullptr, net_status().wsUp);
  }
}

static void handleCmd(NetCmd &c)
{
  switch (c.type)
  {
  case NC_WIFI:
    s_try.active = false;
    WiFi.disconnect(false);
    setStatus(false, 0, "", net_status().wsUp);
    if (c.a && c.a[0])
    {
      Serial.printf("wifi: \"%s\" agina baglaniliyor\n", c.a);
      WiFi.begin(c.a, c.b && c.b[0] ? c.b : nullptr);
    }
    break;
  case NC_WIFI_TRY:
    WiFi.disconnect(false);
    setStatus(false, 0, "", net_status().wsUp);
    if (c.a && c.a[0])
    {
      Serial.printf("wifi: \"%s\" agina baglaniliyor (kurulum)\n", c.a);
      s_discSeen = false;
      s_try.active = true;
      s_try.start = millis();
      WiFi.begin(c.a, c.b && c.b[0] ? c.b : nullptr);
    }
    break;
  case NC_SCAN:
    scanStart();
    break;
  case NC_WS_START:
    if (S.ws) endAttempt(WD_LOST, 0, "yeniden baslatma");
    snprintf(S.url, sizeof(S.url), "%s", c.a);
    snprintf(S.token, sizeof(S.token), "%s", c.b);
    if (url_parse(S.url, S.u) && S.u.ws && url_policy_ok(S.u))
    {
      S.wanted = true;
      S.hold = false;
      S.backoff = 0;
      S.nextAttempt = millis();
    }
    else
    {
      S.wanted = false;
      Serial.println("ws: adres ilke geregi reddedildi");
    }
    break;
  case NC_WS_STOP:
    S.wanted = false;
    if (S.ws)
    {
      S.ws->disconnect();
      delete S.ws;
      S.ws = nullptr;
      S.up = false;
      setWsUp(false);
    }
    S.token[0] = 0;
    break;
  case NC_SEND:
    if (S.ws && S.up) S.ws->sendTXT(c.a);
    break;
  case NC_PAIR:
    doPair(c);
    break;
  case NC_WSTEST:
    doWsTest(c.a);
    break;
  }
  free(c.a);
  free(c.b);
  free(c.c);
  free(c.d);
}

static void net_task(void *)
{
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false); // modem sleep adds up to ~100 ms to every frame
  WiFi.setAutoReconnect(true);
  WiFi.setHostname("personel-takip");
  WiFi.onEvent(onWifiEvent);

  for (;;)
  {
    NetCmd c;
    if (xQueueReceive(s_cmds, &c, pdMS_TO_TICKS(S.ws ? 4 : 50)) == pdTRUE) handleCmd(c);
    wifiService();
    tryService();
    scanService();

    if (S.wanted && !S.ws && net_status().wifiUp && (int32_t)(millis() - S.nextAttempt) >= 0) startAttempt();
    if (S.ws) pumpWs();
  }
}

void net_begin(QueueHandle_t events)
{
  s_events = events;
  s_cmds = xQueueCreate(12, sizeof(NetCmd));
  xTaskCreatePinnedToCore(net_task, "net", 20480, NULL, 1, NULL, 0);
}
