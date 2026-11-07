// T8: 3 s long press with a filling arc. The 3 s are counted here with a timer (no global
// long_press_time); moving the finger more than 20 px cancels, releasing early counts as short.
#include "tests.h"
#include <Arduino.h>
#include <stdio.h>

#define HOLD_MS 3000
#define SLIDE_PX 20

enum State { ST_IDLE, ST_RUNNING, ST_DONE, ST_CANCELLED };

static lv_obj_t *s_arc, *s_big, *s_status, *s_sec, *s_counts;
static lv_timer_t *s_timer;
static State s_state;
static uint32_t s_start;
static lv_point_t s_p0;
static int s_ok, s_short, s_slid;
static int s_shownValue;
static char s_text[48];

static void show_counts()
{
  snprintf(s_text, sizeof(s_text), "başarılı %d   kısa %d   kaydı %d", s_ok, s_short, s_slid);
  lv_label_set_text(s_counts, s_text);
  Serial.printf("uzunbas: basarili %d, kisa %d, kaydi %d\n", s_ok, s_short, s_slid);
}

static void set_status(const char *text, uint32_t color)
{
  lv_label_set_text(s_status, text);
  lv_obj_set_style_text_color(s_status, TC(color), 0);
}

static void set_progress(int value, uint32_t ms)
{
  if (value != s_shownValue)
  {
    s_shownValue = value;
    lv_arc_set_value(s_arc, value);
  }
  char b[16];
  snprintf(b, sizeof(b), "%.1f sn", ms / 1000.0f);
  lv_label_set_text(s_sec, b);
}

static void on_pressed(lv_event_t *)
{
  s_state = ST_RUNNING;
  s_start = millis();
  lv_indev_get_point(lv_indev_active(), &s_p0);
  lv_label_set_text(s_big, "3 sn basılı tutun");
  lv_obj_set_style_text_color(s_big, TC(0xF1EEE4), 0);
  set_status("basılı tutuluyor...", 0xA9B8AE);
  set_progress(0, 0);
}

static void on_pressing(lv_event_t *)
{
  if (s_state != ST_RUNNING) return;
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
  if (dx * dx + dy * dy > SLIDE_PX * SLIDE_PX)
  {
    s_state = ST_CANCELLED;
    s_slid++;
    set_progress(0, 0);
    set_status("İptal: parmak kaydı", 0xF0A096);
    show_counts();
  }
}

static void on_release(lv_event_t *)
{
  if (s_state == ST_RUNNING)
  {
    s_short++;
    set_status("Kısa: erken bıraktınız", 0xE3A33B);
    show_counts();
  }
  s_state = ST_IDLE;
  set_progress(0, 0);
}

static void on_tick(lv_timer_t *)
{
  if (s_state != ST_RUNNING) return;
  uint32_t el = millis() - s_start;
  if (el >= HOLD_MS)
  {
    s_state = ST_DONE;
    s_ok++;
    set_progress(100, HOLD_MS);
    lv_label_set_text(s_big, "Menü açılır");
    lv_obj_set_style_text_color(s_big, TC(0x7FD19C), 0);
    set_status("tamam, parmağınızı kaldırın", 0xA9B8AE);
    show_counts();
    return;
  }
  set_progress((int)(el * 100 / HOLD_MS), el);
}

static void on_delete(lv_event_t *)
{
  if (s_timer) lv_timer_delete(s_timer);
  s_timer = NULL;
}

lv_obj_t *build_t8_uzunbas()
{
  lv_obj_t *scr = th_screen(0x11241C);
  th_on_delete(scr, on_delete);
  s_state = ST_IDLE;
  s_ok = s_short = s_slid = 0;
  s_shownValue = 0;

  lv_obj_t *title = th_label(scr, &lv_font_b600_16, 0xA9B8AE, "Uzun basma testi");
  lv_obj_set_pos(title, 16, 20);
  th_next_button(scr);

  lv_obj_t *area = th_box(scr, 320, 150, 0x1F3A2E, 16);
  lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(area, 80, 62);
  lv_obj_add_event_cb(area, on_pressed, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(area, on_pressing, LV_EVENT_PRESSING, NULL);
  lv_obj_add_event_cb(area, on_release, LV_EVENT_RELEASED, NULL);
  lv_obj_add_event_cb(area, on_release, LV_EVENT_PRESS_LOST, NULL);

  s_arc = lv_arc_create(area);
  lv_obj_remove_style_all(s_arc);
  lv_obj_remove_flag(s_arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(s_arc, 110, 110);
  lv_obj_set_pos(s_arc, 16, 20);
  lv_arc_set_range(s_arc, 0, 100);
  lv_arc_set_bg_angles(s_arc, 0, 360);
  lv_arc_set_rotation(s_arc, 270); // starts at the top
  lv_arc_set_value(s_arc, 0);
  lv_obj_set_style_arc_width(s_arc, 10, LV_PART_MAIN);
  lv_obj_set_style_arc_color(s_arc, TC(0x2E4A3E), LV_PART_MAIN);
  lv_obj_set_style_arc_opa(s_arc, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_arc_width(s_arc, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(s_arc, TC(0x7FD19C), LV_PART_INDICATOR);
  lv_obj_set_style_arc_opa(s_arc, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(s_arc, true, LV_PART_INDICATOR);

  s_sec = th_label(area, &lv_font_b600_18, 0xF1EEE4, "0.0 sn", 110);
  lv_obj_set_style_text_align(s_sec, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_sec, 16, 20 + 55 - 12);

  s_big = th_label(area, &lv_font_b600_22, 0xF1EEE4, "3 sn basılı tutun", 166);
  lv_obj_set_pos(s_big, 140, 34);
  s_status = th_label(area, &lv_font_b500_16, 0xA9B8AE, "bekleniyor", 166);
  lv_obj_set_pos(s_status, 140, 100);

  s_counts = th_label(scr, &lv_font_b600_16, 0xF1EEE4, "", 320);
  lv_obj_set_style_text_align(s_counts, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_counts, 80, 226);
  snprintf(s_text, sizeof(s_text), "başarılı %d   kısa %d   kaydı %d", s_ok, s_short, s_slid);
  lv_label_set_text(s_counts, s_text);

  s_timer = lv_timer_create(on_tick, 30, NULL);
  return scr;
}
