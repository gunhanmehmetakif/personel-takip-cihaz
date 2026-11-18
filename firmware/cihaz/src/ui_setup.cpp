#include "ui_setup.h"
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include "fonts/fonts.h"
#include "icons/icons.h"
#include "net.h"
#include "session.h"
#include "settings.h"
#include "timekeeper.h"
#include "ui_palette.h"
#include "ui_screens.h"
#include "ui_text.h"
#include "url.h"
#include "version.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define BOOT_WAIT_MS 20000  // boot page gives up and shows the normal screen
#define BOOT_HOLD_MS 700    // all steps done: keep the page this long
#define SCAN_GIVEUP_MS 20000
#define PAIR_GIVEUP_MS 30000
#define MAX_NETS 24
#define CODE_LEN 8

enum Page : uint8_t
{
  P_BOOT,
  P_WIFI_LIST,
  P_WIFI_PASS,
  P_WIFI_CONNECTING,
  P_WIFI_FAIL,
  P_PAIR,
  P_SERVER,
};

enum KbKind : uint8_t
{
  KB_PASS,
  KB_SERVER,
};

enum ScanState : uint8_t
{
  SC_IDLE,
  SC_RUNNING,
  SC_DONE,
  SC_FAILED,
};

enum BtnStyle : uint8_t
{
  BTN_PRIMARY,
  BTN_OUTLINE,
  BTN_KEY,
  BTN_KEY_ALT,
};

// ---- flow state ---------------------------------------------------------------------------

static Page s_page = P_BOOT;
static Page s_next;
static bool s_goPending;
static bool s_closable;    // opened from outside: first-level pages get a back button
static bool s_serverExit;  // the server page was the entry page: back closes the flow
static uint32_t s_pageStart;
static uint32_t s_linkOkAt;

static NetScanItem s_nets[MAX_NETS];
static char s_netNames[MAX_NETS][36]; // sanitized for the list font
static int s_netCount;
static ScanState s_scan;
static uint32_t s_scanAt;

static char s_ssid[33]; // network picked in the list
static bool s_secure;
static char s_pass[65]; // password being tried; wiped as soon as it is saved or abandoned
static uint16_t s_wifiTryId;
static WifiReason s_wifiFailReason = WR_OTHER;

static char s_code[CODE_LEN + 1];
static int s_codeLen;
static uint8_t s_pairErr; // 0 none, 1 code rejected, 2 server unreachable
static bool s_pairBusy;
static uint32_t s_pairAt;

// ---- widgets of the open page (cleared whenever the page changes) --------------------------

struct StepRow
{
  lv_obj_t *done, *spin, *wait, *detail;
  int8_t state; // -1 unset, 0 waiting, 1 running, 2 done
  char text[40];
};
static StepRow s_steps[3];

static lv_obj_t *s_listBox;
static lv_obj_t *s_kb, *s_ta, *s_eye, *s_prompt;
static KbKind s_kbKind;
static lv_obj_t *s_cells[CODE_LEN];
static lv_obj_t *s_pairHint, *s_pairBtn, *s_pairBtnLbl;

static void forget_widgets()
{
  memset(s_steps, 0, sizeof(s_steps));
  for (StepRow &r : s_steps) r.state = -1;
  s_listBox = nullptr;
  s_kb = s_ta = s_eye = s_prompt = nullptr;
  memset(s_cells, 0, sizeof(s_cells));
  s_pairHint = s_pairBtn = s_pairBtnLbl = nullptr;
}

// ---- small builders -------------------------------------------------------------------------

static lv_obj_t *plain(lv_obj_t *parent)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t *box(lv_obj_t *parent, int w, int h, uint32_t color, int radius)
{
  lv_obj_t *o = plain(parent);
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

// Wrapping label of a fixed width.
static lv_obj_t *para(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text, int w)
{
  lv_obj_t *l = label(parent, font, color, text);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(l, w);
  return l;
}

// One line, cut with "..." at the width.
static lv_obj_t *line(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text, int w)
{
  lv_obj_t *l = label(parent, font, color, text);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(l, w);
  return l;
}

static lv_obj_t *icon(lv_obj_t *parent, const lv_image_dsc_t *img, uint32_t color)
{
  lv_obj_t *im = lv_image_create(parent);
  lv_image_set_src(im, img);
  lv_obj_set_style_image_recolor(im, lv_color_hex(color), 0);
  lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
  return im;
}

static void recolor_icon(lv_obj_t *im, uint32_t color) { lv_obj_set_style_image_recolor(im, lv_color_hex(color), 0); }

// Button of a given look; the caller adds the label / icon (centered by the flex layout).
static lv_obj_t *btn(lv_obj_t *parent, int w, int h, BtnStyle st, lv_event_cb_t cb, void *ud)
{
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, st == BTN_KEY ? 6 : 8, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  switch (st)
  {
  case BTN_PRIMARY:
    lv_obj_set_style_bg_color(b, lv_color_hex(pal::PRIMARY_BUTTON_BG), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(pal::ACCENT), LV_STATE_PRESSED);
    break;
  case BTN_OUTLINE:
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(pal::OUTLINE), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(pal::BUTTON_BG), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    break;
  case BTN_KEY:
  case BTN_KEY_ALT:
    lv_obj_set_style_bg_color(b, lv_color_hex(st == BTN_KEY ? pal::BUTTON_BG : pal::KEY_BG), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x3E6B55), LV_STATE_PRESSED);
    break;
  }
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  return b;
}

static lv_obj_t *btn_text(lv_obj_t *b, const lv_font_t *font, uint32_t color, const char *text)
{
  return label(b, font, color, text);
}

static lv_obj_t *back_button(lv_obj_t *parent, lv_event_cb_t cb)
{
  lv_obj_t *b = btn(parent, 44, 44, BTN_OUTLINE, cb, nullptr);
  icon(b, &img_chevron_left_20, pal::TEXT);
  return b;
}

static lv_obj_t *spinner(lv_obj_t *parent, int size, int arcW)
{
  lv_obj_t *sp = lv_spinner_create(parent);
  lv_obj_set_size(sp, size, size);
  lv_spinner_set_anim_params(sp, 1000, 90);
  lv_obj_remove_flag(sp, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(sp, arcW, LV_PART_MAIN);
  lv_obj_set_style_arc_color(sp, lv_color_hex(pal::SPINNER_TRACK), LV_PART_MAIN);
  lv_obj_set_style_arc_width(sp, arcW, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(sp, lv_color_hex(pal::ACCENT), LV_PART_INDICATOR);
  return sp;
}

static lv_obj_t *new_page(lv_obj_t *root)
{
  lv_obj_t *p = plain(root);
  lv_obj_set_pos(p, 0, 0);
  lv_obj_set_size(p, SCREEN_W, SCREEN_H);
  return p;
}

// ---- text helpers -----------------------------------------------------------------------------

static bool glyph_ok(const lv_font_t *font, uint32_t cp)
{
  lv_font_glyph_dsc_t d;
  return lv_font_get_glyph_dsc(font, &d, cp, 0);
}

// Copies an SSID for display: characters the font lacks and malformed bytes become '?'.
static void sanitize(const char *in, char *out, size_t cap, const lv_font_t *font)
{
  size_t o = 0;
  const uint8_t *p = (const uint8_t *)in;
  while (*p && o + 1 < cap)
  {
    int len = 1;
    uint32_t cp = p[0];
    if (p[0] >= 0xC2 && p[0] <= 0xDF) len = 2;
    else if (p[0] >= 0xE0 && p[0] <= 0xEF) len = 3;
    else if (p[0] >= 0xF0 && p[0] <= 0xF4) len = 4;
    else if (p[0] >= 0x80) len = 0;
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
    if (ok && cp >= 0x20 && cp != 0x7F && glyph_ok(font, cp))
    {
      if (o + len >= cap) break;
      for (int i = 0; i < len; i++) out[o++] = (char)p[i];
    }
    else out[o++] = '?';
    p += len;
  }
  out[o] = 0;
}

static int signal_level(int rssi) { return rssi >= -60 ? 3 : (rssi >= -70 ? 2 : 1); }

static void go(Page p)
{
  s_next = p;
  s_goPending = true;
}

static void wipe_pass() { memset(s_pass, 0, sizeof(s_pass)); }

static void cancel_wifi_try()
{
  if (!s_wifiTryId) return;
  s_wifiTryId = 0;
  net_wifi_try_cancel();
}

// ---- keyboards --------------------------------------------------------------------------------

// Control flags: KEY = letter key, FUNC = function key (checked look), GAP = hidden spacer. Low bits: relative width.
static constexpr lv_buttonmatrix_ctrl_t KEY(int w) { return (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_NO_REPEAT | w); }
static constexpr lv_buttonmatrix_ctrl_t FUNC(int w)
{
  return (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_NO_REPEAT | w);
}
static constexpr lv_buttonmatrix_ctrl_t GAP(int w)
{
  return (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_HIDDEN | LV_BUTTONMATRIX_CTRL_NO_REPEAT | w);
}

static constexpr int KB_ROW = 43; // measured on the panel (ekran-testi T4a)
static constexpr int KB_GAP = 4;
static constexpr int KB_MARGIN = 4;
static constexpr int KB_H = 4 * KB_ROW + 3 * KB_GAP;

// Password keyboard (Turkish letters + symbols layer).
static const char *const MAP_PASS_LOWER[] = {
    "q", "w", "e", "r", "t", "y", "u", "ı", "o", "p", "ğ", "ü", "\n",
    " ", "a", "s", "d", "f", "g", "h", "j", "k", "l", "ş", "i", " ", "\n",
    "Shift", "z", "x", "c", "v", "b", "n", "m", "ö", "ç", T_SETUP_KEY_DELETE, "\n",
    "123", ".", T_SETUP_KEY_SPACE, "_", T_SETUP_KEY_CONNECT, ""};
static const char *const MAP_PASS_UPPER[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Ğ", "Ü", "\n",
    " ", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ş", "İ", " ", "\n",
    "SHIFT", "Z", "X", "C", "V", "B", "N", "M", "Ö", "Ç", T_SETUP_KEY_DELETE, "\n",
    "123", ".", T_SETUP_KEY_SPACE, "_", T_SETUP_KEY_CONNECT, ""};
static const char *const MAP_PASS_NUM[] = {
    " ", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", " ", "\n",
    " ", "!", "@", "#", "$", "%", "&", "*", "(", ")", "-", " ", "\n",
    " ", "+", "=", "?", "/", ":", ";", ",", "'", "\"", T_SETUP_KEY_DELETE, "\n",
    "abc", ".", T_SETUP_KEY_SPACE, "_", T_SETUP_KEY_CONNECT, ""};
static const lv_buttonmatrix_ctrl_t CTRL_PASS_LETTERS[] = {
    KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4),
    GAP(2), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(2),
    FUNC(6), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(6),
    FUNC(3), KEY(2), KEY(10), KEY(2), KEY(5)};
static const lv_buttonmatrix_ctrl_t CTRL_PASS_NUM[] = {
    GAP(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(4),
    GAP(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(4),
    GAP(6), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(6),
    FUNC(3), KEY(2), KEY(10), KEY(2), KEY(5)};

// Server address keyboard (lower case ASCII; a "https://" key; symbols layer).
static const char *const MAP_SRV_LOWER[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    " ", "a", "s", "d", "f", "g", "h", "j", "k", "l", " ", "\n",
    "123", "z", "x", "c", "v", "b", "n", "m", T_SETUP_KEY_DELETE, "\n",
    "https://", ".", "/", ":", "-", T_SETUP_KEY_SAVE, ""};
static const char *const MAP_SRV_NUM[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    " ", "-", "_", ".", "/", ":", "?", "=", "&", "%", " ", "\n",
    "abc", "@", "#", "+", "~", "!", ";", ",", T_SETUP_KEY_DELETE, "\n",
    "https://", ".", "/", ":", "-", T_SETUP_KEY_SAVE, ""};
static const lv_buttonmatrix_ctrl_t CTRL_SRV_LETTERS[] = {
    KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4),
    GAP(2), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(2),
    FUNC(6), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(6),
    KEY(8), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(11)};
static const lv_buttonmatrix_ctrl_t CTRL_SRV_NUM[] = {
    KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4),
    GAP(2), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(2),
    FUNC(6), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(6),
    KEY(8), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(11)};

static void on_connect_pressed();
static void on_save_pressed();

static void on_kb_key(lv_event_t *)
{
  if (!s_kb || !s_ta) return;
  uint32_t id = lv_buttonmatrix_get_selected_button(s_kb);
  if (id == LV_BUTTONMATRIX_BUTTON_NONE) return;
  const char *txt = lv_buttonmatrix_get_button_text(s_kb, id);
  if (!txt) return;

  lv_keyboard_mode_t mode = lv_keyboard_get_mode(s_kb);
  bool pass = s_kbKind == KB_PASS;
  if (pass && !strcmp(txt, "Shift")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_2);
  else if (pass && !strcmp(txt, "SHIFT")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1);
  else if (!strcmp(txt, "123")) lv_keyboard_set_mode(s_kb, pass ? LV_KEYBOARD_MODE_USER_3 : LV_KEYBOARD_MODE_USER_2);
  else if (!strcmp(txt, "abc")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1);
  else if (!strcmp(txt, T_SETUP_KEY_DELETE)) lv_textarea_delete_char(s_ta);
  else if (!strcmp(txt, T_SETUP_KEY_CONNECT)) on_connect_pressed();
  else if (!strcmp(txt, T_SETUP_KEY_SAVE)) on_save_pressed();
  else
  {
    lv_textarea_add_text(s_ta, !strcmp(txt, T_SETUP_KEY_SPACE) ? " " : txt);
    if (pass && mode == LV_KEYBOARD_MODE_USER_2) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1); // one-shot shift
  }
}

// Bağlan / Kaydet: primary fill and dark text; boşluk: muted text (the button matrix has no per-button style).
static void on_kb_draw_task(lv_event_t *e)
{
  if (!s_kb) return;
  lv_draw_task_t *t = lv_event_get_draw_task(e);
  lv_draw_dsc_base_t *base = (lv_draw_dsc_base_t *)lv_draw_task_get_draw_dsc(t);
  if (base->part != LV_PART_ITEMS) return;
  const char *txt = lv_buttonmatrix_get_button_text(s_kb, base->id1);
  if (!txt) return;
  bool action = !strcmp(txt, T_SETUP_KEY_CONNECT) || !strcmp(txt, T_SETUP_KEY_SAVE);
  bool space = !strcmp(txt, T_SETUP_KEY_SPACE);
  if (!action && !space) return;
  lv_draw_task_type_t type = lv_draw_task_get_type(t);
  if (type == LV_DRAW_TASK_TYPE_FILL && action)
  {
    bool pressed = lv_obj_has_state(s_kb, LV_STATE_PRESSED) && lv_buttonmatrix_get_selected_button(s_kb) == base->id1;
    lv_draw_task_get_fill_dsc(t)->color = lv_color_hex(pressed ? pal::ACCENT : pal::PRIMARY_BUTTON_BG);
  }
  else if (type == LV_DRAW_TASK_TYPE_LABEL)
  {
    lv_draw_task_get_label_dsc(t)->color = lv_color_hex(action ? pal::ON_ACCENT : pal::TEXT_MUTED);
  }
}

static lv_obj_t *make_keyboard(lv_obj_t *parent, lv_obj_t *ta, KbKind kind)
{
  s_kbKind = kind;
  lv_obj_t *kb = lv_keyboard_create(parent);
  lv_obj_remove_event_cb(kb, lv_keyboard_def_event_cb);
  if (kind == KB_PASS)
  {
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_1, MAP_PASS_LOWER, CTRL_PASS_LETTERS);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_2, MAP_PASS_UPPER, CTRL_PASS_LETTERS);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_3, MAP_PASS_NUM, CTRL_PASS_NUM);
  }
  else
  {
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_1, MAP_SRV_LOWER, CTRL_SRV_LETTERS);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_2, MAP_SRV_NUM, CTRL_SRV_NUM);
  }
  lv_keyboard_set_popovers(kb, false);
  lv_keyboard_set_textarea(kb, ta);
  lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_1);
  // lv_keyboard_create() aligns to the bottom; a later set_pos would only add an offset, so align explicitly.
  lv_obj_set_size(kb, 464, KB_H);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, -KB_MARGIN);
  lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(kb, 0, 0);
  lv_obj_set_style_pad_all(kb, 0, 0);
  lv_obj_set_style_pad_row(kb, KB_GAP, 0);
  lv_obj_set_style_pad_column(kb, KB_GAP, 0);
  lv_obj_set_style_bg_color(kb, lv_color_hex(pal::BUTTON_BG), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_radius(kb, 6, LV_PART_ITEMS);
  lv_obj_set_style_border_width(kb, 0, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
  lv_obj_set_style_text_font(kb, &lv_font_b500_18, LV_PART_ITEMS);
  lv_obj_set_style_text_color(kb, lv_color_hex(pal::TEXT), LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kb, lv_color_hex(pal::KEY_BG), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(kb, lv_color_hex(pal::TEXT), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(kb, lv_color_hex(0x3E6B55), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_add_flag(kb, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
  lv_obj_add_event_cb(kb, on_kb_key, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(kb, on_kb_draw_task, LV_EVENT_DRAW_TASK_ADDED, nullptr);
  return kb;
}

// Single line input box (design: 30 px high, dark fill, accent border).
static lv_obj_t *make_input(lv_obj_t *parent, int x, int y, int w, bool password, int maxLen)
{
  lv_obj_t *ta = lv_textarea_create(parent);
  lv_obj_set_size(ta, w, 30);
  lv_obj_set_pos(ta, x, y);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_max_length(ta, maxLen);
  if (password)
  {
    lv_textarea_set_password_mode(ta, true);
    lv_textarea_set_password_show_time(ta, 0);
    lv_textarea_set_password_bullet(ta, glyph_ok(&lv_font_b400_18, 0x2022) ? "•" : "*");
  }
  lv_obj_set_style_bg_color(ta, lv_color_hex(pal::ON_ACCENT), 0);
  lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(ta, 6, 0);
  lv_obj_set_style_border_width(ta, 2, 0);
  lv_obj_set_style_border_color(ta, lv_color_hex(pal::ACCENT), 0);
  lv_obj_set_style_outline_width(ta, 0, 0);
  lv_obj_set_style_pad_hor(ta, 10, 0);
  lv_obj_set_style_pad_ver(ta, 3, 0);
  lv_obj_set_style_text_font(ta, &lv_font_b400_18, 0);
  lv_obj_set_style_text_color(ta, lv_color_hex(pal::TEXT), 0);
  if (password) lv_obj_set_style_text_letter_space(ta, 2, 0);
  lv_obj_remove_flag(ta, LV_OBJ_FLAG_CLICKABLE);
  return ta;
}

// ---- boot page (Acilis) -----------------------------------------------------------------------

static void build_boot(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);
  lv_obj_set_flex_flow(page, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(page, 26, 0);
  lv_obj_set_style_pad_column(page, 28, 0);

  lv_obj_t *left = plain(page);
  lv_obj_set_size(left, 170, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(left, 6, 0);
  para(left, &lv_font_sc700_40, pal::TEXT, T_SETUP_BRAND, 170);
  para(left, &lv_font_b500_16, pal::TEXT_MUTED, T_SETUP_BRAND_SUB, 170);

  lv_obj_t *right = plain(page);
  lv_obj_set_height(right, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(right, 1);
  lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(right, 8, 0);

  const char *names[3] = {T_SETUP_STEP_WIFI, T_SETUP_STEP_TIME, T_SETUP_STEP_SERVER};
  for (int i = 0; i < 3; i++)
  {
    lv_obj_t *row = box(right, LV_PCT(100), 50, pal::SURFACE, 8);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(row, 14, 0);
    lv_obj_set_style_pad_column(row, 12, 0);

    lv_obj_t *slot = plain(row);
    lv_obj_set_size(slot, 26, 26);
    StepRow &r = s_steps[i];
    r.done = box(slot, 26, 26, pal::IN_ICON_BG, 13);
    lv_obj_center(icon(r.done, &img_check_16, pal::ON_COLOR));
    r.spin = spinner(slot, 26, 3);
    r.wait = box(slot, 26, 26, pal::SURFACE, 13);
    lv_obj_set_style_border_width(r.wait, 3, 0);
    lv_obj_set_style_border_color(r.wait, lv_color_hex(pal::SPINNER_TRACK), 0);
    lv_obj_add_flag(r.done, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(r.spin, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *col = plain(row);
    lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    label(col, &lv_font_b600_16, pal::TEXT, names[i]);
    r.detail = line(col, &lv_font_b400_13, pal::TEXT_MUTED, "", 190);
    r.state = -1;
  }

  char ver[24];
  snprintf(ver, sizeof(ver), T_SETUP_VERSION_FMT, FW_VERSION);
  lv_obj_t *vl = label(page, &lv_font_b400_12, pal::TEXT_FAINT, ver);
  lv_obj_add_flag(vl, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(vl, LV_ALIGN_BOTTOM_LEFT, 26, -12);
}

static void step_set(int i, int8_t state, const char *detail)
{
  StepRow &r = s_steps[i];
  if (!r.done) return;
  if (r.state != state)
  {
    r.state = state;
    if (state == 2) lv_obj_remove_flag(r.done, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(r.done, LV_OBJ_FLAG_HIDDEN);
    if (state == 1) lv_obj_remove_flag(r.spin, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(r.spin, LV_OBJ_FLAG_HIDDEN);
    if (state == 0) lv_obj_remove_flag(r.wait, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(r.wait, LV_OBJ_FLAG_HIDDEN);
  }
  if (strcmp(r.text, detail) != 0)
  {
    snprintf(r.text, sizeof(r.text), "%s", detail);
    lv_label_set_text(r.detail, r.text);
  }
}

static void boot_tick(uint32_t now)
{
  NetStatus ns = net_status();
  if (!g_set.ssid[0])
  {
    go(P_WIFI_LIST);
    return;
  }
  if (ns.wifiUp && !g_set.paired)
  {
    go(P_PAIR);
    return;
  }

  char ssidShown[40];
  sanitize(g_set.ssid, ssidShown, sizeof(ssidShown), &lv_font_b400_13);
  step_set(0, ns.wifiUp ? 2 : 1, ns.wifiUp ? ssidShown : T_SETUP_D_CONNECTING);

  uint32_t unixNow = time_unix();
  struct tm tm;
  if (unixNow && time_local(unixNow, tm))
  {
    char t[16];
    snprintf(t, sizeof(t), T_SETUP_D_TIME_FMT, tm.tm_hour, tm.tm_min);
    step_set(1, 2, t);
  }
  else step_set(1, ns.wifiUp ? 1 : 0, ns.wifiUp ? T_SETUP_D_CONNECTING : T_SETUP_D_WAIT);

  bool link = session_link_ready();
  step_set(2, link ? 2 : (ns.wifiUp ? 1 : 0), link ? T_SETUP_D_CONNECTED : (ns.wifiUp ? T_SETUP_D_CONNECTING : T_SETUP_D_WAIT));

  if (link)
  {
    if (!s_linkOkAt) s_linkOkAt = now;
    if (now - s_linkOkAt >= BOOT_HOLD_MS) setup_close();
    return;
  }
  s_linkOkAt = 0;
  if (now - s_pageStart >= BOOT_WAIT_MS)
  {
    // Paired devices fall back to the normal screen and keep retrying. An unpaired one cannot do anything
    // useful there, so it offers the WiFi list again (the saved network may be gone).
    if (g_set.paired) setup_close();
    else go(P_WIFI_LIST);
  }
}

// ---- WiFi list (WifiSecimi) -------------------------------------------------------------------

static void on_back_close(lv_event_t *) { setup_close(); }

static void start_scan()
{
  s_scan = net_scan_start() ? SC_RUNNING : SC_FAILED;
  s_scanAt = millis();
  s_netCount = 0;
}

static void on_rescan(lv_event_t *);
static void on_pick(lv_event_t *e);

static void list_message(const char *text)
{
  lv_obj_t *l = label(s_listBox, &lv_font_b600_17, pal::TEXT_MUTED, text);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(l, LV_PCT(100));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(l, 50, 0);
}

static void render_list()
{
  if (!s_listBox) return;
  lv_obj_clean(s_listBox);
  if (s_scan == SC_RUNNING || s_scan == SC_IDLE)
  {
    list_message(T_SETUP_SCANNING);
    return;
  }
  if (s_scan == SC_FAILED)
  {
    list_message(T_SETUP_SCAN_FAIL);
    return;
  }
  if (s_netCount == 0)
  {
    list_message(T_SETUP_SCAN_EMPTY);
    return;
  }
  for (int i = 0; i < s_netCount; i++)
  {
    const NetScanItem &n = s_nets[i];
    lv_obj_t *row = btn(s_listBox, LV_PCT(100), 44, BTN_KEY, on_pick, (void *)(intptr_t)i);
    lv_obj_set_style_bg_color(row, lv_color_hex(pal::SURFACE), 0);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_style_pad_hor(row, 14, 0);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int level = signal_level(n.rssi);
    lv_obj_t *sig = plain(row);
    lv_obj_set_size(sig, 17, 17);
    const lv_image_dsc_t *parts[4] = {&img_wifi_dot_17, &img_wifi_arc1_17, &img_wifi_arc2_17, &img_wifi_arc3_17};
    for (int k = 0; k < 4; k++)
    {
      lv_obj_t *im = icon(sig, parts[k], k <= level ? pal::ACCENT : pal::DIVIDER);
      lv_obj_set_pos(im, 0, 0);
    }

    lv_obj_t *name = label(row, &lv_font_b600_17, pal::TEXT, s_netNames[i]);
    lv_obj_set_flex_grow(name, 1);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_CLIP);
    label(row, &lv_font_b400_13, pal::TEXT_MUTED, level >= 3 ? T_WIFI_STRONG : (level == 2 ? T_WIFI_MEDIUM : T_WIFI_WEAK));
    if (n.secure) icon(row, &img_lock_16, pal::TEXT_MUTED);
    else lv_obj_set_size(plain(row), 16, 16); // keeps the columns aligned
  }
}

static void build_wifi_list(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);
  lv_obj_t *header = plain(page);
  lv_obj_set_pos(header, 16, 10);
  lv_obj_set_size(header, 448, 52);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *left = plain(header);
  lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(left, 10, 0);
  if (s_closable) back_button(left, on_back_close);
  lv_obj_t *titles = plain(left);
  lv_obj_set_size(titles, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(titles, LV_FLEX_FLOW_COLUMN);
  label(titles, &lv_font_b500_13, pal::TEXT_MUTED, T_SETUP_STEP_1);
  label(titles, &lv_font_b600_22, pal::TEXT, T_SETUP_WIFI_TITLE);

  lv_obj_t *re = btn(header, LV_SIZE_CONTENT, 44, BTN_OUTLINE, on_rescan, nullptr);
  lv_obj_set_style_pad_hor(re, 14, 0);
  lv_obj_set_style_pad_column(re, 8, 0);
  icon(re, &img_refresh_16, pal::TEXT);
  btn_text(re, &lv_font_b600_15, pal::TEXT, T_SETUP_RESCAN);

  s_listBox = lv_obj_create(page);
  lv_obj_remove_style_all(s_listBox);
  lv_obj_set_pos(s_listBox, 16, 70);
  lv_obj_set_size(s_listBox, 448, SCREEN_H - 70 - 8);
  lv_obj_set_flex_flow(s_listBox, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(s_listBox, 4, 0);
  lv_obj_set_scroll_dir(s_listBox, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(s_listBox, LV_SCROLLBAR_MODE_OFF);

  if (s_scan == SC_IDLE) start_scan();
  render_list();
}

static void connect_to_selected()
{
  cancel_wifi_try();
  s_wifiTryId = net_wifi_try(s_ssid, s_pass);
  if (!s_wifiTryId)
  {
    s_wifiFailReason = WR_OTHER;
    go(P_WIFI_FAIL);
    return;
  }
  go(P_WIFI_CONNECTING);
}

static void on_rescan(lv_event_t *)
{
  if (s_scan == SC_RUNNING) return;
  start_scan();
  render_list();
}

static void on_pick(lv_event_t *e)
{
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < 0 || i >= s_netCount) return;
  snprintf(s_ssid, sizeof(s_ssid), "%s", s_nets[i].ssid);
  s_secure = s_nets[i].secure;
  wipe_pass();
  if (s_secure) go(P_WIFI_PASS);
  else connect_to_selected();
}

// ---- WiFi password (WifiSifre) ------------------------------------------------------------------

static void on_pass_back(lv_event_t *)
{
  if (s_ta) lv_textarea_set_text(s_ta, "");
  go(P_WIFI_LIST);
}

static void on_eye(lv_event_t *)
{
  if (!s_ta || !s_eye) return;
  bool hidden = lv_textarea_get_password_mode(s_ta);
  lv_textarea_set_password_mode(s_ta, !hidden);
  recolor_icon(lv_obj_get_child(s_eye, 0), hidden ? pal::ACCENT : pal::TEXT_MUTED);
}

static void on_connect_pressed()
{
  if (s_page != P_WIFI_PASS || !s_ta) return;
  const char *text = lv_textarea_get_text(s_ta);
  size_t n = strlen(text);
  if (n == 0 || n >= sizeof(s_pass)) return;
  memcpy(s_pass, text, n + 1);
  lv_textarea_set_text(s_ta, "");
  connect_to_selected();
}

static void build_wifi_pass(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);
  lv_obj_t *back = back_button(page, on_pass_back);
  lv_obj_set_pos(back, 8, 8);

  char shown[40], cap[96];
  sanitize(s_ssid, shown, sizeof(shown), &lv_font_b500_12);
  snprintf(cap, sizeof(cap), T_SETUP_PASS_LABEL_FMT, shown);
  lv_obj_t *l = line(page, &lv_font_b500_12, pal::TEXT_MUTED, cap, 412);
  lv_obj_set_pos(l, 60, 8);

  s_ta = make_input(page, 60, 24, 412, true, (int)sizeof(s_pass) - 1);
  s_eye = btn(page, 30, 26, BTN_KEY, on_eye, nullptr);
  lv_obj_set_style_bg_opa(s_eye, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(s_eye, LV_OPA_TRANSP, LV_STATE_PRESSED);
  icon(s_eye, &img_eye_18, pal::TEXT_MUTED);
  lv_obj_set_pos(s_eye, 472 - 4 - 30, 26);

  s_kb = make_keyboard(page, s_ta, KB_PASS);
}

// ---- connecting / failed ----------------------------------------------------------------------

static void on_connecting_cancel(lv_event_t *)
{
  cancel_wifi_try();
  wipe_pass();
  go(P_WIFI_LIST);
}

static void build_wifi_connecting(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);
  lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_ver(page, 14, 0);
  lv_obj_set_style_pad_hor(page, 16, 0);
  label(page, &lv_font_b500_13, pal::TEXT_MUTED, T_SETUP_STEP_2);

  lv_obj_t *mid = plain(page);
  lv_obj_set_width(mid, LV_PCT(100));
  lv_obj_set_flex_grow(mid, 1);
  lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(mid, 6, 0);
  lv_obj_set_style_pad_column(mid, 20, 0);
  spinner(mid, 92, 8);
  lv_obj_t *col = plain(mid);
  lv_obj_set_size(col, 330, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 6, 0);
  char shown[40];
  sanitize(s_ssid, shown, sizeof(shown), &lv_font_b600_17);
  label(col, &lv_font_b600_24, pal::TEXT, T_SETUP_CONNECTING);
  line(col, &lv_font_b600_17, pal::ACCENT, shown, 330);

  lv_obj_t *row = plain(page);
  lv_obj_set_size(row, LV_PCT(100), 44);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *cancel = btn(row, LV_SIZE_CONTENT, 44, BTN_OUTLINE, on_connecting_cancel, nullptr);
  lv_obj_set_style_pad_hor(cancel, 18, 0);
  btn_text(cancel, &lv_font_b600_16, pal::TEXT, T_SETUP_CANCEL);
}

static void on_fail_other(lv_event_t *)
{
  cancel_wifi_try();
  wipe_pass();
  go(P_WIFI_LIST);
}

static void on_fail_retry(lv_event_t *)
{
  cancel_wifi_try();
  if (s_secure)
  {
    wipe_pass();
    go(P_WIFI_PASS);
  }
  else connect_to_selected();
}

static void build_wifi_fail(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);
  lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_ver(page, 14, 0);
  lv_obj_set_style_pad_hor(page, 16, 0);
  label(page, &lv_font_b500_13, pal::TEXT_MUTED, T_SETUP_STEP_2);

  lv_obj_t *mid = plain(page);
  lv_obj_set_width(mid, LV_PCT(100));
  lv_obj_set_flex_grow(mid, 1);
  lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(mid, 6, 0);
  lv_obj_set_style_pad_column(mid, 20, 0);
  lv_obj_t *disc = box(mid, 92, 92, pal::ERROR_BG, 46);
  lv_obj_center(icon(disc, &img_wifi_off_46, pal::ON_COLOR));
  lv_obj_t *col = plain(mid);
  lv_obj_set_size(col, 330, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 6, 0);
  char shown[40];
  sanitize(s_ssid, shown, sizeof(shown), &lv_font_b600_17);
  const char *title = s_wifiFailReason == WR_AUTH ? T_SETUP_WIFI_FAIL_AUTH_TITLE :
                      (s_wifiFailReason == WR_NOT_FOUND ? T_SETUP_WIFI_FAIL_NOT_FOUND_TITLE : T_SETUP_WIFI_FAIL_TITLE);
  const char *hint = s_wifiFailReason == WR_AUTH ? T_SETUP_WIFI_FAIL_AUTH_HINT :
                     (s_wifiFailReason == WR_NOT_FOUND ? T_SETUP_WIFI_FAIL_NOT_FOUND_HINT :
                      (s_secure ? T_SETUP_WIFI_FAIL_HINT : T_SETUP_WIFI_FAIL_HINT_OPEN));
  label(col, &lv_font_b600_24, pal::TEXT, title);
  line(col, &lv_font_b600_17, pal::ERROR_TEXT, shown, 330);
  para(col, &lv_font_b400_15, pal::TEXT_MUTED, hint, 330);

  lv_obj_t *row = plain(page);
  lv_obj_set_size(row, LV_PCT(100), 44);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 10, 0);
  lv_obj_t *other = btn(row, LV_SIZE_CONTENT, 44, BTN_OUTLINE, on_fail_other, nullptr);
  lv_obj_set_style_pad_hor(other, 18, 0);
  btn_text(other, &lv_font_b600_16, pal::TEXT, T_SETUP_OTHER_NET);
  lv_obj_t *retry = btn(row, LV_SIZE_CONTENT, 44, BTN_PRIMARY, on_fail_retry, nullptr);
  lv_obj_set_style_pad_hor(retry, 18, 0);
  btn_text(retry, &lv_font_b700_16, pal::ON_ACCENT, s_secure ? T_SETUP_RETYPE : T_SETUP_RETRY);
}

// ---- pairing code (EslestirmeKodu) ------------------------------------------------------------

static void pair_refresh()
{
  if (!s_pairHint) return;
  for (int i = 0; i < CODE_LEN; i++)
  {
    char d[2] = {i < s_codeLen ? s_code[i] : (char)0, 0};
    lv_label_set_text(lv_obj_get_child(s_cells[i], 0), d);
    uint32_t border = s_pairErr ? pal::DANGER_OUTLINE : ((i == s_codeLen && !s_pairBusy) ? pal::ACCENT : pal::DIVIDER);
    lv_obj_set_style_border_color(s_cells[i], lv_color_hex(border), 0);
  }

  if (s_pairBusy)
  {
    lv_label_set_text(s_pairHint, T_SETUP_PAIR_WORKING);
    lv_obj_set_style_text_font(s_pairHint, &lv_font_b400_14, 0);
    lv_obj_set_style_text_color(s_pairHint, lv_color_hex(pal::TEXT_SECONDARY), 0);
  }
  else if (s_pairErr)
  {
    lv_label_set_text(s_pairHint, s_pairErr == 1 ? T_SETUP_PAIR_BAD_CODE : T_SETUP_PAIR_UNREACHABLE);
    lv_obj_set_style_text_font(s_pairHint, &lv_font_b600_14, 0);
    lv_obj_set_style_text_color(s_pairHint, lv_color_hex(pal::ERROR_TEXT), 0);
  }
  else
  {
    lv_label_set_text(s_pairHint, T_SETUP_PAIR_HINT);
    lv_obj_set_style_text_font(s_pairHint, &lv_font_b400_14, 0);
    lv_obj_set_style_text_color(s_pairHint, lv_color_hex(pal::TEXT_SECONDARY), 0);
  }

  bool ready = !s_pairBusy && (s_pairErr || s_codeLen == CODE_LEN);
  lv_obj_set_style_bg_color(s_pairBtn, lv_color_hex(ready ? pal::PRIMARY_BUTTON_BG : pal::KEY_BG), 0);
  lv_obj_set_style_text_color(s_pairBtnLbl, lv_color_hex(ready ? pal::ON_ACCENT : pal::TEXT_FAINT), 0);
  lv_label_set_text(s_pairBtnLbl, s_pairBusy ? T_SETUP_PAIR_BUSY : (s_pairErr ? T_SETUP_PAIR_AGAIN : T_SETUP_PAIR_BTN));
}

static void on_digit(lv_event_t *e)
{
  if (s_pairBusy) return;
  int d = (int)(intptr_t)lv_event_get_user_data(e);
  s_pairErr = 0;
  if (s_codeLen < CODE_LEN)
  {
    s_code[s_codeLen++] = (char)('0' + d);
    s_code[s_codeLen] = 0;
  }
  pair_refresh();
}

static void on_del(lv_event_t *)
{
  if (s_pairBusy) return;
  s_pairErr = 0;
  if (s_codeLen > 0) s_code[--s_codeLen] = 0;
  pair_refresh();
}

static void on_bind(lv_event_t *)
{
  if (s_pairBusy || s_codeLen != CODE_LEN) return;
  if (!g_set.server[0])
  {
    s_serverExit = false;
    go(P_SERVER);
    return;
  }
  switch (session_pair_begin(s_code))
  {
  case PS_STARTED:
  case PS_BUSY: // an earlier request is still out; its answer arrives the same way
    s_pairBusy = true;
    s_pairAt = millis();
    s_pairErr = 0;
    break;
  case PS_NO_SERVER:
    s_serverExit = false;
    go(P_SERVER);
    return;
  case PS_NO_WIFI:
  case PS_QUEUE_FULL:
    s_pairErr = 2;
    break;
  }
  pair_refresh();
}

static void on_change_server(lv_event_t *)
{
  if (s_pairBusy) return;
  s_serverExit = false;
  go(P_SERVER);
}

static void build_pair(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);

  lv_obj_t *left = plain(page);
  lv_obj_set_pos(left, 16, 14);
  lv_obj_set_size(left, 222, SCREEN_H - 28);
  lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(left, 10, 0);

  lv_obj_t *titles = plain(left);
  lv_obj_set_size(titles, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(titles, LV_FLEX_FLOW_COLUMN);
  label(titles, &lv_font_b500_13, pal::TEXT_MUTED, T_SETUP_STEP_3);
  label(titles, &lv_font_b600_24, pal::TEXT, T_SETUP_PAIR_TITLE);

  s_pairHint = para(left, &lv_font_b400_14, pal::TEXT_SECONDARY, T_SETUP_PAIR_HINT, 222);

  lv_obj_t *cells = plain(left);
  lv_obj_set_size(cells, LV_PCT(100), 36);
  lv_obj_set_flex_flow(cells, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(cells, 4, 0);
  for (int i = 0; i < CODE_LEN; i++)
  {
    lv_obj_t *c = box(cells, 23, 36, pal::ON_ACCENT, 5);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(pal::DIVIDER), 0);
    lv_obj_t *t = label(c, &lv_font_sc600_22, pal::TEXT, "");
    lv_obj_center(t);
    s_cells[i] = c;
    if (i == 3) lv_obj_set_style_margin_right(c, 6, 0); // 4 + 4 groups, 10 px apart
  }

  lv_obj_t *bottom = plain(left);
  lv_obj_add_flag(bottom, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_size(bottom, LV_PCT(100), 44);
  lv_obj_align(bottom, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *info = plain(bottom);
  lv_obj_set_size(info, 130, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
  lv_obj_align(info, LV_ALIGN_LEFT_MID, 0, 0);
  label(info, &lv_font_b400_12, pal::TEXT_MUTED, T_SETUP_SERVER_CAPTION);
  const char *host = g_set.server;
  if (!strncmp(host, "https://", 8)) host += 8;
  lv_obj_t *hl = line(info, &lv_font_b600_13, g_set.server[0] ? pal::TEXT : pal::ERROR_TEXT,
                      g_set.server[0] ? host : T_SETUP_SERVER_UNSET, 130);
  (void)hl;
  lv_obj_t *chg = btn(bottom, LV_SIZE_CONTENT, 44, BTN_OUTLINE, on_change_server, nullptr);
  lv_obj_set_style_pad_hor(chg, 10, 0);
  lv_obj_align(chg, LV_ALIGN_RIGHT_MID, 0, 0);
  btn_text(chg, &lv_font_b600_14, pal::TEXT, T_SETUP_CHANGE);

  if (s_closable)
  {
    lv_obj_t *b = back_button(page, on_back_close);
    lv_obj_set_pos(b, 16 + 222 - 44, 6);
  }

  // Keypad: 3 x 4, 66 x 56 keys, 6 px apart.
  const int x0 = 254, y0 = 14, cw = 66, rh = 56, gap = 6;
  for (int i = 0; i < 12; i++)
  {
    int col = i % 3, row = i / 3;
    lv_obj_t *k;
    if (row < 3 || i == 10)
    {
      int d = i == 10 ? 0 : i + 1;
      k = btn(page, cw, rh, BTN_KEY, on_digit, (void *)(intptr_t)d);
      char t[2] = {(char)('0' + d), 0};
      btn_text(k, &lv_font_sc600_26, pal::TEXT, t);
    }
    else if (i == 9)
    {
      k = btn(page, cw, rh, BTN_KEY_ALT, on_del, nullptr);
      icon(k, &img_backspace_22, pal::TEXT);
    }
    else
    {
      k = btn(page, cw, rh, BTN_KEY, on_bind, nullptr);
      s_pairBtn = k;
      s_pairBtnLbl = btn_text(k, &lv_font_b700_16, pal::TEXT_FAINT, T_SETUP_PAIR_BTN);
    }
    lv_obj_set_pos(k, x0 + col * (cw + gap), y0 + row * (rh + gap));
  }
  pair_refresh();
}

// ---- server address (SunucuAdresi) ---------------------------------------------------------------

static void server_back()
{
  if (s_serverExit) setup_close();
  else go(P_PAIR);
}

static void on_server_back(lv_event_t *) { server_back(); }

static void set_prompt(const char *text, uint32_t color)
{
  if (!s_prompt) return;
  lv_label_set_text(s_prompt, text);
  lv_obj_set_style_text_color(s_prompt, lv_color_hex(color), 0);
}

static void on_save_pressed()
{
  if (s_page != P_SERVER || !s_ta) return;
  char canon[sizeof(g_set.server)];
  switch (url_normalize_server(lv_textarea_get_text(s_ta), canon, sizeof(canon)))
  {
  case SRV_OK:
    snprintf(g_set.server, sizeof(g_set.server), "%s", canon);
    settings_save_server();
    Serial.printf("ayar: sunucu adresi kaydedildi (%s)\n", g_set.server);
    server_back();
    break;
  case SRV_POLICY: set_prompt(T_SETUP_SERVER_HTTPS_ONLY, pal::ERROR_TEXT); break;
  case SRV_SYNTAX: set_prompt(T_SETUP_SERVER_BAD, pal::ERROR_TEXT); break;
  }
}

static void build_server(lv_obj_t *root)
{
  lv_obj_t *page = new_page(root);
  lv_obj_t *b = back_button(page, on_server_back);
  lv_obj_set_pos(b, 8, 8);
  s_prompt = line(page, &lv_font_b500_12, pal::TEXT_MUTED, T_SETUP_SERVER_PROMPT, 412);
  lv_obj_set_pos(s_prompt, 60, 8);
  s_ta = make_input(page, 60, 24, 412, false, (int)sizeof(g_set.server) - 1);
  lv_textarea_set_text(s_ta, g_set.server[0] ? g_set.server : "https://");
  s_kb = make_keyboard(page, s_ta, KB_SERVER);
}

// ---- page switching ------------------------------------------------------------------------------

static void build_page(lv_obj_t *root)
{
  forget_widgets();
  s_pageStart = millis();
  switch (s_page)
  {
  case P_BOOT: build_boot(root); break;
  case P_WIFI_LIST: build_wifi_list(root); break;
  case P_WIFI_PASS: build_wifi_pass(root); break;
  case P_WIFI_CONNECTING: build_wifi_connecting(root); break;
  case P_WIFI_FAIL: build_wifi_fail(root); break;
  case P_PAIR: build_pair(root); break;
  case P_SERVER: build_server(root); break;
  }
}

static void build_setup(lv_obj_t *root)
{
  lv_obj_set_style_bg_color(root, lv_color_hex(pal::GROUND), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  build_page(root);
}

static void destroyed_setup() { forget_widgets(); }

static void apply_go()
{
  s_goPending = false;
  lv_obj_t *root = screens_root(SCR_SETUP);
  if (!root) return;
  if (s_ta && s_page == P_WIFI_PASS) lv_textarea_set_text(s_ta, ""); // do not leave the password in the widget
  forget_widgets();
  lv_obj_clean(root);
  s_page = s_next;
  build_page(root);
}

// ---- public API ----------------------------------------------------------------------------------

void setup_begin() { screens_register(SCR_SETUP, {build_setup, destroyed_setup}); }

bool setup_active() { return screens_is_open(SCR_SETUP); }

void setup_open(SetupPage page)
{
  Page p = P_BOOT;
  switch (page)
  {
  case SETUP_BOOT: p = g_set.ssid[0] ? P_BOOT : P_WIFI_LIST; break;
  case SETUP_WIFI_LIST: p = P_WIFI_LIST; break;
  case SETUP_PAIR: p = P_PAIR; break;
  case SETUP_SERVER: p = P_SERVER; break;
  }
  s_closable = page != SETUP_BOOT;
  s_serverExit = page == SETUP_SERVER;
  s_scan = SC_IDLE;
  s_codeLen = 0;
  s_code[0] = 0;
  s_pairErr = 0;
  s_pairBusy = false;
  s_linkOkAt = 0;
  wipe_pass();
  cancel_wifi_try();
  if (screens_is_open(SCR_SETUP))
  {
    go(p);
    return;
  }
  s_page = p;
  s_goPending = false;
  screens_open(SCR_SETUP);
}

void setup_close()
{
  cancel_wifi_try();
  wipe_pass();
  s_goPending = false;
  s_pairBusy = false;
  screens_close(SCR_SETUP);
}

void setup_tick()
{
  if (!setup_active()) return;
  if (s_goPending)
  {
    apply_go();
    return;
  }
  uint32_t now = millis();
  switch (s_page)
  {
  case P_BOOT: boot_tick(now); break;
  case P_WIFI_LIST:
    if (s_scan == SC_RUNNING && now - s_scanAt > SCAN_GIVEUP_MS)
    {
      s_scan = SC_FAILED;
      render_list();
    }
    break;
  case P_PAIR:
    if (s_pairBusy && now - s_pairAt > PAIR_GIVEUP_MS)
    {
      s_pairBusy = false;
      s_pairErr = 2;
      pair_refresh();
    }
    break;
  default: break;
  }
}

void setup_on_scan(int count)
{
  s_scan = count < 0 ? SC_FAILED : SC_DONE;
  s_netCount = 0;
  if (count > 0)
  {
    s_netCount = net_scan_results(s_nets, MAX_NETS);
    for (int i = 0; i < s_netCount; i++) sanitize(s_nets[i].ssid, s_netNames[i], sizeof(s_netNames[i]), &lv_font_b600_17);
  }
  if (setup_active() && s_page == P_WIFI_LIST) render_list();
}

void setup_on_wifi_try(WifiReason reason, uint16_t id)
{
  if (!setup_active() || s_page != P_WIFI_CONNECTING || !s_wifiTryId || id != s_wifiTryId) return;
  if (reason != WR_NONE)
  {
    s_wifiFailReason = reason;
    go(P_WIFI_FAIL);
    return;
  }
  snprintf(g_set.ssid, sizeof(g_set.ssid), "%s", s_ssid);
  snprintf(g_set.pass, sizeof(g_set.pass), "%s", s_pass);
  settings_save_wifi();
  s_wifiTryId = 0;
  net_wifi(g_set.ssid, g_set.pass);
  wipe_pass();
  Serial.println("ayar: WiFi agi kaydedildi");
  if (s_closable) setup_close();
  else if (g_set.paired) go(P_BOOT);
  else go(P_PAIR);
}

void setup_on_pair_result(PairOutcome outcome)
{
  if (!setup_active() || s_page != P_PAIR || !s_pairBusy) return;
  s_pairBusy = false;
  if (outcome == PAIR_OK)
  {
    s_codeLen = 0;
    s_code[0] = 0;
    setup_close();
    return;
  }
  s_pairErr = outcome == PAIR_CODE_INVALID ? 1 : 2;
  pair_refresh();
}
