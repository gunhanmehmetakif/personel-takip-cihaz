// Test screens. Colors, positions, paddings, gaps and font sizes follow the HTML designs
// (Giris / Kaydedildi / Main / KartTanimlama .dc.html); boxes size from the font line height.
#include "screens.h"
#include "fonts/fonts.h"
#include "icons/icons.h"
#include "palette.h"
#include "tests.h"
#include <stdio.h>

const ScreenInfo SCREENS[SCREEN_COUNT] = {
    {"Renk", "Renk ayarı"},
    {"Ikonlar", "İkon karşılaştırma"},
    {"SadeceA", "Yalnız A (font)"},
    {"SadeceB", "Yalnız B (resim)"},
    {"SadeceC", "Yalnız C (SVG)"},
    {"Giris", "Giriş"},
    {"Kaydedildi", "Kaydedildi"},
    {"Bekleme", "Bekleme"},
    {"KartTanimlama", "Kart tanımlama"},
    {"T4Klavye", "T4a Klavye"},
    {"T4Liste", "T4b Liste"},
    {"T5Wifi", "T5 WiFi tarama"},
    {"T6QR", "T6 QR"},
    {"T7Bulanik", "T7 Bulanık QR"},
    {"T8UzunBasma", "T8 Uzun basma"},
};

#define COL(h) lv_color_hex(h)

// ---------------------------------------------------------------- icons

enum IconPath { PATH_A, PATH_B, PATH_C };

struct IconDef
{
  const char *glyph;
  const lv_font_t *font;
  const lv_image_dsc_t *img;
  const char *svg;
  uint32_t svgLen;
  int px;
};

static const IconDef ICONS[3] = {
    {ICON_LUCIDE_TIK, &lv_font_lucide_tik_44, &img_tik, svg_tik, sizeof(svg_tik) - 1, 44},
    {ICON_LUCIDE_CIKIS, &lv_font_lucide_cikis_40, &img_cikis, svg_cikis, sizeof(svg_cikis) - 1, 40},
    {ICON_LUCIDE_WIFI, &lv_font_lucide_wifi_17, &img_wifi, svg_wifi, sizeof(svg_wifi) - 1, 17},
};

static const char *ICON_NAMES[3] = {"tik 44", "çıkış 40", "wifi 17"};

// A = Lucide font glyph, B = A8 image recolored, C = SVG image (ThorVG; absent in env svgsiz).
static void icon_in(lv_obj_t *parent, int i, IconPath path, uint32_t color)
{
  const IconDef &d = ICONS[i];
  if (path == PATH_A)
  {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, d.font, 0);
    lv_obj_set_style_text_color(l, COL(color), 0);
    lv_label_set_text(l, d.glyph);
  }
  else if (path == PATH_B)
  {
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, d.img);
    lv_obj_set_style_image_recolor(img, COL(color), 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
  }
  else
  {
#ifdef EKRAN_SVG
    static lv_image_dsc_t dsc[3];
    if (!dsc[i].data)
    {
      dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
      dsc[i].header.w = d.px;
      dsc[i].header.h = d.px;
      dsc[i].data_size = d.svgLen;
      dsc[i].data = (const uint8_t *)d.svg;
    }
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, &dsc[i]); // stroke color is baked into the SVG (white)
#endif
  }
}

// ---------------------------------------------------------------- helpers

static lv_obj_t *box(lv_obj_t *p, int w, int h, uint32_t bg, int radius = 0)
{
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, COL(bg), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}

// Transparent layout container.
static lv_obj_t *flex(lv_obj_t *p, int w, int h, lv_flex_flow_t flow)
{
  lv_obj_t *o = box(p, w, h, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  lv_obj_set_flex_flow(o, flow);
  return o;
}

static lv_obj_t *text(lv_obj_t *p, const lv_font_t *f, uint32_t color, const char *s, int w = LV_SIZE_CONTENT)
{
  lv_obj_t *l = lv_label_create(p);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, COL(color), 0);
  if (w != LV_SIZE_CONTENT) lv_obj_set_width(l, w);
  lv_label_set_text(l, s);
  return l;
}

static void center_children(lv_obj_t *o)
{
  lv_obj_set_flex_align(o, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
}

static lv_obj_t *new_screen(uint32_t bg)
{
  lv_obj_t *s = lv_obj_create(NULL);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(s, COL(bg), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_all(s, 0, 0);
  return s;
}

// Thin progress bar along the bottom edge (y 266, 6 px) as in the result screens.
static void bottom_bar(lv_obj_t *scr, uint32_t track, int percent)
{
  lv_obj_t *bar = box(scr, 480, 6, track);
  lv_obj_set_pos(bar, 0, 266);
  box(bar, 480 * percent / 100, 6, 0xFFFFFF);
}

// ---------------------------------------------------------------- screen 1: Renk ayari

static int s_sel;
static lv_obj_t *s_swatch[PAL_COUNT];
static lv_obj_t *s_selName, *s_selInfo, *s_preview, *s_notice, *s_gammaSlider, *s_gammaLbl;
static lv_obj_t *s_chSlider[3], *s_chVal[3];
static lv_timer_t *s_noticeTimer;
static volatile int s_gammaPending = -1; // register writes must stay out of lv_timer_handler()

int screen_take_gamma()
{
  int g = s_gammaPending;
  s_gammaPending = -1;
  return g;
}

static uint32_t channel(uint32_t rgb, int c) // c: 0 = R, 1 = G, 2 = B
{
  return (rgb >> (16 - 8 * c)) & 0xFF;
}

static void paint_swatch(int i)
{
  bool sel = i == s_sel;
  lv_obj_set_style_bg_color(s_swatch[i], COL(PALETTE[i].device), 0);
  lv_obj_set_style_border_width(s_swatch[i], sel ? 3 : 1, 0);
  lv_obj_set_style_border_color(s_swatch[i], sel ? COL(0xFFFFFF) : COL(0x4C6B5D), 0);
}

// Brings every widget in line with s_sel / PALETTE / g_gammaPct.
static void renk_refresh()
{
  char buf[56];
  for (int i = 0; i < PAL_COUNT; i++) paint_swatch(i);
  const PaletteEntry &e = PALETTE[s_sel];
  lv_label_set_text(s_selName, e.name);
  snprintf(buf, sizeof(buf), "tasarım #%06X -> cihaz #%06X", (unsigned)e.design, (unsigned)e.device);
  lv_label_set_text(s_selInfo, buf);
  lv_obj_set_style_bg_color(s_preview, COL(e.device), 0);
  for (int c = 0; c < 3; c++)
  {
    lv_slider_set_value(s_chSlider[c], channel(e.device, c), LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%c %u", "RGB"[c], (unsigned)channel(e.device, c));
    lv_label_set_text(s_chVal[c], buf);
  }
  lv_slider_set_value(s_gammaSlider, g_gammaPct, LV_ANIM_OFF);
  snprintf(buf, sizeof(buf), "%%%u", (unsigned)g_gammaPct);
  lv_label_set_text(s_gammaLbl, buf);
}

static void set_gamma(int pct)
{
  g_gammaPct = (uint8_t)pct;
  s_gammaPending = pct;
}

static void on_swatch(lv_event_t *e)
{
  s_sel = (int)(intptr_t)lv_event_get_user_data(e);
  renk_refresh();
}

static void on_channel(lv_event_t *)
{
  uint32_t v[3];
  for (int c = 0; c < 3; c++) v[c] = (uint32_t)lv_slider_get_value(s_chSlider[c]);
  PALETTE[s_sel].device = (v[0] << 16) | (v[1] << 8) | v[2];
  renk_refresh();
}

static void on_gamma_value(lv_event_t *)
{
  char buf[8];
  snprintf(buf, sizeof(buf), "%%%d", (int)lv_slider_get_value(s_gammaSlider));
  lv_label_set_text(s_gammaLbl, buf); // live label only, the panel is written on release
}

static void on_gamma_release(lv_event_t *)
{
  set_gamma((int)lv_slider_get_value(s_gammaSlider));
}

static void on_gamma_btn(lv_event_t *e)
{
  set_gamma((int)(intptr_t)lv_event_get_user_data(e));
  renk_refresh();
}

static void on_notice_timer(lv_timer_t *)
{
  s_noticeTimer = NULL; // one-shot: LVGL deletes it after this run
  lv_obj_add_flag(s_notice, LV_OBJ_FLAG_HIDDEN);
}

static void on_print(lv_event_t *)
{
  palette_print();
  lv_obj_remove_flag(s_notice, LV_OBJ_FLAG_HIDDEN);
  if (s_noticeTimer) lv_timer_delete(s_noticeTimer);
  s_noticeTimer = lv_timer_create(on_notice_timer, 1500, NULL);
  lv_timer_set_repeat_count(s_noticeTimer, 1);
}

static void on_reset(lv_event_t *)
{
  palette_reset();
  s_gammaPending = 100;
  renk_refresh();
}

static void on_next(lv_event_t *)
{
  screen_request_next();
}

static lv_obj_t *btn(lv_obj_t *p, int x, int y, int w, int h, const char *label, const lv_font_t *f, lv_event_cb_t cb,
                     void *user = NULL)
{
  lv_obj_t *b = lv_button_create(p);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, w, h);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_style_bg_color(b, COL(0x2A4A3B), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, COL(0x3E6B55), LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  center_children(b);
  text(b, f, 0xF1EEE4, label);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  return b;
}

// Slider with a thin track, a round knob and a 40 px tall touch area.
static lv_obj_t *slider(lv_obj_t *p, int x, int y, int w, int max, uint32_t accent)
{
  lv_obj_t *s = lv_slider_create(p);
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, w, 10);
  lv_obj_set_pos(s, x, y);
  lv_obj_set_ext_click_area(s, 15);
  lv_slider_set_range(s, 0, max);
  lv_obj_set_style_bg_color(s, COL(0x2A4A3B), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(s, 5, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s, COL(accent), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_radius(s, 5, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s, COL(0xFFFFFF), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(s, 6, LV_PART_KNOB);
  return s;
}

static lv_obj_t *build_renk()
{
  if (s_noticeTimer)
  {
    lv_timer_delete(s_noticeTimer);
    s_noticeTimer = NULL;
  }
  s_sel = 0;
  lv_obj_t *scr = new_screen(0x11241C); // fixed: this screen must stay readable while Zemin is being edited

  // row 1: gamma mix (y 8-48) and the next-screen button
  lv_obj_t *l = text(scr, &lv_font_b600_15, 0xA9B8AE, "Renk eğrisi");
  lv_obj_set_pos(l, 10, 20);
  btn(scr, 92, 8, 40, 40, "K", &lv_font_b600_15, on_gamma_btn, (void *)0);
  btn(scr, 136, 8, 40, 40, "Ü", &lv_font_b600_15, on_gamma_btn, (void *)100);
  s_gammaSlider = slider(scr, 190, 23, 108, 100, 0x7FD19C);
  lv_obj_add_event_cb(s_gammaSlider, on_gamma_value, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(s_gammaSlider, on_gamma_release, LV_EVENT_RELEASED, NULL);
  s_gammaLbl = text(scr, &lv_font_b600_15, 0xF1EEE4, "%100", 50);
  lv_obj_set_pos(s_gammaLbl, 308, 20);
  btn(scr, 364, 8, 110, 40, "Sonraki", &lv_font_b600_15, on_next);

  // middle: 10 swatches, 2 rows x 5, each 60 x 58 cell is one touch target
  for (int i = 0; i < PAL_COUNT; i++)
  {
    lv_obj_t *cell = box(scr, 60, 58, 0);
    lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
    lv_obj_set_pos(cell, 8 + (i % 5) * 60, 52 + (i / 5) * 62);
    lv_obj_add_event_cb(cell, on_swatch, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    s_swatch[i] = box(cell, 44, 44, 0, 6);
    lv_obj_remove_flag(s_swatch[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_swatch[i], 8, 0);
    lv_obj_t *n = text(cell, &lv_font_b400_12, 0xA9B8AE, PALETTE[i].shortName, 60);
    lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(n, 0, 44);
  }

  // right of the swatches: print / reset
  btn(scr, 322, 56, 152, 40, "Değerleri yazdır", &lv_font_b600_15, on_print);
  btn(scr, 322, 104, 152, 40, "Sıfırla", &lv_font_b600_15, on_reset);
  s_notice = text(scr, &lv_font_b500_13, 0x7FD19C, "Yazdırıldı");
  lv_obj_set_pos(s_notice, 322, 152);
  lv_obj_add_flag(s_notice, LV_OBJ_FLAG_HIDDEN);

  // bottom: selected color, three channel sliders (track y 236, 40 px touch area), preview
  s_selName = text(scr, &lv_font_b600_15, 0xF1EEE4, "");
  lv_obj_set_pos(s_selName, 10, 178);
  s_selInfo = text(scr, &lv_font_b500_13, 0xA9B8AE, "");
  lv_obj_set_pos(s_selInfo, 150, 180);
  const uint32_t accents[3] = {0xE0605A, 0x5ACB7E, 0x6A9BE8};
  for (int c = 0; c < 3; c++)
  {
    int x = 10 + c * 124;
    s_chVal[c] = text(scr, &lv_font_b600_15, 0xF1EEE4, "", 110);
    lv_obj_set_pos(s_chVal[c], x, 200);
    s_chSlider[c] = slider(scr, x, 236, 110, 255, accents[c]);
    lv_obj_add_event_cb(s_chSlider[c], on_channel, LV_EVENT_VALUE_CHANGED, NULL);
  }
  s_preview = box(scr, 60, 60, 0, 8);
  lv_obj_set_style_border_width(s_preview, 1, 0);
  lv_obj_set_style_border_color(s_preview, COL(0x4C6B5D), 0);
  lv_obj_set_pos(s_preview, 396, 204);

  renk_refresh();
  return scr;
}

// ---------------------------------------------------------------- screens 2-5: icons

static lv_obj_t *build_compare()
{
  lv_obj_t *scr = new_screen(0x11241C);
  const char *heads[3] = {"A font", "B resim", "C SVG"};
  for (int c = 0; c < 3; c++)
  {
    lv_obj_t *h = text(scr, &lv_font_b600_16, 0xA9B8AE, heads[c], 120);
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(h, 110 + c * 125, 22);
  }
  for (int r = 0; r < 3; r++)
  {
    int y = 56 + r * 72;
    lv_obj_t *n = text(scr, &lv_font_b400_14, 0xA9B8AE, ICON_NAMES[r]);
    lv_obj_set_pos(n, 14, y + 24);
    for (int c = 0; c < 3; c++)
    {
      lv_obj_t *cell = flex(scr, 120, 64, LV_FLEX_FLOW_ROW);
      center_children(cell);
      lv_obj_set_pos(cell, 110 + c * 125, y);
      icon_in(cell, r, (IconPath)c, 0xFFFFFF);
    }
  }
  return scr;
}

// Three icons, four times each (12 total) through one path.
static lv_obj_t *build_single(IconPath path, const char *title)
{
  lv_obj_t *scr = new_screen(0x11241C);
  lv_obj_t *t = text(scr, &lv_font_b600_16, 0xA9B8AE, title, 440);
  lv_obj_set_pos(t, 20, 22);
#ifndef EKRAN_SVG
  if (path == PATH_C)
  {
    lv_obj_t *n = text(scr, &lv_font_b500_16, 0xF0A096, "SVG kapalı (svgsiz ortamı)");
    lv_obj_set_pos(n, 20, 120);
  }
#endif
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 4; c++)
    {
      lv_obj_t *cell = flex(scr, 100, 64, LV_FLEX_FLOW_ROW);
      center_children(cell);
      lv_obj_set_pos(cell, 40 + c * 105, 56 + r * 72);
      icon_in(cell, r, path, 0xFFFFFF);
    }
  return scr;
}

// ---------------------------------------------------------------- screen 5: Giris

static lv_obj_t *build_giris()
{
  lv_obj_t *scr = new_screen(pal(PAL_GIRIS));
  lv_obj_t *content = flex(scr, 480, 266, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_top(content, 22, 0);
  lv_obj_set_style_pad_left(content, 26, 0);
  lv_obj_set_style_pad_right(content, 26, 0);

  lv_obj_t *head = flex(content, LV_PCT(100), LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *title = text(head, &lv_font_sc700_88, 0xFFFFFF, "GİRİŞ");
  lv_obj_set_style_text_letter_space(title, 1, 0);
  lv_obj_t *circ = box(head, 78, 78, 0x2B8F57, LV_RADIUS_CIRCLE);
  lv_obj_set_flex_flow(circ, LV_FLEX_FLOW_ROW);
  center_children(circ);
  icon_in(circ, 0, PATH_B, 0xFFFFFF);

  lv_obj_t *name = text(content, &lv_font_b600_36, 0xFFFFFF, "Ahmet Yılmaz");
  lv_obj_set_style_margin_top(name, 16, 0);
  lv_obj_t *msg = text(content, &lv_font_b500_21, 0xDCEFE3, "Saat 08:57, iyi çalışmalar");
  lv_obj_set_style_margin_top(msg, 8, 0);

  bottom_bar(scr, 0x3E9466, 62);
  return scr;
}

// ---------------------------------------------------------------- screen 6: Kaydedildi

static lv_obj_t *build_kaydedildi()
{
  lv_obj_t *scr = new_screen(pal(PAL_KAYDEDILDI));
  lv_obj_t *content = flex(scr, 480, 266, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_top(content, 24, 0);
  lv_obj_set_style_pad_left(content, 26, 0);
  lv_obj_set_style_pad_right(content, 26, 0);

  lv_obj_t *head = flex(content, LV_PCT(100), LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *title = text(head, &lv_font_sc700_66, 0xFFFFFF, "KAYDEDİLDİ");
  lv_obj_set_style_text_letter_space(title, 1, 0);
  box(head, 70, 70, 0x3B5A6E, LV_RADIUS_CIRCLE); // inbox icon not generated: empty circle

  lv_obj_t *l1 = text(content, &lv_font_b600_24, 0xFFFFFF, "Okutmanız cihazda saklandı");
  lv_obj_set_style_margin_top(l1, 22, 0);
  lv_obj_t *l2 = text(content, &lv_font_b500_18, 0xD3E1EA,
                      "İnternet gelince panele kendiliğinden gönderilecek. Tekrar okutmanıza gerek yok.", 428);
  lv_obj_set_style_margin_top(l2, 8, 0);
  lv_obj_t *l3 = text(content, &lv_font_b400_16, 0xD3E1EA, "Saat 09:12");
  lv_obj_set_style_margin_top(l3, 12, 0);

  bottom_bar(scr, 0x436479, 62);
  return scr;
}

// ---------------------------------------------------------------- screen 7: Bekleme

static lv_obj_t *build_bekleme()
{
  lv_obj_t *scr = new_screen(pal(PAL_ZEMIN));

  lv_obj_t *mainRow = flex(scr, 480, 242, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_top(mainRow, 16, 0);
  lv_obj_set_style_pad_left(mainRow, 16, 0);
  lv_obj_set_style_pad_right(mainRow, 20, 0);
  lv_obj_set_style_pad_column(mainRow, 20, 0);

  // left: stand-in for the QR code (white 180 box, grey 162 square)
  lv_obj_t *left = flex(mainRow, 180, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(left, 6, 0);
  lv_obj_t *qr = box(left, 180, 180, 0xFFFFFF, 10);
  lv_obj_t *qrIn = box(qr, 162, 162, 0x9AA3A0);
  lv_obj_set_pos(qrIn, 9, 9);
  lv_obj_t *cap = text(left, &lv_font_b500_13, pal(PAL_YAZI2), "Telefonla okutun", 180);
  lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);

  // right: clock, date, prompt
  lv_obj_t *right = flex(mainRow, 244, 226, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_bottom(right, 14, 0);
  lv_obj_t *clk = text(right, &lv_font_sc600_92, pal(PAL_YAZI), "08:57");
  lv_obj_set_style_text_letter_space(clk, -1, 0);
  lv_obj_t *date = text(right, &lv_font_b500_20, 0xC9D4CC, "5 Kasım Perşembe");
  lv_obj_set_style_margin_top(date, 4, 0);

  lv_obj_t *prompt = flex(right, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_margin_top(prompt, 22, 0);
  lv_obj_set_style_pad_column(prompt, 10, 0);
  lv_obj_set_flex_align(prompt, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  box(prompt, 36, 36, pal(PAL_KUTU), LV_RADIUS_CIRCLE); // card icon not used here: empty circle
  text(prompt, &lv_font_b600_23, pal(PAL_YAZI), "Kartınızı okutun");
  lv_obj_t *sub = text(right, &lv_font_b400_15, pal(PAL_YAZI2), "ya da QR'ı telefonla tarayın");
  lv_obj_set_style_margin_top(sub, 4, 0);
  lv_obj_set_style_margin_left(sub, 46, 0);

  // status bar
  lv_obj_t *bar = flex(scr, 480, 30, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_bg_color(bar, COL(pal(PAL_ALT)), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_pos(bar, 0, 242);
  lv_obj_set_style_pad_left(bar, 16, 0);
  lv_obj_set_style_pad_right(bar, 16, 0);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  text(bar, &lv_font_b600_13, 0xD8E2DA, "Dağcı Doğal");

  lv_obj_t *grp = flex(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(grp, 14, 0);
  lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *wifi = flex(grp, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(wifi, 5, 0);
  lv_obj_set_flex_align(wifi, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  icon_in(wifi, 2, PATH_B, 0xD8E2DA);
  text(wifi, &lv_font_b400_13, pal(PAL_YAZI2), "Güçlü");

  lv_obj_t *srv = flex(grp, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(srv, 5, 0);
  lv_obj_set_flex_align(srv, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  box(srv, 8, 8, 0x4CC37E, LV_RADIUS_CIRCLE); // server icon not used here: status dot only
  text(srv, &lv_font_b400_13, pal(PAL_YAZI2), "Sunucu bağlı");
  return scr;
}

// ---------------------------------------------------------------- screen 8: KartTanimlama

static lv_obj_t *build_kart_tanimlama()
{
  lv_obj_t *scr = new_screen(pal(PAL_ZEMIN));

  lv_obj_t *top = flex(scr, 480, 44, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_bg_color(top, COL(pal(PAL_ALT)), 0);
  lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_left(top, 16, 0);
  lv_obj_set_style_pad_right(top, 16, 0);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *lg = flex(top, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(lg, 8, 0);
  lv_obj_set_flex_align(lg, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *dot = box(lg, 18, 18, 0, LV_RADIUS_CIRCLE); // card icon not used here: outline only
  lv_obj_set_style_bg_opa(dot, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(dot, 2, 0);
  lv_obj_set_style_border_color(dot, COL(pal(PAL_VURGU)), 0);
  lv_obj_set_style_border_opa(dot, LV_OPA_COVER, 0);
  text(lg, &lv_font_b600_16, 0xD8E2DA, "Kart tanımlama");

  lv_obj_t *badge = flex(top, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_bg_color(badge, COL(pal(PAL_VURGU)), 0);
  lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(badge, 12, 0);
  lv_obj_set_style_pad_hor(badge, 10, 0);
  lv_obj_set_style_pad_ver(badge, 3, 0);
  text(badge, &lv_font_b600_15, pal(PAL_ZEMIN), "42 sn");

  lv_obj_t *track = box(scr, 480, 4, pal(PAL_KUTU));
  lv_obj_set_pos(track, 0, 44);
  box(track, 336, 4, pal(PAL_VURGU));

  lv_obj_t *mid = flex(scr, 480, 166, LV_FLEX_FLOW_ROW);
  lv_obj_set_pos(mid, 0, 48);
  lv_obj_set_style_pad_left(mid, 22, 0);
  lv_obj_set_style_pad_column(mid, 22, 0);
  lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *outer = box(mid, 116, 116, 0x1A3328, LV_RADIUS_CIRCLE);
  lv_obj_set_flex_flow(outer, LV_FLEX_FLOW_ROW);
  center_children(outer);
  box(outer, 84, 84, 0x23443A, LV_RADIUS_CIRCLE); // card icon not used here: empty

  lv_obj_t *col = flex(mid, 298, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 6, 0);
  text(col, &lv_font_b600_32, pal(PAL_YAZI), "Ahmet Yılmaz");
  text(col, &lv_font_b500_19, 0xC9D4CC, "için yeni kartı okuyucuya tutun", 298);
  lv_obj_t *note = text(col, &lv_font_b400_14, pal(PAL_YAZI2), "Bu sırada giriş ve çıkış alınmaz.", 298);
  lv_obj_set_style_margin_top(note, 4, 0);

  lv_obj_t *btn = box(scr, 112, 44, 0, 8);
  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(btn, 2, 0);
  lv_obj_set_style_border_color(btn, COL(0x4C6B5D), 0);
  lv_obj_set_style_border_opa(btn, LV_OPA_COVER, 0);
  lv_obj_set_pos(btn, 480 - 16 - 112, 272 - 14 - 44);
  lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
  center_children(btn);
  text(btn, &lv_font_b600_17, pal(PAL_YAZI), "İptal");
  return scr;
}

// ---------------------------------------------------------------- dispatch

lv_obj_t *screen_build(int idx)
{
  switch (idx)
  {
    case 0: return build_renk();
    case 1: return build_compare();
    case 2: return build_single(PATH_A, "Yalnız A: Lucide font glifi (3 ikon x 4)");
    case 3: return build_single(PATH_B, "Yalnız B: A8 resim + recolor (3 ikon x 4)");
    case 4: return build_single(PATH_C, "Yalnız C: SVG / ThorVG (3 ikon x 4)");
    case 5: return build_giris();
    case 6: return build_kaydedildi();
    case 7: return build_bekleme();
    case 8: return build_kart_tanimlama();
    case 9: return build_t4_klavye();
    case 10: return build_t4_liste();
    case 11: return build_t5_wifi();
    case 12: return build_t6_qr();
    case 13: return build_t7_bulanik();
    default: return build_t8_uzunbas();
  }
}
