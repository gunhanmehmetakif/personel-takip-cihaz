// T5: real WiFi scan (async, polled from an LVGL timer in the main loop) shown in the T4b list.
// Never connects, never asks for a password, never writes WiFi settings to NVS, never prints SSIDs.
#include "tests.h"
#include <Arduino.h>
#include <WiFi.h>
#include <stdio.h>
#include <string.h>

#define MAX_ROWS 40

static lv_obj_t *s_list, *s_status;
static lv_timer_t *s_poll;
static bool s_scanning;
static bool s_abandoned; // the screen was left while the scan ran: the elapsed time is meaningless
static uint32_t s_t0;
static NetRow s_rows[MAX_ROWS];
static char s_text[72];

static bool glyph_ok(uint32_t cp)
{
  lv_font_glyph_dsc_t d;
  return lv_font_get_glyph_dsc(&lv_font_b600_17, &d, cp, 0);
}

// Copies an SSID for display: every character the list font lacks (and every malformed or control
// byte) becomes '?'. Returns true when something was replaced.
static bool sanitize(const char *in, char *out, size_t outSize)
{
  bool replaced = false;
  size_t o = 0;
  const uint8_t *p = (const uint8_t *)in;
  while (*p && o + 1 < outSize)
  {
    int len = 1;
    uint32_t cp = p[0];
    if (p[0] >= 0xC2 && p[0] <= 0xDF) len = 2;
    else if (p[0] >= 0xE0 && p[0] <= 0xEF) len = 3;
    else if (p[0] >= 0xF0 && p[0] <= 0xF4) len = 4;
    else if (p[0] >= 0x80) len = 0; // stray continuation / invalid lead byte
    bool ok = len > 0;
    if (len > 1)
    {
      cp &= (0xFF >> (len + 1));
      for (int i = 1; i < len; i++)
      {
        if ((p[i] & 0xC0) != 0x80)
        {
          ok = false;
          break;
        }
        cp = (cp << 6) | (p[i] & 0x3F);
      }
      if (!ok) len = 1;
    }
    if (len == 0) len = 1;
    if (ok && cp >= 0x20 && cp != 0x7F && glyph_ok(cp))
    {
      if (o + len >= outSize) break;
      for (int i = 0; i < len; i++) out[o++] = (char)p[i];
    }
    else
    {
      out[o++] = '?';
      replaced = true;
    }
    p += len;
  }
  out[o] = 0;
  return replaced;
}

static void set_status(const char *s)
{
  if (s_status) lv_label_set_text(s_status, s);
}

static void finish_scan()
{
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  s_scanning = false;
  lv_timer_pause(s_poll);
  float sec = s_abandoned ? -1.0f : (millis() - s_t0) / 1000.0f;
  s_abandoned = false;
  if (n < 0)
  {
    Serial.println("tarama: basarisiz");
    set_status("Tarama başarısız");
    WiFi.scanDelete();
    return;
  }

  int idx[64];
  int m = n < 64 ? n : 64;
  for (int i = 0; i < m; i++) idx[i] = i;
  for (int i = 1; i < m; i++) // strongest first
  {
    int v = idx[i], j = i - 1;
    while (j >= 0 && WiFi.RSSI(idx[j]) < WiFi.RSSI(v))
    {
      idx[j + 1] = idx[j];
      j--;
    }
    idx[j + 1] = v;
  }

  int hidden = 0, missing = 0, cnt = 0;
  for (int k = 0; k < m && cnt < MAX_ROWS; k++)
  {
    int i = idx[k];
    String ssid = WiFi.SSID(i);
    NetRow &r = s_rows[cnt];
    if (ssid.length() == 0)
    {
      hidden++;
      snprintf(r.name, sizeof(r.name), "(gizli ağ)");
    }
    else if (sanitize(ssid.c_str(), r.name, sizeof(r.name))) missing++;
    int32_t rssi = WiFi.RSSI(i);
    r.level = rssi >= -60 ? 3 : rssi >= -75 ? 2 : 1;
    r.lock = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    cnt++;
  }
  WiFi.scanDelete();

  if (sec >= 0) Serial.printf("tarama: %.1f s, %d ag, gizli %d, fontta olmayan karakterli %d\n", sec, n, hidden, missing);
  else Serial.printf("tarama: ? s (ekran degisti), %d ag, gizli %d, fontta olmayan karakterli %d\n", n, hidden, missing);
  snprintf(s_text, sizeof(s_text), "%d ağ, gizli %d, fontta olmayan %d%s", n, hidden, missing,
           n > cnt ? " (liste kısaltıldı)" : "");
  set_status(s_text);
  if (s_list) net_list_fill(s_list, s_rows, cnt);
}

static void on_poll(lv_timer_t *)
{
  finish_scan();
}

static void on_scan(lv_event_t *)
{
  if (s_scanning) return;
  s_t0 = millis();
  WiFi.persistent(false); // keep the WiFi settings out of NVS
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  if (WiFi.scanNetworks(true, true) == WIFI_SCAN_FAILED) // async, hidden networks included
  {
    Serial.println("tarama: baslatilamadi");
    set_status("Tarama başlatılamadı");
    return;
  }
  s_scanning = true;
  set_status("Taranıyor...");
  lv_timer_resume(s_poll);
}

static void on_delete(lv_event_t *)
{
  if (s_poll)
  {
    lv_timer_delete(s_poll);
    s_poll = NULL;
  }
  if (s_scanning) s_abandoned = true;
  s_list = s_status = NULL;
}

lv_obj_t *build_t5_wifi()
{
  lv_obj_t *scr = th_screen(0x11241C);
  th_on_delete(scr, on_delete);

  lv_obj_t *title = th_label(scr, &lv_font_b600_22, 0xF1EEE4, "WiFi tarama");
  lv_obj_set_pos(title, 16, 16);
  s_status = th_label(scr, &lv_font_b500_13, 0xA9B8AE, "Tara düğmesine basın", 240);
  lv_obj_set_pos(s_status, 16, 44);
  th_button(scr, 268, 8, 112, 44, "Tara", &lv_font_b600_15, on_scan);
  th_next_button(scr);

  s_list = net_list_create(scr, 16, 62, 448, 202);
  s_poll = lv_timer_create(on_poll, 100, NULL);
  if (!s_scanning) lv_timer_pause(s_poll);
  else set_status("Taranıyor...");
  return scr;
}
