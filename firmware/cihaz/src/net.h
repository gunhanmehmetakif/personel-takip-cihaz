/*******************************************************************************
 * net.h - the network side, run by one core-0 task so the UI never waits on a
 * socket: WiFi (STA, own reconnect manager), SNTP, the pairing POST, the WebSocket
 * session (connect / backoff / heartbeat) and the wss test.
 *
 * The protocol itself (hello, scan, state ...) lives in session.cpp on the main
 * loop. This task only moves text frames and reports connection events.
 * Commands go in through net_*(), events come back on the queue given to
 * net_begin(). Heap strings in events belong to the receiver (free()).
 ******************************************************************************/
#pragma once
#include <Arduino.h>

enum WsDown : uint8_t
{
  WD_LOST,         // connection ended after the handshake (heartbeat, server close, network)
  WD_UNAUTHORIZED, // handshake answered HTTP 401: token revoked, never retried
  WD_HTTP,         // handshake answered another non-101 status
  WD_CONNECT_FAIL, // TCP / TLS connect failed
  WD_TIMEOUT,      // handshake never completed
  WD_REPLACED,     // server closed with 4409 (same device connected elsewhere): 30 s pause, then normal retry
  WD_PROTOCOL,     // server closed with 4426 (protocol version not supported): retried every 10 min
};

// Why the station is not connected. Grouped from the IDF disconnect reason (NetStatus.wifiCode keeps the raw one).
enum WifiReason : uint8_t
{
  WR_NONE,      // connected, or nothing tried yet
  WR_NOT_FOUND, // network not visible (201 NO_AP_FOUND, 210-212 NO_AP_FOUND_*)
  WR_AUTH,      // password most likely wrong (15 4WAY_HANDSHAKE_TIMEOUT, 202 AUTH_FAIL; 204 only if never connected)
  WR_LOST,      // the link was up and dropped (beacon timeout, AP left, ...)
  WR_OTHER,     // anything else, or a try that timed out
};

enum NetEventType : uint8_t
{
  NE_WS_UP,
  NE_WS_DOWN, // v = WsDown, ms = session length (0 = never up), aux = HTTP status when known
  NE_WS_TEXT, // text = frame (heap)
  NE_PAIR,    // v = HTTP status (<= 0: transport error), text = body or error (heap)
  NE_SCAN,    // v = number of networks found (< 0: scan failed); read them with net_scan_results()
  NE_WIFI_TRY, // answer to net_wifi_try(): v = WifiReason (WR_NONE = connected, got an IP), aux = attempt id
};

struct NetEvent
{
  NetEventType type;
  int v;
  uint32_t ms;
  uint32_t aux;
  char *text;
};

struct NetScanItem
{
  char ssid[33];
  int8_t rssi;
  bool secure; // anything but an open network
};

struct NetStatus
{
  bool wifiUp;
  int rssi;
  char ip[16];
  bool wsUp;
  WifiReason wifiReason; // last cause while down; WR_NONE when up
  uint8_t wifiCode;      // raw IDF reason of the last disconnect (0 = none yet)
  uint32_t wifiDownMs;   // millis() when the link went down (0 while up)
};

void net_begin(QueueHandle_t events);
NetStatus net_status();
// WebSocket reconnects since boot (connects after the first one); any core.
uint32_t net_ws_reconnects();

// Sets the saved network the manager keeps connected (retry with backoff, capped at 30 s). Empty ssid = forget and
// stay off. If the link is already up on this exact ssid/pass (a try that just succeeded) it is kept as is.
bool net_wifi(const char *ssid, const char *pass);
// Setup flow: one attempt on a candidate network, reported once by NE_WIFI_TRY with the returned id (0 = command
// queue full, no event follows). The saved network is paused meanwhile. On failure the manager goes back to the
// saved network by itself; on success the link stays up until net_wifi() (save) or net_wifi_try_cancel().
uint16_t net_wifi_try(const char *ssid, const char *pass);
// Drops a running or succeeded attempt and goes back to the saved network. Harmless when there is none.
bool net_wifi_try_cancel();
// Async scan of visible networks (hidden ones are skipped); NE_SCAN follows. Works in every state: a running
// connect attempt to the saved network is interrupted for it. Fails (v < 0) only while a net_wifi_try() runs.
bool net_scan_start();
// Copies the last scan result: strongest first, one entry per SSID. Returns the count.
int net_scan_results(NetScanItem *out, int max);
bool net_ws_start(const char *url, const char *token);
bool net_ws_stop();
bool net_send(const char *text); // dropped when the socket is down
bool net_pair(const char *serverBase, const char *code, const char *mac, const char *fw);
bool net_wstest(const char *url);
