#include "ui_demo.h"
#include <Arduino.h>
#include <lvgl.h>
#include "fonts/fonts.h"

// Design palette.
#define C_GROUND 0x11241C
#define C_SURFACE 0x172E24
#define C_TEXT 0xF1EEE4
#define C_MUTED 0xA9B8AE
#define C_ACCENT 0x7FD19C
#define C_IN 0x1E7A47
#define C_OUT 0xE3A33B
#define C_OUT_TEXT 0x24180A
#define C_ERROR 0xA8332A

static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_nfcStatus;
static lv_obj_t *s_cardBox;
static lv_obj_t *s_uid;
static lv_obj_t *s_info;
static lv_obj_t *s_btn;
static lv_obj_t *s_btnLabel;
static uint32_t s_taps;
static bool s_btnAlt;

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text);
  return l;
}

static void on_tap(lv_event_t *)
{
  s_taps++;
  s_btnAlt = !s_btnAlt;
  lv_obj_set_style_bg_color(s_btn, lv_color_hex(s_btnAlt ? C_OUT : C_ACCENT), 0);
  lv_label_set_text_fmt(s_btnLabel, "Dokun\n%u", (unsigned)s_taps);
}

void ui_demo_build()
{
  lv_obj_t *scr = lv_screen_active();
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr, lv_color_hex(C_GROUND), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  // Big result word.
  // Height follows the font's line height (97 px): the İ dot and Ş cedilla sit outside the cap height.
  lv_obj_t *pill = box(scr, 12, 4, 212, lv_font_barlowsc_b_88.line_height + 4, C_IN, 14);
  lv_obj_t *word = label(pill, &lv_font_barlowsc_b_88, C_TEXT, "GİRİŞ");
  lv_obj_center(word);

  // Clock: HH:MM big, date and seconds below.
  s_clock = label(scr, &lv_font_barlowsc_sb_92, C_TEXT, "--:--");
  lv_obj_align(s_clock, LV_ALIGN_TOP_RIGHT, -12, 4);
  s_date = label(scr, &lv_font_barlow_sb_20, C_MUTED, "Saat ayarlı değil");
  lv_obj_align(s_date, LV_ALIGN_TOP_RIGHT, -14, 76);

  s_nfcStatus = label(scr, &lv_font_barlow_med_13, C_MUTED, "PN532 aranıyor…");
  lv_obj_set_width(s_nfcStatus, 210);
  lv_label_set_long_mode(s_nfcStatus, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_pos(s_nfcStatus, 240, 100);

  // Glyph check card.
  lv_obj_t *glyphs = box(scr, 12, 120, 456, 60, C_SURFACE, 10);
  lv_obj_set_style_pad_all(glyphs, 8, 0);
  lv_obj_set_flex_flow(glyphs, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(glyphs, 2, 0);
  static const char *pangram = "ÇIKIŞ · Pijamalı hasta yağız şoföre çabucak güvendi. İĞÜŞÖÇ ığüşöç";
  lv_obj_t *g1 = label(glyphs, &lv_font_barlow_med_13, C_TEXT, pangram);
  lv_obj_t *g2 = label(glyphs, &lv_font_barlow_sb_16, C_TEXT, pangram);
  lv_obj_set_width(g1, 440);
  lv_obj_set_width(g2, 440);

  // Last card / queue.
  s_cardBox = box(scr, 12, 186, 328, 82, C_SURFACE, 10);
  s_uid = label(s_cardBox, &lv_font_barlow_sb_24, C_MUTED, "Kartınızı okutun");
  lv_obj_set_pos(s_uid, 12, 10);
  s_info = label(s_cardBox, &lv_font_barlow_med_16, C_MUTED, "Kuyrukta bekleyen yok");
  lv_obj_set_pos(s_info, 12, 52);

  // Touch test.
  s_btn = lv_button_create(scr);
  lv_obj_remove_style_all(s_btn);
  lv_obj_set_pos(s_btn, 352, 186);
  lv_obj_set_size(s_btn, 116, 82);
  lv_obj_set_style_bg_color(s_btn, lv_color_hex(C_ACCENT), 0);
  lv_obj_set_style_bg_opa(s_btn, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(s_btn, 12, 0);
  lv_obj_set_style_bg_opa(s_btn, LV_OPA_70, LV_STATE_PRESSED);
  s_btnLabel = label(s_btn, &lv_font_barlow_sb_20, C_GROUND, "Dokun\n0");
  lv_obj_set_style_text_align(s_btnLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(s_btnLabel);
  lv_obj_add_event_cb(s_btn, on_tap, LV_EVENT_CLICKED, NULL);
}

void ui_demo_on_event(const NfcEvent &ev)
{
  if (ev.type == NFC_EV_STATUS)
  {
    char b[96];
    snprintf(b, sizeof(b), ev.found ? "%s · %s" : "PN532 yok · %s", ev.found ? ev.fw : ev.scan,
             ev.found ? ev.scan : "");
    lv_label_set_text(s_nfcStatus, b);
  }
  else if (ev.type == NFC_EV_CLOCK)
  {
    if (!ev.rtcValid)
    {
      lv_label_set_text(s_clock, "--:--");
      lv_label_set_text(s_date, !ev.rtcFound ? "DS3231 yok" : "Saat ayarlı değil");
      return;
    }
    DateTime d = rtc_from_secs(ev.rtcSecs);
    lv_label_set_text_fmt(s_clock, "%02u:%02u", (unsigned)d.hour, (unsigned)d.minute);
    lv_label_set_text_fmt(s_date, "%02u.%02u.%04u · %02u:%02u:%02u", (unsigned)d.day, (unsigned)d.month,
                          (unsigned)d.year, (unsigned)d.hour, (unsigned)d.minute, (unsigned)d.second);
  }
}

void ui_demo_card_result(const NfcCard &card, CardOutcome outcome, uint32_t appendUs, uint32_t unacked)
{
  bool bad = outcome != CARD_QUEUED;
  lv_obj_set_style_bg_color(s_cardBox, lv_color_hex(bad ? C_ERROR : C_SURFACE), 0);

  const char *msg = nullptr;
  if (outcome == CARD_RANDOM_UID) msg = "Bu kart kullanılamaz";
  else if (outcome == CARD_QUEUE_FULL) msg = "Kuyruk dolu";
  else if (outcome == CARD_QUEUE_ERROR) msg = "Kayıt hatası";

  if (bad)
  {
    lv_obj_set_style_text_font(s_uid, &lv_font_barlow_sb_24, 0);
    lv_label_set_text(s_uid, msg);
    lv_obj_set_style_text_color(s_uid, lv_color_hex(C_TEXT), 0);
    lv_label_set_text_fmt(s_info, "UID %s · kuyruğa yazılmadı", card.uidHex);
    lv_obj_set_style_text_color(s_info, lv_color_hex(C_TEXT), 0);
    return;
  }

  // 7- and 10-byte UIDs need the smaller size to fit the card.
  lv_obj_set_style_text_font(s_uid, card.uidLen <= 4 ? &lv_font_barlow_sb_36 : &lv_font_barlow_sb_24, 0);
  lv_label_set_text(s_uid, card.uidHex);
  lv_obj_set_style_text_color(s_uid, lv_color_hex(C_TEXT), 0);
  lv_label_set_text_fmt(s_info, "Kuyrukta %u bekliyor · yazma %u,%02u ms", (unsigned)unacked,
                        (unsigned)(appendUs / 1000), (unsigned)(appendUs % 1000 / 10));
  lv_obj_set_style_text_color(s_info, lv_color_hex(C_MUTED), 0);
}
