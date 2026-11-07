// Frame timing shared by T4-T8. A "frame" is a refresh that rendered something (RENDER_START seen);
// LVGL also sends REFR_READY when nothing was drawn, so that event alone is not counted.
#include "tests.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

static uint32_t s_frames;     // frames rendered since boot
static uint32_t s_lastFrames; // value at the previous tests_frame_done()
static bool s_renderSeen;     // RENDER_START since the last REFR_READY
static bool s_batchOpen;
static uint32_t s_batchStartUs; // first RENDER_START since the last tests_frame_done()

static FrameCb s_cb;
static void *s_cbUser;
static uint32_t s_armUs;
static uint32_t s_armFrames;

static bool s_statsOn;
static uint32_t s_stFrames;
static uint64_t s_stUs;

static void on_render_start(lv_event_t *)
{
  if (!s_batchOpen)
  {
    s_batchOpen = true;
    s_batchStartUs = micros();
  }
  s_renderSeen = true;
}

static void on_refr_ready(lv_event_t *)
{
  if (s_renderSeen)
  {
    s_frames++;
    s_renderSeen = false;
  }
}

void tests_init()
{
  lv_display_t *d = lv_display_get_default();
  lv_display_add_event_cb(d, on_render_start, LV_EVENT_RENDER_START, NULL);
  lv_display_add_event_cb(d, on_refr_ready, LV_EVENT_REFR_READY, NULL);
}

void tests_frame_done()
{
  uint32_t delta = s_frames - s_lastFrames;
  if (!delta) return;
  s_lastFrames = s_frames;
  uint32_t now = micros();
  uint32_t renderUs = s_batchOpen ? now - s_batchStartUs : 0;
  s_batchOpen = false;
  if (s_statsOn)
  {
    s_stFrames += delta;
    s_stUs += renderUs;
  }
  // Frames that were already finished when the measurement was armed do not count.
  if (s_cb && s_frames > s_armFrames)
  {
    FrameCb cb = s_cb;
    void *user = s_cbUser;
    s_cb = NULL;
    cb(now - s_armUs, renderUs, user);
  }
}

void tests_arm(FrameCb cb, void *user)
{
  s_cb = cb;
  s_cbUser = user;
  s_armUs = micros();
  s_armFrames = s_frames;
}

void tests_disarm()
{
  s_cb = NULL;
}

void tests_frame_stats_begin()
{
  s_statsOn = true;
  s_stFrames = 0;
  s_stUs = 0;
  s_lastFrames = s_frames;
  s_batchOpen = false;
}

bool tests_frame_stats_take(uint32_t &frames, uint32_t &avgUs)
{
  frames = s_stFrames;
  avgUs = s_stFrames ? (uint32_t)(s_stUs / s_stFrames) : 0;
  s_stFrames = 0;
  s_stUs = 0;
  return frames > 0;
}

void tests_frame_stats_end()
{
  s_statsOn = false;
}

const char *tests_ascii_key(const char *txt, char *buf, size_t n)
{
  const uint8_t *u = (const uint8_t *)txt;
  if (!strcmp(txt, "boşluk") || !strcmp(txt, " ")) return "space";
  if (!strcmp(txt, "Bağlan")) return "baglan";
  if (u[0] < 0x80)
  {
    snprintf(buf, n, "%s", txt);
    return buf;
  }
  struct Map
  {
    uint8_t a, b;
    const char *name;
  };
  static const Map MAP[] = {
      {0xC4, 0xB1, "dotless_i"}, {0xC4, 0xB0, "dotted_I"}, {0xC5, 0x9F, "s_cedil"}, {0xC5, 0x9E, "S_cedil"},
      {0xC4, 0x9F, "g_breve"},   {0xC4, 0x9E, "G_breve"},  {0xC3, 0xBC, "u_uml"},   {0xC3, 0x9C, "U_uml"},
      {0xC3, 0xB6, "o_uml"},     {0xC3, 0x96, "O_uml"},    {0xC3, 0xA7, "c_cedil"}, {0xC3, 0x87, "C_cedil"},
  };
  for (const Map &m : MAP)
    if (u[0] == m.a && u[1] == m.b) return m.name;
  return "?";
}
