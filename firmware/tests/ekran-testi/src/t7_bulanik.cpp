// T7: offline QR (design Main.dc.html), two 162 px QRs side by side: (a) LVGL backdrop blur under the tint
// and card, (b) plain tint overlay and card. Measures the draw time of each box area separately.
#include "tests.h"
#include <Arduino.h>
#include <stdio.h>

static lv_obj_t *s_scr, *s_boxA, *s_boxB, *s_capA, *s_capB;
static lv_timer_t *s_timer;
static int s_step; // 0 idle, 1 measuring (a), 2 measuring (b)
static char s_textA[40], s_textB[40];

// rgba(17, 36, 28, 0.35) tint, optional blur of what is behind it, and the small card (no icon: not generated).
static void add_overlay(lv_obj_t *box, bool blur)
{
  int w = lv_obj_get_width(box);
  lv_obj_t *ov = lv_obj_create(box);
  lv_obj_remove_style_all(ov);
  lv_obj_remove_flag(ov, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(ov, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(ov, w, w);
  lv_obj_set_pos(ov, 0, 0);
  lv_obj_set_style_radius(ov, 8, 0);
  lv_obj_set_style_bg_color(ov, TC(0x11241C), 0);
  lv_obj_set_style_bg_opa(ov, (lv_opa_t)(255 * 35 / 100), 0);
  if (blur)
  {
    lv_obj_set_style_blur_radius(ov, 6, 0);
    lv_obj_set_style_blur_backdrop(ov, true, 0);
  }
  lv_obj_set_flex_flow(ov, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(ov, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *card = th_box(ov, w - 18, 10, 0x11241C, 8);
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(card, 8, 0);
  lv_obj_set_style_pad_row(card, 3, 0);
  lv_obj_t *t1 = th_label(card, &lv_font_b700_15, 0xF1EEE4, "Sunucuya ulaşılamıyor", LV_PCT(100));
  lv_obj_set_style_text_align(t1, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *t2 = th_label(card, &lv_font_b400_12, 0xA9B8AE, "QR şu an çalışmıyor", LV_PCT(100));
  lv_obj_set_style_text_align(t2, LV_TEXT_ALIGN_CENTER, 0);
}

static void on_drawn(uint32_t, uint32_t renderUs, void *)
{
  float ms = renderUs / 1000.0f;
  if (s_step == 1)
  {
    Serial.printf("bulanik: a (LVGL blur) cizim %.1f ms\n", ms);
    if (s_capA)
    {
      snprintf(s_textA, sizeof(s_textA), "a) LVGL blur: %.1f ms", ms);
      lv_label_set_text(s_capA, s_textA);
    }
    s_step = 2;
    if (s_boxB)
    {
      lv_obj_invalidate(s_boxB);
      tests_arm(on_drawn, NULL);
    }
  }
  else if (s_step == 2)
  {
    Serial.printf("bulanik: b (sade orte) cizim %.1f ms\n", ms);
    if (s_capB)
    {
      snprintf(s_textB, sizeof(s_textB), "b) sade örtü: %.1f ms", ms);
      lv_label_set_text(s_capB, s_textB);
    }
    s_step = 0;
  }
}

static void start_measure()
{
  if (!s_boxA || s_step) return;
  s_step = 1;
  lv_obj_invalidate(s_boxA);
  tests_arm(on_drawn, NULL);
}

static void on_timer(lv_timer_t *)
{
  s_timer = NULL; // one-shot
  start_measure();
}

static void on_remeasure(lv_event_t *)
{
  start_measure();
}

static void on_delete(lv_event_t *)
{
  tests_disarm();
  if (s_timer) lv_timer_delete(s_timer);
  s_timer = NULL;
  s_step = 0;
  s_scr = s_boxA = s_boxB = s_capA = s_capB = NULL;
}

lv_obj_t *build_t7_bulanik()
{
  s_scr = th_screen(0x11241C);
  th_on_delete(s_scr, on_delete);
  s_step = 0;

  lv_obj_t *title = th_label(s_scr, &lv_font_b600_16, 0xA9B8AE, "Bulanık QR (çevrimdışı)");
  lv_obj_set_pos(title, 16, 20);
  th_outline(th_button(s_scr, 268, 8, 112, 44, "Yeniden ölç", &lv_font_b600_15, on_remeasure));
  th_next_button(s_scr);

  char url[96];
  qr_content(url, sizeof(url), 89699999);
  QrInfo ia, ib;
  s_boxA = qr_box_create(s_scr, 162, url, &ia);
  s_boxB = qr_box_create(s_scr, 162, url, &ib);
  if (!s_boxA || !s_boxB) return s_scr;
  lv_obj_set_pos(s_boxA, 36, 60);
  lv_obj_set_pos(s_boxB, 280, 60);
  add_overlay(s_boxA, true);
  add_overlay(s_boxB, false);

  s_capA = th_label(s_scr, &lv_font_b500_13, 0xA9B8AE, "a) LVGL blur", ia.boxPx);
  lv_obj_set_pos(s_capA, 36, 232);
  lv_obj_set_style_text_align(s_capA, LV_TEXT_ALIGN_CENTER, 0);
  s_capB = th_label(s_scr, &lv_font_b500_13, 0xA9B8AE, "b) sade örtü", ib.boxPx);
  lv_obj_set_pos(s_capB, 280, 232);
  lv_obj_set_style_text_align(s_capB, LV_TEXT_ALIGN_CENTER, 0);

  s_timer = lv_timer_create(on_timer, 300, NULL);
  lv_timer_set_repeat_count(s_timer, 1);
  return s_scr;
}
