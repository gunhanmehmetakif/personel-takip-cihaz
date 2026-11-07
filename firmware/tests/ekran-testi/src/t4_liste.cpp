// T4b: WiFi network list (design WifiSecimi.dc.html) with 15 fake networks, and the list widget
// that T5 reuses. Measures frames per second and render+flush time while the list scrolls.
#include "tests.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

static lv_timer_t *s_scrollTimer;
static uint32_t s_lastTickMs;

static void on_scroll_tick(lv_timer_t *)
{
  uint32_t now = millis();
  uint32_t frames, avgUs;
  if (tests_frame_stats_take(frames, avgUs))
  {
    uint32_t dt = now - s_lastTickMs;
    Serial.printf("kaydirma: %u kare/sn ort %.0f ms\n", (unsigned)(dt ? frames * 1000 / dt : 0), avgUs / 1000.0f);
  }
  s_lastTickMs = now;
}

static void scroll_stop()
{
  if (s_scrollTimer)
  {
    lv_timer_delete(s_scrollTimer);
    s_scrollTimer = NULL;
  }
  tests_frame_stats_end();
}

static void on_scroll_begin(lv_event_t *)
{
  scroll_stop();
  tests_frame_stats_begin();
  s_lastTickMs = millis();
  s_scrollTimer = lv_timer_create(on_scroll_tick, 500, NULL);
}

static void on_scroll_end(lv_event_t *)
{
  scroll_stop();
}

static void on_list_delete(lv_event_t *)
{
  scroll_stop();
}

lv_obj_t *net_list_create(lv_obj_t *parent, int x, int y, int w, int h)
{
  lv_obj_t *list = lv_list_create(parent);
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, w, h);
  lv_obj_set_pos(list, x, y);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, 4, 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(list, on_scroll_begin, LV_EVENT_SCROLL_BEGIN, NULL);
  lv_obj_add_event_cb(list, on_scroll_end, LV_EVENT_SCROLL_END, NULL);
  lv_obj_add_event_cb(list, on_list_delete, LV_EVENT_DELETE, NULL);
  return list;
}

static void add_row(lv_obj_t *list, const NetRow &r)
{
  lv_obj_t *row = th_box(list, 0, 44, 0x172E24, 8);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(row, 14, 0);
  lv_obj_set_style_pad_column(row, 12, 0);

  // signal bars: 4 x 6 / 11 / 16 px, 2 px apart, bottom aligned
  lv_obj_t *bars = th_box(row, 18, 16, 0);
  lv_obj_set_style_bg_opa(bars, LV_OPA_TRANSP, 0);
  static const int H[3] = {6, 11, 16};
  for (int i = 0; i < 3; i++)
  {
    lv_obj_t *b = th_box(bars, 4, H[i], i < r.level ? 0x7FD19C : 0x2E4A3E, 1);
    lv_obj_set_pos(b, i * 6, 16 - H[i]);
  }

  lv_obj_t *name = th_label(row, &lv_font_b600_17, 0xF1EEE4, r.name);
  lv_obj_set_flex_grow(name, 1);
  lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_CLIP);

  th_label(row, &lv_font_b400_13, 0xA9B8AE, r.level >= 3 ? "Güçlü" : r.level == 2 ? "Orta" : "Zayıf");

  // lock: body + shackle from plain rectangles; nothing for open networks (the slot keeps the layout)
  lv_obj_t *lock = th_box(row, 16, 16, 0);
  lv_obj_set_style_bg_opa(lock, LV_OPA_TRANSP, 0);
  if (r.lock)
  {
    lv_obj_t *shackle = th_box(lock, 8, 9, 0, 4);
    lv_obj_set_style_bg_opa(shackle, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(shackle, 2, 0);
    lv_obj_set_style_border_color(shackle, TC(0xA9B8AE), 0);
    lv_obj_set_style_border_opa(shackle, LV_OPA_COVER, 0);
    lv_obj_set_pos(shackle, 4, 0);
    lv_obj_t *body = th_box(lock, 12, 9, 0xA9B8AE, 2);
    lv_obj_set_pos(body, 2, 7);
  }
}

void net_list_fill(lv_obj_t *list, const NetRow *rows, int n)
{
  lv_obj_clean(list);
  for (int i = 0; i < n; i++) add_row(list, rows[i]);
}

static void on_rescan(lv_event_t *)
{
  Serial.println("yeniden tara: sahte (bu ekranda tarama yok)");
}

lv_obj_t *build_t4_liste()
{
  lv_obj_t *scr = th_screen(0x11241C);

  lv_obj_t *step = th_label(scr, &lv_font_b500_13, 0xA9B8AE, "Kurulum, adım 1 / 3");
  lv_obj_set_pos(step, 16, 16);
  lv_obj_t *title = th_label(scr, &lv_font_b600_22, 0xF1EEE4, "WiFi ağı seçin");
  lv_obj_set_pos(title, 16, 31);
  th_outline(th_button(scr, 268, 8, 112, 44, "Yeniden tara", &lv_font_b600_15, on_rescan));
  th_next_button(scr);

  static NetRow rows[15];
  static const uint8_t LEVEL[15] = {3, 3, 2, 1, 2, 3, 1, 2, 2, 1, 3, 2, 1, 3, 2};
  static const uint8_t LOCK[15] = {1, 1, 1, 1, 0, 1, 0, 1, 1, 1, 0, 1, 1, 0, 1};
  for (int i = 0; i < 15; i++)
  {
    snprintf(rows[i].name, sizeof(rows[i].name), "Ag_%02d", i + 1);
    rows[i].level = LEVEL[i];
    rows[i].lock = LOCK[i];
  }
  lv_obj_t *list = net_list_create(scr, 16, 62, 448, 202);
  net_list_fill(list, rows, 15);
  return scr;
}
