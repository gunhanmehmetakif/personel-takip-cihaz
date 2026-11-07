// Shared pieces of the interaction tests T4-T8 (keyboard, lists, WiFi scan, QR, blur, long press).
#pragma once
#include <lvgl.h>
#include <stdint.h>
#include "fonts/fonts.h"
#include "palette.h"
#include "screens.h"

// ---------------------------------------------------------------- frame timing (tests.cpp)

// Call once after board_begin(): hooks the display's render events.
void tests_init();
// Call in loop() right after board_poll(): the frame is then fully on the panel (flush done).
void tests_frame_done();

// latencyUs: arm -> frame on the panel. renderUs: first render start of that frame -> frame on the panel.
typedef void (*FrameCb)(uint32_t latencyUs, uint32_t renderUs, void *user);
// The callback runs once, after the next frame that renders something. A new arm replaces the old one.
void tests_arm(FrameCb cb, void *user);
void tests_disarm();

// Frame statistics while scrolling: begin resets and enables, take returns frames and the average
// render+flush time since begin / the last take (false when no frame was drawn), end disables.
void tests_frame_stats_begin();
bool tests_frame_stats_take(uint32_t &frames, uint32_t &avgUs);
void tests_frame_stats_end();

// ASCII name of a key text for the serial log (Turkish letters get names).
const char *tests_ascii_key(const char *txt, char *buf, size_t n);

// ---------------------------------------------------------------- screens (t4_*.cpp ... t8_*.cpp)

lv_obj_t *build_t4_klavye();
lv_obj_t *build_t4_liste();
lv_obj_t *build_t5_wifi();
lv_obj_t *build_t6_qr();
lv_obj_t *build_t7_bulanik();
lv_obj_t *build_t8_uzunbas();

// ---------------------------------------------------------------- network list (t4_liste.cpp), reused by T5

struct NetRow
{
  char name[34]; // UTF-8, already free of glyphs the font lacks
  uint8_t level; // 1 = Zayif, 2 = Orta, 3 = Guclu
  bool lock;
};

// Scrollable list of 44 px rows; scroll frame statistics are logged ("kaydirma: ...") while it scrolls.
lv_obj_t *net_list_create(lv_obj_t *parent, int x, int y, int w, int h);
void net_list_fill(lv_obj_t *list, const NetRow *rows, int n);

// ---------------------------------------------------------------- QR (t6_qr.cpp), reused by T7

struct QrInfo
{
  int boxPx;      // real side of the white box
  int modules;    // modules per side (QR version dependent)
  int scale;      // px per module
  float quiet;    // quiet zone in modules (each side)
  uint32_t uretUs; // lv_qrcode_update() time
};
// Contract §3 shaped content with the given window number.
void qr_content(char *buf, size_t n, uint32_t window);
// White box (no quiet zone beyond the box) holding a dark #11241C QR; box side is target px, or the
// next whole multiple of (modules + 8) * scale when that is at most 4 px larger. Position is the caller's.
lv_obj_t *qr_box_create(lv_obj_t *parent, int target, const char *data, QrInfo *info);

// ---------------------------------------------------------------- small builders

#define TC(h) lv_color_hex(h)

static inline lv_obj_t *th_screen(uint32_t bg)
{
  lv_obj_t *s = lv_obj_create(NULL);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(s, TC(bg), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_all(s, 0, 0);
  return s;
}

static inline lv_obj_t *th_box(lv_obj_t *p, int w, int h, uint32_t bg, int radius = 0)
{
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, TC(bg), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}

static inline lv_obj_t *th_label(lv_obj_t *p, const lv_font_t *f, uint32_t color, const char *s,
                                 int w = LV_SIZE_CONTENT)
{
  lv_obj_t *l = lv_label_create(p);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, TC(color), 0);
  if (w != LV_SIZE_CONTENT) lv_obj_set_width(l, w);
  lv_label_set_text(l, s);
  return l;
}

static inline lv_obj_t *th_button(lv_obj_t *p, int x, int y, int w, int h, const char *label, const lv_font_t *f,
                                  lv_event_cb_t cb, void *user = NULL, uint32_t bg = 0x2A4A3B)
{
  lv_obj_t *b = lv_button_create(p);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, w, h);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_style_bg_color(b, TC(bg), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, TC(0x3E6B55), LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  th_label(b, f, 0xF1EEE4, label);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  return b;
}

// Outline style like the "Yeniden tara" button of the design (transparent, 1.5 px border).
static inline void th_outline(lv_obj_t *b)
{
  lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(b, 2, 0);
  lv_obj_set_style_border_color(b, TC(0x4C6B5D), 0);
  lv_obj_set_style_border_opa(b, LV_OPA_COVER, 0);
}

static inline void th_on_next(lv_event_t *)
{
  screen_request_next();
}

// Top right, 44 px tall: these screens do not advance on tap.
static inline lv_obj_t *th_next_button(lv_obj_t *scr)
{
  return th_button(scr, 480 - 8 - 84, 8, 84, 44, "Sonraki", &lv_font_b600_15, th_on_next);
}

// Runs cb when the screen object is deleted (timers and armed measurements must not outlive it).
static inline void th_on_delete(lv_obj_t *scr, lv_event_cb_t cb)
{
  lv_obj_add_event_cb(scr, cb, LV_EVENT_DELETE, NULL);
}
