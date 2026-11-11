/*******************************************************************************
 * net.h - the network side, run by one core-0 task so the UI never waits on a
 * socket: WiFi (STA, auto reconnect), SNTP, the pairing POST, the WebSocket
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

enum NetEventType : uint8_t
{
  NE_WS_UP,
  NE_WS_DOWN, // v = WsDown, ms = session length (0 = never up), aux = HTTP status when known
  NE_WS_TEXT, // text = frame (heap)
  NE_PAIR,    // v = HTTP status (<= 0: transport error), text = body or error (heap)
  NE_SCAN,    // v = number of networks found (< 0: scan failed); read them with net_scan_results()
  NE_WIFI_TRY, // v = 1 connected (got an IP), 0 failed; answer to net_wifi_try()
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
};

void net_begin(QueueHandle_t events);
NetStatus net_status();
// WebSocket reconnects since boot (connects after the first one); any core.
uint32_t net_ws_reconnects();

bool net_wifi(const char *ssid, const char *pass); // empty ssid = disconnect
// Setup flow: a connection attempt that reports back (NE_WIFI_TRY). On failure the radio is left disconnected
// (no endless retry); the caller restores the saved network with net_wifi() if it wants it back.
bool net_wifi_try(const char *ssid, const char *pass);
// Async scan of visible networks (hidden ones are skipped); NE_SCAN follows.
bool net_scan_start();
// Copies the last scan result: strongest first, one entry per SSID. Returns the count.
int net_scan_results(NetScanItem *out, int max);
bool net_ws_start(const char *url, const char *token);
bool net_ws_stop();
bool net_send(const char *text); // dropped when the socket is down
bool net_pair(const char *serverBase, const char *code, const char *mac, const char *fw);
bool net_wstest(const char *url);
