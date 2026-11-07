#include "ui_showcase.h"

#ifdef DEV_ALLOW_PLAINTEXT_LAN

#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include "board.h"
#include "fonts/fonts.h"
#include "icons/icons.h"
#include "ui_palette.h"
#include "ui_screens.h"
#include "ui_text.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define STRIP_H 28
#define STAT_H 18
#define PAGES 3
#define SCROLL_STEP 6
#define STATS_MS 5000

static int s_page;
static lv_obj_t *s_title;
static lv_obj_t *s_content;
static lv_obj_t *s_stat;
static uint32_t s_statStart;

static const char *const PAGE_NAMES[PAGES] = {"İkonlar", "Başlıklar", "Kaydırma"};

static lv_obj_t *plain(lv_obj_t *parent)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE); // taps reach the content container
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

static lv_obj_t *icon(lv_obj_t *parent, const lv_image_dsc_t *img, uint32_t color)
{
  lv_obj_t *im = lv_image_create(parent);
  lv_image_set_src(im, img);
  // A8 images take their color from the image recolor style (draw dsc recolor), full opacity.
  lv_obj_set_style_image_recolor(im, lv_color_hex(color), 0);
  lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
  return im;
}

// ---- pages ---------------------------------------------------------------------------

static void page_icons()
{
  lv_obj_set_flex_flow(s_content, LV_FLEX_FLOW_ROW_WRAP);
  for (unsigned i = 0; i <= icons_table_count; i++)
  {
    bool combined = i == icons_table_count; // last cell: the WiFi parts stacked
    lv_obj_t *cell = plain(s_content);
    lv_obj_set_size(cell, 88, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(cell, 4, 0);
    lv_obj_set_style_pad_bottom(cell, 6, 0);

    if (!combined)
    {
      icon(cell, icons_table[i].img, pal::TEXT);
    }
    else
    {
      lv_obj_t *stack = plain(cell);
      lv_obj_set_size(stack, img_wifi_dot_17.header.w, img_wifi_dot_17.header.h);
      lv_obj_set_pos(icon(stack, &img_wifi_dot_17, pal::ACCENT), 0, 0);
      lv_obj_set_pos(icon(stack, &img_wifi_arc1_17, pal::ACCENT), 0, 0);
      lv_obj_set_pos(icon(stack, &img_wifi_arc2_17, pal::ACCENT), 0, 0);
      lv_obj_set_pos(icon(stack, &img_wifi_arc3_17, pal::OUTLINE), 0, 0);
    }
    lv_obj_t *name = label(cell, &lv_font_b400_12, pal::TEXT_MUTED, combined ? "wifi (zayıf)" : icons_table[i].name);
    lv_obj_set_width(name, LV_PCT(100));
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
  }
}

static void heading(const char *fontName, const char *textName, const lv_font_t *font, const char *text)
{
  char tag[64];
  snprintf(tag, sizeof(tag), "%s · %s", fontName, textName);
  label(s_content, &lv_font_b400_12, pal::TEXT_MUTED, tag);
  lv_obj_t *l = label(s_content, font, pal::TEXT, text);
  lv_obj_set_width(l, LV_PCT(100));
}

static bool is_heading_font(const char *f) { return strcmp(f, "sc600_92") == 0 || strncmp(f, "sc700_", 6) == 0; }

#define SC_HEADING(n, f, s) \
  if (is_heading_font(#f)) heading(#f, #n, &lv_font_##f, s);

static void page_headings()
{
  lv_obj_set_flex_flow(s_content, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(s_content, 2, 0);
  UI_TEXTS(SC_HEADING)
  heading("sc600_92", "sample", &lv_font_sc600_92, "08:57");
  heading("sc600_92", "sample", &lv_font_sc600_92, "--:--");
  heading("sc700_64", "sample", &lv_font_sc700_64, "%70");
}

static void page_scroll()
{
  lv_obj_set_flex_flow(s_content, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(s_content, 6, 0);
  lv_obj_set_height(s_content, SCREEN_H - STRIP_H - STAT_H);
  for (int i = 1; i <= 40; i++)
  {
    lv_obj_t *row = plain(s_content);
    lv_obj_set_size(row, LV_PCT(100), 56);
    lv_obj_set_style_bg_color(row, lv_color_hex(pal::SURFACE), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_pos(icon(row, &img_card_20, pal::TEXT_MUTED), 14, 18);
    char buf[48];
    snprintf(buf, sizeof(buf), "Satır %d · DagciDogal_Magaza", i);
    lv_obj_set_pos(label(row, &lv_font_b600_17, pal::TEXT, buf), 48, 8);
    lv_obj_set_pos(label(row, &lv_font_b400_13, pal::TEXT_MUTED, "Kanal 6 · WPA2"), 48, 32);
  }
  BoardDrawStats st;
  board_draw_stats(st, true);
  s_statStart = millis();
}

static void set_page(int page)
{
  if (page < 1 || page > PAGES) page = 1;
  s_page = page;
  lv_obj_clean(s_content);
  lv_obj_set_height(s_content, SCREEN_H - STRIP_H);
  lv_obj_set_style_pad_row(s_content, 0, 0);
  lv_obj_set_style_pad_column(s_content, 0, 0);
  lv_obj_scroll_to_y(s_content, 0, LV_ANIM_OFF);

  char t[48];
  snprintf(t, sizeof(t), "Vitrin %d/%d · %s", page, PAGES, PAGE_NAMES[page - 1]);
  lv_label_set_text(s_title, t);
  if (page == 3) lv_obj_remove_flag(s_stat, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s_stat, LV_OBJ_FLAG_HIDDEN);

  if (page == 1) page_icons();
  else if (page == 2) page_headings();
  else page_scroll();
}

// ---- screen --------------------------------------------------------------------------

static void on_close(lv_event_t *) { screens_close(SCR_SHOWCASE); }
static void on_tap(lv_event_t *) { set_page(s_page + 1); } // CLICKED is not sent after a scroll drag

static void build(lv_obj_t *root)
{
  lv_obj_set_style_bg_color(root, lv_color_hex(pal::GROUND), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

  lv_obj_t *strip = plain(root);
  lv_obj_set_pos(strip, 0, 0);
  lv_obj_set_size(strip, SCREEN_W, STRIP_H);
  lv_obj_set_style_bg_color(strip, lv_color_hex(pal::SURFACE), 0);
  lv_obj_set_style_bg_opa(strip, LV_OPA_COVER, 0);
  s_title = label(strip, &lv_font_b600_16, pal::TEXT, "");
  lv_obj_align(s_title, LV_ALIGN_LEFT_MID, 8, 0);

  lv_obj_t *btn = lv_obj_create(strip);
  lv_obj_remove_style_all(btn);
  lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(btn, 80, STRIP_H);
  lv_obj_align(btn, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(pal::BUTTON_BG), 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  lv_obj_add_event_cb(btn, on_close, LV_EVENT_CLICKED, nullptr);
  lv_obj_center(label(btn, &lv_font_b600_16, pal::TEXT, "Kapat"));

  s_content = lv_obj_create(root);
  lv_obj_remove_style_all(s_content);
  lv_obj_set_pos(s_content, 0, STRIP_H);
  lv_obj_set_size(s_content, SCREEN_W, SCREEN_H - STRIP_H);
  lv_obj_set_scroll_dir(s_content, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(s_content, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_pad_all(s_content, 8, 0);
  lv_obj_add_event_cb(s_content, on_tap, LV_EVENT_CLICKED, nullptr);

  s_stat = label(root, &lv_font_b400_12, pal::ACCENT, "");
  lv_obj_set_width(s_stat, SCREEN_W - 16);
  lv_label_set_long_mode(s_stat, LV_LABEL_LONG_MODE_CLIP);
  lv_obj_set_pos(s_stat, 8, SCREEN_H - STAT_H + 1);
  lv_obj_add_flag(s_stat, LV_OBJ_FLAG_HIDDEN);
}

static void destroyed()
{
  s_title = s_content = s_stat = nullptr;
  s_page = 0;
}

void showcase_open(int page)
{
  screens_register(SCR_SHOWCASE, {build, destroyed});
  if (!screens_open(SCR_SHOWCASE)) return;
  set_page(page);
}

void showcase_close() { screens_close(SCR_SHOWCASE); }

void showcase_tick()
{
  if (!s_content || s_page != 3) return;
  if (lv_obj_get_scroll_bottom(s_content) <= 0) lv_obj_scroll_to_y(s_content, 0, LV_ANIM_OFF);
  else lv_obj_scroll_by(s_content, 0, -SCROLL_STEP, LV_ANIM_OFF);

  uint32_t now = millis();
  if (now - s_statStart < STATS_MS) return;
  BoardDrawStats st;
  board_draw_stats(st, true);
  uint32_t dt = now - s_statStart;
  s_statStart = now;
  char buf[120];
  const char *kind = st.dbl ? "çift" : "tek";
  const char *mem = st.psram ? "psram" : "dahili";
  if (st.frames == 0)
    snprintf(buf, sizeof(buf), "kare yok · tampon %d satır %s %s", st.lines, kind, mem);
  else
    snprintf(buf, sizeof(buf), "%u kare/sn, çizim %.1f ms, itme %.1f ms, tampon %d satır %s %s",
             (unsigned)(st.frames * 1000 / dt), st.renderUs / 1000.0f / st.frames, st.pushUs / 1000.0f / st.frames,
             st.lines, kind, mem);
  if (s_stat) lv_label_set_text(s_stat, buf);
  Serial.printf("[vitrin] %s\n", buf);
}

// ---- missing glyph check -------------------------------------------------------------

// Minimal UTF-8 decoder; advances i and returns the code point (0xFFFD on a malformed byte).
static uint32_t utf8_next(const char *s, size_t &i)
{
  uint8_t c = (uint8_t)s[i++];
  if (c < 0x80) return c;
  int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : -1;
  if (extra < 0) return 0xFFFD;
  uint32_t cp = c & (0x3F >> extra);
  while (extra-- > 0)
  {
    if (((uint8_t)s[i] & 0xC0) != 0x80) return 0xFFFD;
    cp = (cp << 6) | ((uint8_t)s[i++] & 0x3F);
  }
  return cp;
}

static int s_checked, s_missing;

static void check_text(const char *name, const lv_font_t *font, const char *text)
{
  s_checked++;
  size_t i = 0;
  while (text[i])
  {
    uint32_t cp = utf8_next(text, i);
    if (cp == '%' && text[i] && strchr("0123456789.-+ludsxXcf", text[i]))
    {
      // printf conversion: skip up to and including the conversion letter
      while (text[i] && !strchr("dsxXcfu", text[i])) i++;
      if (text[i]) i++;
      continue;
    }
    if (cp <= 0x20) continue; // control characters, line breaks, space
    lv_font_glyph_dsc_t dsc;
    if (!lv_font_get_glyph_dsc(font, &dsc, cp, 0))
    {
      s_missing++;
      Serial.printf("[text] EKSIK %s U+%04X\n", name, (unsigned)cp);
    }
  }
}

#define SC_CHECK(n, f, s) check_text(#n, &lv_font_##f, s);

void ui_text_check()
{
  s_checked = s_missing = 0;
  UI_TEXTS(SC_CHECK)
  Serial.printf("[text] %d metin kontrol edildi, %d eksik\n", s_checked, s_missing);
}

#else

void showcase_open(int) {}
void showcase_close() {}
void showcase_tick() {}
void ui_text_check() {}

#endif
