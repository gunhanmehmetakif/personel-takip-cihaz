#include "ui.h"
#include <Arduino.h>
#include <lvgl.h>
#include "fonts/fonts.h"
#include "ui_palette.h"
#include "ui_screens.h"
#include "ui_showcase.h"
#include "ui_text.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define PAD 12

// ---- helpers -----------------------------------------------------------------------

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

// Label that never grows: fixed width and one line_height of height, dots when too long.
static lv_obj_t *lineLabel(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int width, lv_text_align_t align)
{
  lv_obj_t *l = label(parent, font, color, "");
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(l, width, font->line_height);
  lv_obj_set_style_text_align(l, align, 0);
  return l;
}

static void setText(lv_obj_t *l, char *cache, size_t cap, const char *text)
{
  if (strncmp(cache, text, cap) == 0) return;
  snprintf(cache, cap, "%s", text);
  lv_label_set_text(l, text);
}

static void setColor(lv_obj_t *o, uint32_t color) { lv_obj_set_style_bg_color(o, lv_color_hex(color), 0); }

static int textWidth(const char *text, const lv_font_t *font)
{
  lv_point_t sz;
  lv_text_get_size(&sz, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return sz.x;
}

// ---- idle screen -------------------------------------------------------------------

static lv_obj_t *s_bars[3];
static lv_obj_t *s_wifiText;
static lv_obj_t *s_dot;
static lv_obj_t *s_serverText;
static lv_obj_t *s_pending;
static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_name;
static lv_obj_t *s_noticeBox;
static lv_obj_t *s_notice;

static char c_wifi[16], c_server[24], c_pending[24], c_clock[8], c_date[40], c_name[56], c_notice[64];
static int s_lastLevel = -1;
static int s_lastServer = -1;

// ---- overlays ----------------------------------------------------------------------

// Panel state lives in plain variables; the objects exist only while the panel is open.
static lv_obj_t *s_resPanel;
static lv_obj_t *s_resTitle;
static lv_obj_t *s_resSub1;
static lv_obj_t *s_resSub2;
static uint32_t s_resUntil;
static ResultView s_resView;

static lv_obj_t *s_enrName;
static lv_obj_t *s_enrSecs;
static void (*s_cancelCb)();
static char s_enrNameStr[56];
static int s_enrSecsVal = 60;

static uint32_t s_idUntil;

static void on_cancel(lv_event_t *)
{
  if (s_cancelCb) s_cancelCb();
}

// ---- panel builders ------------------------------------------------------------------

static void panelBase(lv_obj_t *root, uint32_t color)
{
  lv_obj_set_style_bg_color(root, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
}

static void build_enroll(lv_obj_t *root)
{
  panelBase(root, pal::GROUND);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(root, PAD, 0);
  lv_obj_set_style_pad_row(root, 2, 0);
  label(root, &lv_font_b600_24, pal::ACCENT, T_ENROLL_TITLE);
  s_enrName = lineLabel(root, &lv_font_b600_36, pal::TEXT, SCREEN_W - 2 * PAD, LV_TEXT_ALIGN_CENTER);
  lv_label_set_text(s_enrName, s_enrNameStr);
  s_enrSecs = label(root, &lv_font_sc600_92, pal::TEXT, "");
  lv_label_set_text_fmt(s_enrSecs, "%d", s_enrSecsVal);
  label(root, &lv_font_b600_20, pal::TEXT_MUTED, T_ENROLL_HINT);
  lv_obj_t *btn = lv_button_create(root);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, 200, lv_font_b600_24.line_height + 18);
  lv_obj_set_style_bg_color(btn, lv_color_hex(pal::ERROR_BG), 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_70, LV_STATE_PRESSED);
  lv_obj_set_style_radius(btn, 12, 0);
  lv_obj_t *bl = label(btn, &lv_font_b600_24, pal::TEXT, T_ENROLL_CANCEL);
  lv_obj_center(bl);
  lv_obj_add_event_cb(btn, on_cancel, LV_EVENT_CLICKED, NULL);
}

static void destroyed_enroll()
{
  s_enrName = nullptr;
  s_enrSecs = nullptr;
}

static void result_apply(lv_obj_t *root, const ResultView &v);

static void build_result(lv_obj_t *root)
{
  s_resPanel = root;
  panelBase(root, pal::IN_BG);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(root, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(root, PAD, 0);
  lv_obj_set_style_pad_row(root, 4, 0);
  s_resTitle = label(root, &lv_font_sc700_88, pal::TEXT, "");
  lv_label_set_long_mode(s_resTitle, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(s_resTitle, SCREEN_W - 2 * PAD);
  lv_obj_set_style_text_align(s_resTitle, LV_TEXT_ALIGN_CENTER, 0);
  s_resSub1 = label(root, &lv_font_b600_36, pal::TEXT, "");
  lv_label_set_long_mode(s_resSub1, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(s_resSub1, SCREEN_W - 2 * PAD);
  lv_obj_set_style_text_align(s_resSub1, LV_TEXT_ALIGN_CENTER, 0);
  s_resSub2 = label(root, &lv_font_b600_36, pal::TEXT, "");
  lv_obj_set_width(s_resSub2, SCREEN_W - 2 * PAD);
  lv_obj_set_style_text_align(s_resSub2, LV_TEXT_ALIGN_CENTER, 0);
  result_apply(root, s_resView);
}

static void destroyed_result()
{
  s_resPanel = nullptr;
  s_resTitle = nullptr;
  s_resSub1 = nullptr;
  s_resSub2 = nullptr;
}

static void build_identify(lv_obj_t *root)
{
  panelBase(root, pal::TEXT);
  lv_obj_t *il = label(root, &lv_font_sc700_54, pal::GROUND, T_IDENTIFY);
  lv_obj_center(il);
}

void ui_set_enroll_cancel_cb(void (*cb)()) { s_cancelCb = cb; }

void ui_build()
{
  lv_obj_t *scr = lv_screen_active();
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr, lv_color_hex(pal::GROUND), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  // Status bar: boxes follow the font's line_height (the dotted I and cedilla stick out of the cap height).
  const lv_font_t *barFont = &lv_font_b600_16;
  int barH = barFont->line_height + 12;
  lv_obj_t *bar = box(scr, 0, 0, SCREEN_W, barH, pal::SURFACE, 0);
  for (int i = 0; i < 3; i++)
  {
    int h = 6 + i * 5;
    s_bars[i] = box(bar, PAD + i * 7, (barH + 16) / 2 - h, 5, h, pal::LEGACY_BAR_OFF, 1);
  }
  s_wifiText = label(bar, barFont, pal::TEXT_MUTED, T_WIFI_NONE);
  lv_obj_align(s_wifiText, LV_ALIGN_LEFT_MID, PAD + 28, 0);

  s_dot = box(bar, 190, (barH - 10) / 2, 10, 10, pal::ERROR_BG, 5);
  s_serverText = label(bar, barFont, pal::TEXT_MUTED, T_SERVER_DOWN);
  lv_obj_align(s_serverText, LV_ALIGN_LEFT_MID, 206, 0);

  char p0[24];
  snprintf(p0, sizeof(p0), T_PENDING_FMT, 0u);
  s_pending = label(bar, barFont, pal::TEXT_MUTED, p0);
  lv_obj_align(s_pending, LV_ALIGN_RIGHT_MID, -PAD, 0);

  // Clock.
  s_clock = label(scr, &lv_font_sc600_92, pal::TEXT, T_CLOCK_UNSET);
  lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, barH + 6);
  int y = barH + 6 + lv_font_sc600_92.line_height + 2;
  s_date = lineLabel(scr, &lv_font_b600_20, pal::TEXT_MUTED, SCREEN_W - 2 * PAD, LV_TEXT_ALIGN_CENTER);
  lv_obj_set_pos(s_date, PAD, y);
  lv_label_set_text(s_date, T_DATE_UNSET);
  y += lv_font_b600_20.line_height + 2;
  s_name = lineLabel(scr, &lv_font_b500_18, pal::ACCENT, SCREEN_W - 2 * PAD, LV_TEXT_ALIGN_CENTER);
  lv_obj_set_pos(s_name, PAD, y);

  // Idle / notice line.
  const lv_font_t *nf = &lv_font_b600_36;
  int nh = nf->line_height + 14;
  s_noticeBox = box(scr, PAD, SCREEN_H - PAD - nh, SCREEN_W - 2 * PAD, nh, pal::SURFACE, 12);
  s_notice = lineLabel(s_noticeBox, nf, pal::ACCENT, SCREEN_W - 2 * PAD - 16, LV_TEXT_ALIGN_CENTER);
  lv_obj_align(s_notice, LV_ALIGN_CENTER, 0, 0);
  lv_label_set_text(s_notice, T_NOTICE_IDLE);

  screens_register(SCR_ENROLL, {build_enroll, destroyed_enroll});
  screens_register(SCR_RESULT, {build_result, destroyed_result});
  screens_register(SCR_IDENTIFY, {build_identify, nullptr});
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  ui_text_check();
#endif
}

// ---- idle screen updates -------------------------------------------------------------

void ui_set_status(int level, bool serverUp, uint32_t pending)
{
  if (level != s_lastLevel)
  {
    s_lastLevel = level;
    static const char *names[] = {T_WIFI_NONE, T_WIFI_WEAK, T_WIFI_MEDIUM, T_WIFI_STRONG};
    static const uint32_t colors[] = {pal::TEXT_MUTED, pal::OUT_BG, pal::TEXT, pal::ACCENT};
    setText(s_wifiText, c_wifi, sizeof(c_wifi), names[level]);
    lv_obj_set_style_text_color(s_wifiText, lv_color_hex(colors[level]), 0);
    for (int i = 0; i < 3; i++) setColor(s_bars[i], i < level ? colors[level] : pal::LEGACY_BAR_OFF);
  }
  if ((int)serverUp != s_lastServer)
  {
    s_lastServer = serverUp;
    setColor(s_dot, serverUp ? pal::ACCENT : pal::ERROR_BG);
    setText(s_serverText, c_server, sizeof(c_server), serverUp ? T_SERVER_UP : T_SERVER_DOWN);
    lv_obj_set_style_text_color(s_serverText, lv_color_hex(serverUp ? pal::TEXT : pal::TEXT_MUTED), 0);
  }
  char b[24];
  snprintf(b, sizeof(b), T_PENDING_FMT, (unsigned)pending);
  if (strcmp(b, c_pending) != 0)
  {
    setText(s_pending, c_pending, sizeof(c_pending), b);
    lv_obj_set_style_text_color(s_pending, lv_color_hex(pending ? pal::OUT_BG : pal::TEXT_MUTED), 0);
  }
}

void ui_set_clock(bool known, const struct tm &t)
{
  static const char *days[] = {T_DAY_SUN, T_DAY_MON, T_DAY_TUE, T_DAY_WED, T_DAY_THU, T_DAY_FRI, T_DAY_SAT};
  static const char *months[] = {T_MONTH_JAN, T_MONTH_FEB, T_MONTH_MAR, T_MONTH_APR, T_MONTH_MAY, T_MONTH_JUN,
                                 T_MONTH_JUL, T_MONTH_AUG, T_MONTH_SEP, T_MONTH_OCT, T_MONTH_NOV, T_MONTH_DEC};
  char hm[8], dl[40];
  if (known)
  {
    snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(dl, sizeof(dl), T_DATE_FMT, t.tm_mday, months[t.tm_mon % 12], t.tm_year + 1900, days[t.tm_wday % 7]);
  }
  else
  {
    snprintf(hm, sizeof(hm), "%s", T_CLOCK_UNSET);
    snprintf(dl, sizeof(dl), "%s", T_DATE_UNSET);
  }
  setText(s_clock, c_clock, sizeof(c_clock), hm);
  setText(s_date, c_date, sizeof(c_date), dl);
}

void ui_set_device_name(const char *name) { setText(s_name, c_name, sizeof(c_name), name ? name : ""); }

void ui_set_notice(NoticeLevel level, const char *text)
{
  uint32_t bg = pal::SURFACE, fg = pal::ACCENT;
  switch (level)
  {
  case NOTICE_INFO: fg = pal::TEXT; break;
  case NOTICE_WARN: bg = pal::OUT_BG; fg = pal::OUT_TEXT; break;
  case NOTICE_ERROR: bg = pal::ERROR_BG; fg = pal::TEXT; break;
  default: break;
  }
  setColor(s_noticeBox, bg);
  lv_obj_set_style_text_color(s_notice, lv_color_hex(fg), 0);
  setText(s_notice, c_notice, sizeof(c_notice), text);
}

// ---- result overlay --------------------------------------------------------------------

// Dative suffix for a Turkish name with vowel harmony: "Ahmet Yılmaz'a", "Ayşe Demir'e", "Ayşe'ye".
static void dative(const char *name, char *out, size_t cap)
{
  bool back = false, haveVowel = false, endsVowel = false;
  const unsigned char *p = (const unsigned char *)name;
  while (*p)
  {
    uint32_t cp;
    size_t n;
    if (*p < 0x80) { cp = *p; n = 1; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F); n = 2; }
    else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); n = 3; }
    else { cp = '?'; n = 1; }
    bool isBack = cp == 'a' || cp == 'A' || cp == 0x131 /* ı */ || cp == 'I' || cp == 'o' || cp == 'O' || cp == 'u' || cp == 'U';
    bool isFront = cp == 'e' || cp == 'E' || cp == 'i' || cp == 0x130 /* İ */ || cp == 0xF6 || cp == 0xD6 || cp == 0xFC ||
                   cp == 0xDC;
    if (isBack || isFront)
    {
      haveVowel = true;
      back = isBack;
    }
    endsVowel = isBack || isFront;
    p += n;
  }
  const char *suffix = back || !haveVowel ? "a" : "e";
  snprintf(out, cap, "%s'%s%s", name, endsVowel ? "y" : "", suffix);
}

static void result_apply(lv_obj_t *root, const ResultView &v)
{
  uint32_t bg = pal::ERROR_BG, fg = pal::TEXT;
  const char *title = "";
  char sub1[96] = "";
  const char *sub2 = v.time;
  // Title fonts carry only the letters of ui_text.h; see fonts/build_fonts.ps1.
  switch (v.kind)
  {
  case RES_IN: bg = pal::IN_BG; title = T_RESULT_IN; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_OUT: bg = pal::OUT_BG; fg = pal::OUT_TEXT; title = T_RESULT_OUT; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_UNKNOWN: title = T_RESULT_UNKNOWN; break;
  case RES_INACTIVE: title = T_RESULT_INACTIVE; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_ENROLLED: bg = pal::IN_BG; title = T_RESULT_ENROLLED; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_CONFLICT:
  {
    title = T_RESULT_CONFLICT;
    char d[80];
    dative(v.name, d, sizeof(d));
    snprintf(sub1, sizeof(sub1), T_RESULT_CONFLICT_FMT, d);
    break;
  }
  case RES_SAVED: bg = pal::LEGACY_SAVED; title = T_RESULT_SAVED; snprintf(sub1, sizeof(sub1), "%s", T_RESULT_SAVED_SUB); break;
  case RES_RANDOM: title = T_RESULT_RANDOM; snprintf(sub1, sizeof(sub1), "%s", T_RESULT_RANDOM_SUB); break;
  case RES_QUEUE_FULL: title = T_RESULT_QUEUE_FULL; snprintf(sub1, sizeof(sub1), "%s", T_RESULT_QUEUE_FULL_SUB); break;
  case RES_QUEUE_ERROR: title = T_RESULT_QUEUE_ERROR; break;
  case RES_UNPAIRED: title = T_RESULT_UNPAIRED; snprintf(sub1, sizeof(sub1), "%s", T_RESULT_UNPAIRED_SUB); break;
  }

  const lv_font_t *tf = &lv_font_sc700_88;
  if (v.kind != RES_IN && v.kind != RES_OUT)
  {
    tf = &lv_font_sc700_54;
    if (textWidth(title, tf) > SCREEN_W - 2 * PAD - 8) tf = &lv_font_sc700_40;
  }
  setColor(root, bg);
  lv_obj_set_style_text_font(s_resTitle, tf, 0);
  lv_obj_set_style_text_color(s_resTitle, lv_color_hex(fg), 0);
  lv_label_set_text(s_resTitle, title);

  // Long names drop to the smaller font before they wrap.
  const lv_font_t *sf = &lv_font_b600_36;
  if ((v.kind == RES_IN || v.kind == RES_OUT || v.kind == RES_ENROLLED || v.kind == RES_INACTIVE) &&
      textWidth(sub1, sf) > SCREEN_W - 2 * PAD - 8)
    sf = &lv_font_b600_24;
  if (v.kind == RES_SAVED || v.kind == RES_RANDOM || v.kind == RES_QUEUE_FULL || v.kind == RES_UNPAIRED) sf = &lv_font_b600_24;
  lv_obj_set_style_text_font(s_resSub1, sf, 0);
  lv_obj_set_style_text_color(s_resSub1, lv_color_hex(fg), 0);
  lv_label_set_text(s_resSub1, sub1);
  if (sub1[0]) lv_obj_remove_flag(s_resSub1, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s_resSub1, LV_OBJ_FLAG_HIDDEN);

  lv_obj_set_style_text_color(s_resSub2, lv_color_hex(fg), 0);
  lv_label_set_text(s_resSub2, sub2);
  if (sub2[0]) lv_obj_remove_flag(s_resSub2, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s_resSub2, LV_OBJ_FLAG_HIDDEN);
}

void ui_show_result(const ResultView &v, uint32_t ms)
{
  s_resView = v;
  if (screens_is_open(SCR_RESULT)) result_apply(s_resPanel, s_resView);
  else screens_open(SCR_RESULT); // build applies the stored view
  s_resUntil = millis() + ms;
  if (!s_resUntil) s_resUntil = 1;
}

bool ui_result_active() { return s_resUntil != 0 && screens_is_open(SCR_RESULT); }

// ---- enrolment ---------------------------------------------------------------------------

void ui_enroll_show(const char *staffName, int secsLeft)
{
  if (secsLeft < 0) secsLeft = 0;
  bool nameChanged = strncmp(s_enrNameStr, staffName, sizeof(s_enrNameStr)) != 0;
  if (nameChanged) snprintf(s_enrNameStr, sizeof(s_enrNameStr), "%s", staffName);
  bool secsChanged = secsLeft != s_enrSecsVal;
  s_enrSecsVal = secsLeft;
  if (!screens_is_open(SCR_ENROLL))
  {
    screens_open(SCR_ENROLL); // build reads the stored name and seconds
    return;
  }
  if (nameChanged) lv_label_set_text(s_enrName, s_enrNameStr);
  if (secsChanged) lv_label_set_text_fmt(s_enrSecs, "%d", s_enrSecsVal);
}

void ui_enroll_hide()
{
  screens_close(SCR_ENROLL);
  s_enrSecsVal = 60;
}

bool ui_enroll_active() { return screens_is_open(SCR_ENROLL); }

// ---- identify / tick -----------------------------------------------------------------------

void ui_identify(bool on)
{
  s_idUntil = on ? millis() + 4000 : 0;
  if (on)
  {
    // Built once; ui_tick blinks it with the HIDDEN flag.
    bool fresh = !screens_is_open(SCR_IDENTIFY);
    lv_obj_t *r = screens_open(SCR_IDENTIFY);
    if (r && fresh) lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
  }
  else screens_close(SCR_IDENTIFY);
}

void ui_tick()
{
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  showcase_tick();
#endif
  uint32_t now = millis();
  if (s_resUntil && !screens_is_open(SCR_RESULT)) s_resUntil = 0; // closed from outside (dev command)
  if (s_resUntil && (int32_t)(now - s_resUntil) >= 0)
  {
    s_resUntil = 0;
    screens_close(SCR_RESULT);
  }
  if (s_idUntil)
  {
    if ((int32_t)(now - s_idUntil) >= 0) ui_identify(false);
    else
    {
      bool show = (now / 350) % 2 == 0;
      lv_obj_t *r = screens_root(SCR_IDENTIFY);
      if (r && show == lv_obj_has_flag(r, LV_OBJ_FLAG_HIDDEN))
      {
        if (show) lv_obj_remove_flag(r, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
      }
    }
  }
}
