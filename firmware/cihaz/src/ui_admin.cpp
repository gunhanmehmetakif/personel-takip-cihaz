#include "ui_admin.h"
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include "fonts/fonts.h"
#include "icons/icons.h"
#include "ui.h"
#include "ui_palette.h"
#include "ui_screens.h"
#include "ui_text.h"
#include "nfc.h"
#include "evlog.h"
#include "timekeeper.h"

extern const char *boot_reset_name();
extern const char *boot_prev_reset_name();

#define SCREEN_W 480
#define SCREEN_H 272
#define HOLD_MS 3000        // long press to open the admin
#define HOLD_SHOW_MS 400    // the ring appears after this, so a plain tap shows nothing
#define HOLD_SLIDE_PX 20    // moving the finger further cancels
#define IDLE_CLOSE_MS 60000 // no touch for this long closes the admin session
#define INFO_REFRESH_MS 1000
#define MAX_PIN 6

enum BtnStyle : uint8_t
{
  BTN_KEY, // digit key / menu button
  BTN_KEY_ALT,
  BTN_PRIMARY,
  BTN_OUTLINE,
  BTN_DANGER, // outline in the danger color
  BTN_SOLID,  // caller sets the background
};

enum Page : uint8_t
{
  PG_NONE,
  PG_PIN,
  PG_MENU,
  PG_DIAG,
};

enum ConfirmKind : uint8_t
{
  CF_RESTART,
  CF_UNPAIR,
  CF_RESET,
};

// ---- state --------------------------------------------------------------------------------------

static AdminHooks s_real;
static bool s_began;
static const AdminHooks *s_h = &s_real;

static Page s_page = PG_NONE;
static Page s_startPage = PG_PIN;
static ConfirmKind s_confirmKind;

// PIN page
static lv_obj_t *s_pinPage;
static lv_obj_t *s_dots[MAX_PIN], *s_dotFill[MAX_PIN];
static lv_obj_t *s_err;
static lv_obj_t *s_keys[12];
static int s_need = 4;
static int s_pinLen;
static char s_pin[MAX_PIN + 1];
static bool s_wrong;
static bool s_locked;
static uint32_t s_lockShown = UINT32_MAX;

// menu page
static lv_obj_t *s_menuPage;
static lv_obj_t *s_infoVal[6];
static lv_obj_t *s_pctLbl[2];
static uint32_t s_infoAt;
static lv_obj_t *s_diagPage;
static lv_obj_t *s_diagStatus[7];
static lv_obj_t *s_diagEvents[12];
static uint32_t s_diagAt;

// long press
enum HoldState : uint8_t
{
  H_IDLE,
  H_RUN,
  H_DONE,
  H_CANCEL,
};
static HoldState s_hold;
static uint32_t s_holdStart;
static lv_point_t s_holdP0;
static int s_holdShown;

// ---- hook wrappers ------------------------------------------------------------------------------

static void do_action(AdminAction a)
{
  if (s_h->action) s_h->action(a);
}

static uint32_t lockout_left() { return s_h->lockout_ms_left ? s_h->lockout_ms_left() : 0; }

// ---- small builders -----------------------------------------------------------------------------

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

static lv_obj_t *para(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text, int w)
{
  lv_obj_t *l = label(parent, font, color, text);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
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

static void set_pressed_bg(lv_obj_t *b, uint32_t color)
{
  lv_obj_set_style_bg_color(b, lv_color_hex(color), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
}

// Button of a given look; the caller adds the label / icon (centered by the flex layout).
static lv_obj_t *btn(lv_obj_t *parent, int w, int h, BtnStyle st, lv_event_cb_t cb, void *ud)
{
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
  switch (st)
  {
  case BTN_KEY:
  case BTN_KEY_ALT:
    lv_obj_set_style_bg_color(b, lv_color_hex(st == BTN_KEY ? pal::BUTTON_BG : pal::KEY_BG), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    set_pressed_bg(b, 0x3E6B55);
    break;
  case BTN_PRIMARY:
    lv_obj_set_style_bg_color(b, lv_color_hex(pal::PRIMARY_BUTTON_BG), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    set_pressed_bg(b, pal::ACCENT);
    break;
  case BTN_OUTLINE:
  case BTN_DANGER:
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(st == BTN_OUTLINE ? pal::OUTLINE : pal::DANGER_OUTLINE), 0);
    set_pressed_bg(b, pal::BUTTON_BG);
    break;
  case BTN_SOLID:
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    break;
  }
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  return b;
}

static lv_obj_t *new_page(lv_obj_t *root)
{
  lv_obj_t *p = box(root, SCREEN_W, SCREEN_H, pal::GROUND, 0);
  lv_obj_set_pos(p, 0, 0);
  return p;
}

// ---- close ----------------------------------------------------------------------------------------

static void forget_pin()
{
  s_pinPage = nullptr;
  memset(s_dots, 0, sizeof(s_dots));
  memset(s_dotFill, 0, sizeof(s_dotFill));
  memset(s_keys, 0, sizeof(s_keys));
  s_err = nullptr;
  s_pinLen = 0;
  memset(s_pin, 0, sizeof(s_pin));
  s_wrong = false;
  s_locked = false;
  s_lockShown = UINT32_MAX;
}

static void forget_menu()
{
  s_menuPage = nullptr;
  memset(s_infoVal, 0, sizeof(s_infoVal));
  memset(s_pctLbl, 0, sizeof(s_pctLbl));
}

static void forget_diag()
{
  s_diagPage = nullptr;
  memset(s_diagStatus, 0, sizeof(s_diagStatus));
  memset(s_diagEvents, 0, sizeof(s_diagEvents));
}

static void admin_destroyed()
{
  forget_pin();
  forget_menu();
  forget_diag();
  s_page = PG_NONE;
}

static void close_all(bool notify)
{
  bool was = admin_active();
  screens_close(SCR_CONFIRM);
  screens_close(SCR_ADMIN);
  s_h = &s_real;
  if (was && notify) do_action(ADMIN_CLOSE);
}

static void on_close_btn(lv_event_t *) { close_all(true); }

// ---- PIN page -------------------------------------------------------------------------------------

static void update_dots()
{
  for (int i = 0; i < s_need; i++)
  {
    if (!s_dots[i]) continue;
    uint32_t border = s_wrong ? pal::DANGER_OUTLINE : (i == s_pinLen ? pal::ACCENT : pal::DIVIDER);
    lv_obj_set_style_border_color(s_dots[i], lv_color_hex(border), 0);
    if (i < s_pinLen) lv_obj_remove_flag(s_dotFill[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_dotFill[i], LV_OBJ_FLAG_HIDDEN);
  }
}

static void set_keys_enabled(bool on)
{
  for (lv_obj_t *k : s_keys)
  {
    if (!k) continue;
    if (on) lv_obj_remove_state(k, LV_STATE_DISABLED);
    else lv_obj_add_state(k, LV_STATE_DISABLED);
  }
}

static void show_error(const char *text)
{
  if (!s_err) return;
  lv_label_set_text(s_err, text);
  lv_obj_remove_flag(s_err, LV_OBJ_FLAG_HIDDEN);
}

static void hide_error()
{
  if (s_err) lv_obj_add_flag(s_err, LV_OBJ_FLAG_HIDDEN);
}

// Updates the lockout state and its countdown; cheap when nothing changed.
static void refresh_lockout()
{
  if (!s_pinPage) return;
  uint32_t left = lockout_left();
  if (left == 0)
  {
    if (s_locked)
    {
      s_locked = false;
      s_lockShown = UINT32_MAX;
      set_keys_enabled(true);
      hide_error();
    }
    return;
  }
  uint32_t secs = (left + 999) / 1000;
  if (!s_locked)
  {
    s_locked = true;
    s_wrong = false;
    s_pinLen = 0;
    memset(s_pin, 0, sizeof(s_pin));
    set_keys_enabled(false);
    update_dots();
  }
  if (secs != s_lockShown)
  {
    s_lockShown = secs;
    char b[40];
    snprintf(b, sizeof(b), T_ADMIN_PIN_LOCKED_FMT, (unsigned)secs);
    show_error(b);
  }
}

static void build_menu(lv_obj_t *root);
static void build_diag(lv_obj_t *root);

static void goto_menu()
{
  lv_obj_t *root = screens_root(SCR_ADMIN);
  if (!root) return;
  lv_obj_t *old = s_pinPage;
  forget_pin();
  if (old) lv_obj_delete_async(old); // we are inside one of its key callbacks
  build_menu(root);
}

static void try_check()
{
  if (s_pinLen != s_need || s_locked) return;
  bool ok = s_h->pin_check && s_h->pin_check(s_pin);
  memset(s_pin, 0, sizeof(s_pin));
  s_pinLen = 0;
  if (ok)
  {
    goto_menu();
    return;
  }
  s_wrong = true;
  update_dots();
  show_error(T_ADMIN_PIN_WRONG);
  refresh_lockout();
}

static void on_digit(lv_event_t *e)
{
  if (s_locked || s_pinLen >= s_need) return;
  int d = (int)(intptr_t)lv_event_get_user_data(e);
  if (s_wrong)
  {
    s_wrong = false;
    hide_error();
  }
  s_pin[s_pinLen++] = (char)('0' + d);
  s_pin[s_pinLen] = 0;
  update_dots();
  if (s_pinLen == s_need) try_check();
}

static void on_backspace(lv_event_t *)
{
  if (s_locked) return;
  if (s_wrong)
  {
    s_wrong = false;
    hide_error();
  }
  if (s_pinLen > 0) s_pin[--s_pinLen] = 0;
  update_dots();
}

// Entry is checked as soon as the last digit is typed; this key only matters if that did not happen.
static void on_enter(lv_event_t *) { try_check(); }

static void build_pin(lv_obj_t *root)
{
  s_page = PG_PIN;
  s_need = s_h->pin_length ? s_h->pin_length() : 4;
  if (s_need < 4) s_need = 4;
  if (s_need > MAX_PIN) s_need = MAX_PIN;
  s_pinLen = 0;
  s_wrong = false;
  s_locked = false;
  s_lockShown = UINT32_MAX;
  memset(s_pin, 0, sizeof(s_pin));

  s_pinPage = new_page(root);
  lv_obj_t *page = s_pinPage;

  // Left column: title, hint, boxes, error line; cancel at the bottom.
  lv_obj_t *col = plain(page);
  lv_obj_set_pos(col, 16, 14);
  lv_obj_set_size(col, 210, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 10, 0);

  lv_obj_t *head = plain(col);
  lv_obj_set_size(head, 210, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(head, LV_FLEX_FLOW_COLUMN);
  label(head, &lv_font_b500_13, pal::TEXT_MUTED, T_ADMIN_CAPTION);
  label(head, &lv_font_b600_24, pal::TEXT, T_ADMIN_PIN_TITLE);
  para(col, &lv_font_b400_14, pal::TEXT_SECONDARY, T_ADMIN_PIN_HINT, 210);

  int gap = s_need <= 4 ? 8 : 6;
  int cw = s_need <= 4 ? 40 : (210 - gap * (s_need - 1)) / s_need;
  lv_obj_t *row = plain(col);
  lv_obj_set_size(row, 210, 44);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, gap, 0);
  for (int i = 0; i < s_need; i++)
  {
    lv_obj_t *c = box(row, cw, 44, pal::ON_ACCENT, 6);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_t *f = box(c, 12, 12, pal::TEXT, 6);
    lv_obj_center(f);
    s_dots[i] = c;
    s_dotFill[i] = f;
  }
  update_dots();

  s_err = label(col, &lv_font_b600_14, pal::ERROR_TEXT, "");
  lv_label_set_long_mode(s_err, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(s_err, 210);
  lv_obj_add_flag(s_err, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t *cancel = btn(page, 112, 44, BTN_OUTLINE, on_close_btn, nullptr);
  lv_obj_set_pos(cancel, 16, SCREEN_H - 14 - 44);
  label(cancel, &lv_font_b600_17, pal::TEXT, T_ADMIN_CANCEL);

  // Keypad: 3 x 4 cells.
  const int KX = 242, KY = 14, KW = 70, KH = 56, KG = 6;
  for (int i = 0; i < 12; i++)
  {
    int r = i / 3, c = i % 3;
    lv_obj_t *k;
    if (i < 9 || i == 10)
    {
      int d = i < 9 ? i + 1 : 0;
      k = btn(page, KW, KH, BTN_KEY, on_digit, (void *)(intptr_t)d);
      char t[2] = {(char)('0' + d), 0};
      label(k, &lv_font_sc600_26, pal::TEXT, t);
    }
    else if (i == 9)
    {
      k = btn(page, KW, KH, BTN_KEY_ALT, on_backspace, nullptr);
      icon(k, &img_backspace_22, pal::TEXT);
    }
    else
    {
      k = btn(page, KW, KH, BTN_PRIMARY, on_enter, nullptr);
      label(k, &lv_font_b700_16, pal::ON_ACCENT, T_ADMIN_ENTER);
    }
    lv_obj_set_pos(k, KX + c * (KW + KG), KY + r * (KH + KG));
    s_keys[i] = k;
  }
  refresh_lockout();
}

// ---- confirm dialog -------------------------------------------------------------------------------

static void on_confirm_no(lv_event_t *) { screens_close(SCR_CONFIRM); }

static void on_confirm_yes(lv_event_t *)
{
  AdminAction a = s_confirmKind == CF_RESTART ? ADMIN_RESTART : (s_confirmKind == CF_RESET ? ADMIN_FACTORY_RESET : ADMIN_UNPAIR);
  close_all(false);
  do_action(a);
}

static void build_confirm(lv_obj_t *root)
{
  bool restart = s_confirmKind == CF_RESTART;
  bool reset = s_confirmKind == CF_RESET;
  lv_obj_set_style_bg_color(root, lv_color_hex(0x060E0B), 0);
  lv_obj_set_style_bg_opa(root, (lv_opa_t)184, 0); // 72 %

  lv_obj_t *dlg = box(root, 380, LV_SIZE_CONTENT, pal::SURFACE, 12);
  lv_obj_set_style_border_width(dlg, 2, 0);
  lv_obj_set_style_border_color(dlg, lv_color_hex(pal::DIVIDER), 0);
  lv_obj_set_style_pad_hor(dlg, 18, 0);
  lv_obj_set_style_pad_ver(dlg, 16, 0);
  lv_obj_set_style_pad_row(dlg, 8, 0);
  lv_obj_set_flex_flow(dlg, LV_FLEX_FLOW_COLUMN);
  lv_obj_center(dlg);

  const int inner = 380 - 36 - 4;
  para(dlg, &lv_font_b600_20, pal::TEXT, restart ? T_ADMIN_RESTART_TITLE : (reset ? T_ADMIN_RESET_TITLE : T_ADMIN_UNPAIR_TITLE), inner);
  para(dlg, &lv_font_b400_15, pal::TEXT_SECONDARY, restart ? T_ADMIN_RESTART_TEXT : (reset ? T_ADMIN_RESET_TEXT : T_ADMIN_UNPAIR_TEXT), inner);
  if (reset)
  {
    AdminInfo in;
    memset(&in, 0, sizeof(in));
    if (s_h->info) s_h->info(in);
    if (in.pending > 0)
    {
      char w[64];
      snprintf(w, sizeof(w), T_ADMIN_RESET_PENDING_FMT, (unsigned)in.pending);
      para(dlg, &lv_font_b600_15, pal::ERROR_TEXT, w, inner);
    }
  }

  lv_obj_t *row = plain(dlg);
  lv_obj_set_size(row, inner, 44);
  lv_obj_set_style_margin_top(row, 8, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 10, 0);

  lv_obj_t *no = btn(row, LV_SIZE_CONTENT, 44, BTN_OUTLINE, on_confirm_no, nullptr);
  lv_obj_set_style_min_width(no, 112, 0);
  lv_obj_set_style_pad_hor(no, 16, 0);
  label(no, &lv_font_b600_16, pal::TEXT, T_ADMIN_BACK);

  uint32_t color = restart ? pal::IN_ICON_BG : pal::ERROR_BG;
  lv_obj_t *yes = btn(row, LV_SIZE_CONTENT, 44, BTN_SOLID, on_confirm_yes, nullptr);
  lv_obj_set_style_min_width(yes, 130, 0);
  lv_obj_set_style_pad_hor(yes, 16, 0);
  lv_obj_set_style_bg_color(yes, lv_color_hex(color), 0);
  lv_obj_set_style_bg_color(yes, lv_color_lighten(lv_color_hex(color), LV_OPA_20), LV_STATE_PRESSED);
  label(yes, &lv_font_b700_16, pal::ON_COLOR, restart ? T_ADMIN_RESTART_YES : (reset ? T_ADMIN_RESET_YES : T_ADMIN_UNPAIR_YES));
}

static void confirm_destroyed() {}

static void open_confirm(ConfirmKind k)
{
  if (screens_is_open(SCR_CONFIRM)) return;
  s_confirmKind = k;
  screens_open(SCR_CONFIRM);
}

// ---- menu page ------------------------------------------------------------------------------------

static void fill_info()
{
  AdminInfo in;
  memset(&in, 0, sizeof(in));
  if (s_h->info) s_h->info(in);
  in.deviceName[sizeof(in.deviceName) - 1] = 0;
  in.fw[sizeof(in.fw) - 1] = 0;
  in.ip[sizeof(in.ip) - 1] = 0;

  char sig[40];
  if (in.rssi == 0 || in.ip[0] == 0) snprintf(sig, sizeof(sig), "%s", T_ADMIN_V_NONE);
  else
  {
    int lvl = ui_wifi_level(in.rssi); // same thresholds as the idle screen
    const char *q = lvl >= 3 ? T_ADMIN_V_SIGNAL_GOOD : (lvl == 2 ? T_ADMIN_V_SIGNAL_MID : T_ADMIN_V_SIGNAL_WEAK);
    snprintf(sig, sizeof(sig), T_ADMIN_V_SIGNAL_FMT, in.rssi, q);
  }
  char pend[24];
  snprintf(pend, sizeof(pend), T_ADMIN_V_PENDING_FMT, (unsigned)in.pending);

  const char *vals[6] = {in.deviceName, in.fw, in.ip[0] ? in.ip : "-", sig,
                         in.serverUp ? T_ADMIN_V_SERVER_UP : T_ADMIN_V_SERVER_DOWN, pend};
  for (int i = 0; i < 6; i++)
  {
    if (!s_infoVal[i]) continue;
    if (strcmp(lv_label_get_text(s_infoVal[i]), vals[i]) != 0) lv_label_set_text(s_infoVal[i], vals[i]);
  }
}

static void on_menu_action(lv_event_t *e)
{
  AdminAction a = (AdminAction)(intptr_t)lv_event_get_user_data(e);
  if (a == ADMIN_RESTART) open_confirm(CF_RESTART);
  else if (a == ADMIN_UNPAIR) open_confirm(CF_UNPAIR);
  else if (a == ADMIN_FACTORY_RESET) open_confirm(CF_RESET);
  else
  {
    close_all(false);
    do_action(a);
  }
}

static void on_slider(lv_event_t *e)
{
  int which = (int)(intptr_t)lv_event_get_user_data(e);
  int v = (int)lv_slider_get_value(lv_event_get_target_obj(e));
  char b[8];
  snprintf(b, sizeof(b), T_ADMIN_PCT_FMT, v);
  if (s_pctLbl[which]) lv_label_set_text(s_pctLbl[which], b);
  if (which == 0)
  {
    if (s_h->set_brightness) s_h->set_brightness(v);
  }
  else if (s_h->set_volume) s_h->set_volume(v);
}

static void slider_row(lv_obj_t *page, int y, int which, const char *title, int lo, int hi, int value)
{
  if (value < lo) value = lo;
  if (value > hi) value = hi;
  lv_obj_t *row = plain(page);
  lv_obj_set_pos(row, 202, y);
  lv_obj_set_size(row, 266, 38);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 10, 0);

  lv_obj_t *l = label(row, &lv_font_b600_14, pal::TEXT, title);
  lv_obj_set_width(l, 62);

  lv_obj_t *s = lv_slider_create(row);
  lv_obj_set_height(s, 8);
  lv_obj_set_flex_grow(s, 1);
  lv_obj_set_ext_click_area(s, 15);
  lv_slider_set_range(s, lo, hi);
  lv_slider_set_value(s, value, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(s, lv_color_hex(pal::DIVIDER), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s, lv_color_hex(pal::ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s, lv_color_hex(pal::ACCENT), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_pad_all(s, 7, LV_PART_KNOB);
  lv_obj_add_event_cb(s, on_slider, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)which);

  char b[8];
  snprintf(b, sizeof(b), T_ADMIN_PCT_FMT, value);
  lv_obj_t *p = label(row, &lv_font_b400_13, pal::TEXT_MUTED, b);
  lv_obj_set_width(p, 34);
  lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_RIGHT, 0);
  s_pctLbl[which] = p;
}

static const char *event_title(uint8_t code)
{
  static const char *names[] = {T_ADMIN_EV_BOOT, T_ADMIN_EV_NFC_LOST, T_ADMIN_EV_NFC_BACK,
                                T_ADMIN_EV_WIFI_DOWN, T_ADMIN_EV_WIFI_UP, T_ADMIN_EV_WS_DOWN,
                                T_ADMIN_EV_WS_UP, T_ADMIN_EV_TIME_SET, T_ADMIN_EV_QUEUE_FULL,
                                T_ADMIN_EV_QUEUE_WIPED, T_ADMIN_EV_ROSTER_ERROR,
                                T_ADMIN_EV_ENROLL_TIMEOUT, T_ADMIN_EV_LOW_HEAP};
  return code < sizeof(names) / sizeof(names[0]) ? names[code] : "?";
}

static void fill_diag()
{
  if (!s_diagPage) return;
  NfcHealth h = nfc_health();
  AdminInfo in = {};
  if (s_h->info) s_h->info(in);
  char lines[7][96];
  snprintf(lines[0], sizeof(lines[0]), T_ADMIN_DIAG_READER_FMT, h.up ? T_ADMIN_DIAG_WORKING : T_ADMIN_DIAG_NOT_WORKING);
  snprintf(lines[1], sizeof(lines[1]), T_ADMIN_DIAG_RESETS_FMT, (unsigned)h.resets);
  snprintf(lines[2], sizeof(lines[2]), T_ADMIN_DIAG_READY_FMT, h.irq ? T_ADMIN_DIAG_IRQ : T_ADMIN_DIAG_POLL);
  snprintf(lines[3], sizeof(lines[3]), T_ADMIN_DIAG_WIRE_FMT, h.resetWired ? T_ADMIN_DIAG_YES : T_ADMIN_DIAG_NO);
  if (h.lastCardMs) snprintf(lines[4], sizeof(lines[4]), T_ADMIN_DIAG_LAST_FMT, (unsigned)((millis() - h.lastCardMs) / 1000));
  else snprintf(lines[4], sizeof(lines[4]), "%s", T_ADMIN_DIAG_LAST_NONE);
  snprintf(lines[5], sizeof(lines[5]), T_ADMIN_DIAG_BOOT_FMT, boot_reset_name(), boot_prev_reset_name());
  if (in.wifiUp) snprintf(lines[6], sizeof(lines[6]), "%s", T_ADMIN_DIAG_WIFI_UP);
  else if (in.wifiReason == WR_NOT_FOUND) snprintf(lines[6], sizeof(lines[6]), "%s", T_ADMIN_DIAG_WIFI_NOT_FOUND);
  else if (in.wifiReason == WR_AUTH) snprintf(lines[6], sizeof(lines[6]), "%s", T_ADMIN_DIAG_WIFI_AUTH);
  else if (in.wifiReason == WR_LOST) snprintf(lines[6], sizeof(lines[6]), "%s", T_ADMIN_DIAG_WIFI_LOST);
  else snprintf(lines[6], sizeof(lines[6]), T_ADMIN_DIAG_WIFI_OTHER_FMT, (unsigned)in.wifiCode);
  for (int i = 0; i < 7; i++)
    if (strcmp(lv_label_get_text(s_diagStatus[i]), lines[i]) != 0) lv_label_set_text(s_diagStatus[i], lines[i]);

  EvRecord records[12];
  size_t n = evlog_recent(records, 12);
  for (size_t i = 0; i < 12; i++)
  {
    if (i >= n)
    {
      lv_obj_add_flag(s_diagEvents[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    char stamp[16] = "--.-- --:--";
    struct tm local;
    if (records[i].unixTime && time_local(records[i].unixTime, local))
      snprintf(stamp, sizeof(stamp), "%02d.%02d %02d:%02d", local.tm_mday, local.tm_mon + 1,
               local.tm_hour, local.tm_min);
    char row[112];
    snprintf(row, sizeof(row), T_ADMIN_DIAG_EVENT_FMT, stamp, event_title(records[i].code), (long)records[i].a);
    if (strcmp(lv_label_get_text(s_diagEvents[i]), row) != 0) lv_label_set_text(s_diagEvents[i], row);
    lv_obj_remove_flag(s_diagEvents[i], LV_OBJ_FLAG_HIDDEN);
  }
  s_diagAt = millis();
}

static void on_diag_back(lv_event_t *)
{
  lv_obj_t *old = s_diagPage;
  forget_diag();
  s_page = PG_MENU;
  lv_obj_remove_flag(s_menuPage, LV_OBJ_FLAG_HIDDEN);
  if (old) lv_obj_delete_async(old);
}

static void on_diag_reinit(lv_event_t *)
{
  nfc_request_reinit();
  s_diagAt = millis();
}

static void build_diag(lv_obj_t *root)
{
  s_page = PG_DIAG;
  s_diagPage = new_page(root);
  lv_obj_t *bar = box(s_diagPage, SCREEN_W, 48, pal::ON_ACCENT, 0);
  lv_obj_t *title = label(bar, &lv_font_b600_18, pal::TEXT, T_ADMIN_DIAG);
  lv_obj_align(title, LV_ALIGN_LEFT_MID, 16, 0);
  lv_obj_t *back = btn(bar, 88, 40, BTN_OUTLINE, on_diag_back, nullptr);
  lv_obj_align(back, LV_ALIGN_RIGHT_MID, -8, 0);
  label(back, &lv_font_b600_15, pal::TEXT, T_ADMIN_DIAG_BACK);

  lv_obj_t *body = lv_obj_create(s_diagPage);
  lv_obj_remove_style_all(body);
  lv_obj_set_pos(body, 0, 48);
  lv_obj_set_size(body, SCREEN_W, SCREEN_H - 48);
  lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  lv_obj_set_style_pad_hor(body, 16, 0);
  lv_obj_set_style_pad_ver(body, 10, 0);
  lv_obj_set_style_pad_row(body, 5, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  for (int i = 0; i < 7; i++)
  {
    s_diagStatus[i] = label(body, &lv_font_b400_13, pal::TEXT, "");
    lv_obj_set_width(s_diagStatus[i], SCREEN_W - 32);
  }
  lv_obj_t *heading = label(body, &lv_font_b600_16, pal::TEXT, T_ADMIN_DIAG_EVENTS);
  lv_obj_set_style_margin_top(heading, 8, 0);
  for (int i = 0; i < 12; i++)
  {
    s_diagEvents[i] = label(body, &lv_font_b400_13, pal::TEXT_SECONDARY, "");
    lv_obj_set_width(s_diagEvents[i], SCREEN_W - 32);
  }
  lv_obj_t *reinit = btn(body, 230, 44, BTN_KEY, on_diag_reinit, nullptr);
  lv_obj_set_style_margin_top(reinit, 10, 0);
  label(reinit, &lv_font_b600_15, pal::TEXT, T_ADMIN_DIAG_REINIT);
  fill_diag();
}

static void on_diag_open(lv_event_t *)
{
  lv_obj_add_flag(s_menuPage, LV_OBJ_FLAG_HIDDEN);
  build_diag(screens_root(SCR_ADMIN));
}

static void build_menu(lv_obj_t *root)
{
  s_page = PG_MENU;
  s_menuPage = new_page(root);
  lv_obj_t *page = s_menuPage;

  // Header bar.
  lv_obj_t *bar = box(page, SCREEN_W, 48, pal::ON_ACCENT, 0);
  lv_obj_set_pos(bar, 0, 0);
  lv_obj_t *title = label(bar, &lv_font_b600_18, pal::TEXT, T_ADMIN_MENU_TITLE);
  lv_obj_align(title, LV_ALIGN_LEFT_MID, 16, 0);
  lv_obj_t *close = btn(bar, 88, 40, BTN_OUTLINE, on_close_btn, nullptr);
  lv_obj_align(close, LV_ALIGN_RIGHT_MID, -8, 0);
  lv_obj_set_ext_click_area(close, 4);
  label(close, &lv_font_b600_15, pal::TEXT, T_ADMIN_CLOSE);
  // Factory reset sits in the header, away from the daily buttons, so it is not hit by mistake.
  lv_obj_t *reset = btn(bar, 128, 40, BTN_DANGER, on_menu_action, (void *)(intptr_t)ADMIN_FACTORY_RESET);
  lv_obj_align(reset, LV_ALIGN_RIGHT_MID, -8 - 88 - 10, 0);
  lv_obj_set_ext_click_area(reset, 4);
  label(reset, &lv_font_b600_14, pal::ERROR_TEXT, T_ADMIN_FACTORY_RESET);
  lv_obj_t *diag = btn(bar, 104, 40, BTN_KEY, on_diag_open, nullptr);
  lv_obj_align(diag, LV_ALIGN_LEFT_MID, 112, 0);
  label(diag, &lv_font_b600_14, pal::TEXT, T_ADMIN_DIAG);

  // Info card.
  lv_obj_t *card = box(page, 178, 202, pal::SURFACE, 10);
  lv_obj_set_pos(card, 12, 58);
  lv_obj_set_style_pad_hor(card, 12, 0);
  lv_obj_set_style_pad_ver(card, 8, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  const char *keys[6] = {T_ADMIN_K_DEVICE, T_ADMIN_K_VERSION, T_ADMIN_K_IP, T_ADMIN_K_SIGNAL, T_ADMIN_K_SERVER, T_ADMIN_K_PENDING};
  for (int i = 0; i < 6; i++)
  {
    lv_obj_t *r = plain(card);
    lv_obj_set_size(r, 154, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(r, 8, 0);
    label(r, &lv_font_b400_13, pal::TEXT_MUTED, keys[i]);
    lv_obj_t *v = label(r, &lv_font_b600_13, pal::TEXT, "");
    lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_flex_grow(v, 1);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
    s_infoVal[i] = v;
  }
  label(card, &lv_font_b400_12, pal::TEXT_MUTED, T_ADMIN_MAKER);
  fill_info();
  s_infoAt = millis();

  // Sliders.
  slider_row(page, 58, 0, T_ADMIN_BRIGHTNESS, 10, 100, s_h->get_brightness ? s_h->get_brightness() : 80);
  slider_row(page, 58 + 44, 1, T_ADMIN_VOLUME, 0, 100, s_h->get_volume ? s_h->get_volume() : 60);

  // Actions, 2 x 2.
  struct Item
  {
    const char *text;
    AdminAction a;
    BtnStyle st;
  };
  const Item items[4] = {{T_ADMIN_WIFI, ADMIN_WIFI, BTN_KEY},
                         {T_ADMIN_RESTART, ADMIN_RESTART, BTN_KEY},
                         {T_ADMIN_SERVER, ADMIN_SERVER, BTN_KEY},
                         {T_ADMIN_UNPAIR, ADMIN_UNPAIR, BTN_DANGER}};
  for (int i = 0; i < 4; i++)
  {
    lv_obj_t *b = btn(page, 130, 44, items[i].st, on_menu_action, (void *)(intptr_t)items[i].a);
    lv_obj_set_pos(b, 202 + (i % 2) * 136, 58 + 92 + (i / 2) * 50);
    label(b, &lv_font_b600_14, items[i].st == BTN_DANGER ? pal::ERROR_TEXT : pal::TEXT, items[i].text);
  }
}

// ---- screen registration --------------------------------------------------------------------------

static void admin_build(lv_obj_t *root)
{
  forget_pin();
  forget_menu();
  forget_diag();
  if (s_startPage == PG_MENU) build_menu(root);
  else build_pin(root);
}

// ---- long press -----------------------------------------------------------------------------------

static bool any_screen_open()
{
  for (int i = 0; i < SCR_COUNT; i++)
    if (i != SCR_INFO && screens_is_open((ScreenId)i)) return true;
  return false;
}

static void hold_reset()
{
  if (s_holdShown) ui_set_hold_progress(0);
  s_holdShown = 0;
}

static void hold_update()
{
  if (s_hold != H_RUN) return;
  if (any_screen_open())
  {
    s_hold = H_CANCEL;
    hold_reset();
    return;
  }
  uint32_t el = millis() - s_holdStart;
  if (el >= HOLD_MS)
  {
    s_hold = H_DONE;
    hold_reset();
    if (s_real.on_hold_complete) s_real.on_hold_complete();
    else admin_open();
    return;
  }
  if (el >= HOLD_SHOW_MS)
  {
    int pct = (int)(el * 100 / HOLD_MS);
    if (pct < 1) pct = 1;
    if (pct != s_holdShown)
    {
      s_holdShown = pct;
      ui_set_hold_progress(pct);
    }
  }
}

static void on_hold_event(lv_event_t *e)
{
  switch (lv_event_get_code(e))
  {
  case LV_EVENT_PRESSED:
    hold_reset();
    if (any_screen_open())
    {
      s_hold = H_IDLE;
      return;
    }
    s_hold = H_RUN;
    s_holdStart = millis();
    lv_indev_get_point(lv_indev_active(), &s_holdP0);
    break;
  case LV_EVENT_PRESSING:
    if (s_hold == H_RUN)
    {
      lv_point_t p;
      lv_indev_get_point(lv_indev_active(), &p);
      int dx = p.x - s_holdP0.x, dy = p.y - s_holdP0.y;
      if (dx * dx + dy * dy > HOLD_SLIDE_PX * HOLD_SLIDE_PX)
      {
        s_hold = H_CANCEL;
        hold_reset();
      }
      else hold_update();
    }
    break;
  case LV_EVENT_RELEASED:
  case LV_EVENT_PRESS_LOST:
    hold_reset();
    s_hold = H_IDLE;
    break;
  default:
    break;
  }
}

// ---- public API -----------------------------------------------------------------------------------

void admin_begin(const AdminHooks &h)
{
  s_real = h;
  s_h = &s_real;
  if (s_began) return;
  s_began = true;
  ScreenDef admin = {admin_build, admin_destroyed};
  ScreenDef confirm = {build_confirm, confirm_destroyed};
  screens_register(SCR_ADMIN, admin);
  screens_register(SCR_CONFIRM, confirm);
  lv_obj_t *scr = lv_screen_active();
  const lv_event_code_t codes[] = {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST};
  for (lv_event_code_t c : codes) lv_obj_add_event_cb(scr, on_hold_event, c, nullptr);
}

void admin_open()
{
  if (!s_began || screens_is_open(SCR_ADMIN)) return;
  bool needPin = s_h->pin_required ? s_h->pin_required() : true;
  s_startPage = needPin ? PG_PIN : PG_MENU;
  screens_open(SCR_ADMIN);
}

void admin_close() { close_all(false); }

bool admin_active() { return screens_is_open(SCR_ADMIN) || screens_is_open(SCR_CONFIRM); }

void admin_tick()
{
  if (!s_began) return;
  hold_update();
  if (!admin_active()) return;
  if (lv_display_get_inactive_time(nullptr) >= IDLE_CLOSE_MS)
  {
    close_all(true);
    return;
  }
  if (s_page == PG_PIN) refresh_lockout();
  else if (s_page == PG_MENU && millis() - s_infoAt >= INFO_REFRESH_MS)
  {
    s_infoAt = millis();
    fill_info();
  }
  else if (s_page == PG_DIAG && millis() - s_diagAt >= 1000) fill_diag();
}

// ---- dev demo -------------------------------------------------------------------------------------

#ifdef DEV_ALLOW_PLAINTEXT_LAN
static int s_demoBright = 80, s_demoVol = 60;

static const AdminHooks s_fake = {
    nullptr,
    []() { return true; },
    []() { return 4; },
    [](const char *pin) { return strcmp(pin, "1234") == 0; },
    []() -> uint32_t { return 0; },
    [](AdminAction a) { Serial.printf("[admin demo] action %d\n", (int)a); },
    []() { return s_demoBright; },
    [](int v) { s_demoBright = v; },
    []() { return s_demoVol; },
    [](int v) { s_demoVol = v; },
    [](AdminInfo &o) {
      snprintf(o.deviceName, sizeof(o.deviceName), "Mağaza Girişi");
      snprintf(o.fw, sizeof(o.fw), "0.1.0");
      snprintf(o.ip, sizeof(o.ip), "192.168.1.40");
      snprintf(o.ssid, sizeof(o.ssid), "demo");
      o.rssi = -61;
      o.serverUp = true;
      o.pending = 3;
      snprintf(o.server, sizeof(o.server), "demo");
    },
};

void admin_demo(const char *what)
{
  if (!s_began || !what) return;
  close_all(false);
  if (strcmp(what, "pin") == 0 || strcmp(what, "pinyanlis") == 0)
  {
    s_h = &s_fake;
    s_startPage = PG_PIN;
    screens_open(SCR_ADMIN);
    if (strcmp(what, "pinyanlis") == 0)
    {
      s_wrong = true;
      update_dots();
      show_error(T_ADMIN_PIN_WRONG);
    }
  }
  else if (strcmp(what, "menu") == 0 || strcmp(what, "onay") == 0 || strcmp(what, "yeniden") == 0 ||
           strcmp(what, "sifirla") == 0)
  {
    s_h = &s_fake;
    s_startPage = PG_MENU;
    screens_open(SCR_ADMIN);
    if (strcmp(what, "onay") == 0) open_confirm(CF_UNPAIR);
    else if (strcmp(what, "yeniden") == 0) open_confirm(CF_RESTART);
    else if (strcmp(what, "sifirla") == 0) open_confirm(CF_RESET);
  }
}
#else
void admin_demo(const char *) {}
#endif
