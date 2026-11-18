#include "ui.h"
#include <Arduino.h>
#include <math.h>
#include <lvgl.h>
#include "fonts/fonts.h"
#include "icons/icons.h"
#include "ui_palette.h"
#include "ui_screens.h"
#include "ui_showcase.h"
#include "tone.h"
#include "ui_text.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define ENROLL_WINDOW_S 60 // same as session.cpp; only scales the progress bar

// ---- helpers -----------------------------------------------------------------------

static lv_obj_t *plain(lv_obj_t *parent)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius)
{
  lv_obj_t *o = plain(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}

static lv_obj_t *disc(lv_obj_t *parent, int d, uint32_t color) { return box(parent, 0, 0, d, d, color, d / 2); }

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

// Wrapping label of a fixed width; the height follows the text.
static lv_obj_t *wrapLabel(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int width, const char *text)
{
  lv_obj_t *l = label(parent, font, color, text);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(l, width);
  return l;
}

static lv_obj_t *icon(lv_obj_t *parent, const lv_image_dsc_t *img, uint32_t color)
{
  lv_obj_t *im = lv_image_create(parent);
  lv_image_set_src(im, img);
  // A8 images take their color from the image recolor style.
  lv_obj_set_style_image_recolor(im, lv_color_hex(color), 0);
  lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
  return im;
}

static void flex(lv_obj_t *o, lv_flex_flow_t flow, lv_flex_align_t main, lv_flex_align_t cross)
{
  lv_obj_set_flex_flow(o, flow);
  lv_obj_set_flex_align(o, main, cross, cross);
}

static void setText(lv_obj_t *l, char *cache, size_t cap, const char *text)
{
  if (strncmp(cache, text, cap) == 0) return;
  snprintf(cache, cap, "%s", text);
  lv_label_set_text(l, text);
}

static void setColor(lv_obj_t *o, uint32_t color) { lv_obj_set_style_bg_color(o, lv_color_hex(color), 0); }

static void show(lv_obj_t *o, bool on)
{
  if (!o) return;
  if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static int textWidth(const char *text, const lv_font_t *font)
{
  lv_point_t sz;
  lv_text_get_size(&sz, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return sz.x;
}

// First font of the list in which the text fits the width; the last one when none does.
static const lv_font_t *fitFont(const char *text, int width, const lv_font_t *const *fonts, int n)
{
  for (int i = 0; i < n - 1; i++)
    if (textWidth(text, fonts[i]) <= width) return fonts[i];
  return fonts[n - 1];
}

// Thin bar: a track with a fill that is resized with setBarFill.
static lv_obj_t *makeBar(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t track, uint32_t fill, lv_obj_t **fillOut)
{
  lv_obj_t *t = box(parent, x, y, w, h, track, radius);
  lv_obj_set_style_clip_corner(t, true, 0);
  *fillOut = box(t, 0, 0, 0, h, fill, radius);
  return t;
}

static void setBarFill(lv_obj_t *fillObj, int fullW, int pct)
{
  if (!fillObj) return;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  int w = fullW * pct / 100;
  if (lv_obj_get_width(fillObj) != w) lv_obj_set_width(fillObj, w);
}

// ---- idle screen -------------------------------------------------------------------

static lv_obj_t *s_qrBox;
static lv_obj_t *s_qrArea;
static lv_obj_t *s_qrOverlay;
static lv_obj_t *s_qrOverlayTitle;
static lv_obj_t *s_qrOverlayIcon;
static lv_obj_t *s_qrCaption;
static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_noticeDisc;
static lv_obj_t *s_noticeIcon;
static lv_obj_t *s_notice;
static lv_obj_t *s_sub;

static lv_obj_t *s_name;
static lv_obj_t *s_update;
static lv_obj_t *s_pending;
static lv_obj_t *s_wifiArc[3];
static lv_obj_t *s_wifiDot;
static lv_obj_t *s_wifiX;
static lv_obj_t *s_wifiText;
static lv_obj_t *s_srvDot;
static lv_obj_t *s_srvText;

static lv_obj_t *s_hold;
static lv_obj_t *s_holdArc;

static char c_wifi[16], c_server[24], c_pending[32], c_clock[8], c_date[40], c_name[56], c_notice[64], c_sub[48];
static char c_qrCaption[32], c_qrTitle[32];
static int s_lastLevel = -1;
static WifiReason s_wifiReason = WR_NONE;
static int s_lastServer = -1;
static bool s_online = true;
static QrState s_qrState = QR_LIVE;
static NoticeLevel s_noticeLevel = NOTICE_IDLE;
static const char *s_noticeSub; // optional second line under the notice (a T_ constant), replaces the idle hint
static char s_devName[56];

// ---- overlays ----------------------------------------------------------------------

enum EnrMode : uint8_t
{
  ENR_WAIT,     // waiting for the card (KartTanimlama)
  ENR_DONE,     // card assigned (KartAtandi)
  ENR_CONFLICT, // card belongs to somebody else (KartCakisma)
};

// Panel state lives in plain variables; the objects exist only while the panel is open.
static lv_obj_t *s_resBar;
static lv_obj_t *s_resFill;
static uint32_t s_resUntil;
static uint32_t s_resStart;
static uint32_t s_resDur;
static int s_resFillPct = -1;
static ResultView s_resView;

static lv_obj_t *s_enrName;
static lv_obj_t *s_enrSecs;
static lv_obj_t *s_enrFill;
static void (*s_cancelCb)();
static char s_enrNameStr[56];
static int s_enrSecsVal = ENROLL_WINDOW_S;
static EnrMode s_enrMode = ENR_WAIT;
static bool s_enrByResult;   // opened by ui_show_result, not by the session: close it when the result is over
static bool s_enrHidePending; // hide requested while "Kart atandı" is showing: close when its time is over

static lv_obj_t *s_idName;
static uint32_t s_idUntil;

enum InfoKind : uint8_t
{
  INFO_NONE,
  INFO_MAINT,
  INFO_UPDATE,
};
static InfoKind s_infoKind = INFO_NONE;
static int s_maintPct;
static int s_maintSecs;
static char s_updVersion[24];
static lv_obj_t *s_maintPctLabel;
static lv_obj_t *s_maintFill;
static lv_obj_t *s_maintSecsLabel;

static void on_cancel(lv_event_t *)
{
  if (s_cancelCb) s_cancelCb();
}

// ---- Turkish suffixes ------------------------------------------------------------------

struct Harmony
{
  bool back;       // last vowel is a back vowel
  bool haveVowel;
  bool endsVowel;
  uint32_t lastCp; // last code point
};

static Harmony harmony(const char *name)
{
  Harmony h = {false, false, false, 0};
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
      h.haveVowel = true;
      h.back = isBack;
    }
    h.endsVowel = isBack || isFront;
    h.lastCp = cp;
    p += n;
  }
  return h;
}

// Dative suffix with vowel harmony: "Ahmet Yılmaz'a", "Ayşe Demir'e", "Ayşe'ye".
[[maybe_unused]] static void dative(const char *name, char *out, size_t cap)
{
  Harmony h = harmony(name);
  const char *suffix = h.back || !h.haveVowel ? "a" : "e";
  snprintf(out, cap, "%s'%s%s", name, h.endsVowel ? "y" : "", suffix);
}

// Ablative suffix with vowel harmony and consonant hardening: "Mehmet Kaya'dan", "Ayşe Demir'den", "Ahmet'ten", "Filiz'den".
static void ablative(const char *name, char *out, size_t cap)
{
  Harmony h = harmony(name);
  uint32_t c = h.lastCp;
  if (c >= 'A' && c <= 'Z') c += 32;
  bool hard = !h.endsVowel && (c == 'f' || c == 's' || c == 't' || c == 'k' || c == 'h' || c == 'p' || c == 0xE7 /* ç */ ||
                               c == 0xC7 /* Ç */ || c == 0x15F /* ş */ || c == 0x15E /* Ş */);
  snprintf(out, cap, "%s'%s%s", name, hard ? "t" : "d", h.back || !h.haveVowel ? "an" : "en");
}

// ---- idle layout -------------------------------------------------------------------------

// The text block of the idle screen is centred in the area right of the QR card; its width follows the texts.
static void layoutIdle()
{
  const lv_font_t *cf = &lv_font_sc600_92;
  const lv_font_t *df = &lv_font_b500_20;
  const lv_font_t *nf = &lv_font_b600_23;
  const lv_font_t *sf = &lv_font_b400_15;
  const int colX = 208, colW = 256, indent = 46, clockH = 85; // 92 px * 0.92 line height of the design

  bool subOn = s_noticeLevel == NOTICE_IDLE || s_noticeSub;
  const char *sub = s_noticeSub ? s_noticeSub : (s_online ? T_IDLE_SUB_ONLINE : T_IDLE_SUB_OFFLINE);
  int w = textWidth("00:00", cf);
  int nw = indent + textWidth(c_notice, nf);
  if (nw > w) w = nw;
  if (subOn)
  {
    int sw = indent + textWidth(sub, sf);
    if (sw > w) w = sw;
  }
  if (w > colW) w = colW;
  int x = colX + (colW - w) / 2;

  int total = clockH + 4 + df->line_height + 22 + 36 + (subOn ? 4 + sf->line_height : 0);
  int top = 16 + (212 - total) / 2;
  if (top < 8) top = 8;

  // Clock and date are centred over the column (user, 2026-11-07); the notice rows stay left-aligned in the block.
  lv_obj_set_width(s_clock, colW);
  lv_obj_set_style_text_align(s_clock, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_clock, colX, top - (cf->line_height - clockH) / 2);
  int y = top + clockH + 4;
  lv_obj_set_width(s_date, colW);
  lv_obj_set_style_text_align(s_date, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_date, colX, y);
  y += df->line_height + 22;
  lv_obj_set_pos(s_noticeDisc, x, y);
  lv_obj_set_pos(s_notice, x + indent, y + (36 - nf->line_height) / 2);
  lv_obj_set_width(s_notice, w - indent);
  y += 36 + 4;
  setText(s_sub, c_sub, sizeof(c_sub), sub);
  lv_obj_set_pos(s_sub, x + indent, y);
  lv_obj_set_width(s_sub, w - indent);
  show(s_sub, subOn);
}

static void applyHoldProgress(int pct)
{
  if (!s_hold) return;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  show(s_hold, pct > 0);
  if (pct > 0) lv_arc_set_value(s_holdArc, pct);
}

// ---- enrolment panels --------------------------------------------------------------------

static void enroll_fill(lv_obj_t *root);

static lv_obj_t *enrollTopBar(lv_obj_t *root, bool withPill)
{
  lv_obj_t *bar = box(root, 0, 0, SCREEN_W, 44, pal::ON_ACCENT, 0);
  lv_obj_t *left = plain(bar);
  lv_obj_set_size(left, LV_SIZE_CONTENT, 44);
  lv_obj_set_pos(left, 16, 0);
  flex(left, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(left, 8, 0);
  icon(left, &img_card_18, pal::ACCENT);
  label(left, &lv_font_b600_16, pal::ICON_LIGHT, T_ENROLL_TITLE);
  if (withPill)
  {
    lv_obj_t *pill = plain(bar);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(pill, lv_color_hex(pal::ACCENT), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pill, 12, 0);
    lv_obj_set_style_pad_hor(pill, 10, 0);
    lv_obj_set_style_pad_ver(pill, 3, 0);
    char b[24];
    snprintf(b, sizeof(b), T_ENROLL_SECS_FMT, s_enrSecsVal);
    s_enrSecs = label(pill, &lv_font_b600_15, pal::GROUND, b);
    lv_obj_align(pill, LV_ALIGN_RIGHT_MID, -16, 0);
  }
  return bar;
}

static void enrollProgress(lv_obj_t *root)
{
  makeBar(root, 0, 44, SCREEN_W, 4, 0, pal::BUTTON_BG, pal::ACCENT, &s_enrFill);
  setBarFill(s_enrFill, SCREEN_W, s_enrSecsVal * 100 / ENROLL_WINDOW_S);
}

static void enrollCancelButton(lv_obj_t *root)
{
  const lv_font_t *f = &lv_font_b600_17;
  int w = textWidth(T_ENROLL_CANCEL, f) + 36;
  if (w < 112) w = 112;
  lv_obj_t *btn = lv_button_create(root);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, w, 44);
  lv_obj_set_pos(btn, SCREEN_W - 16 - w, SCREEN_H - 14 - 44);
  lv_obj_set_style_bg_color(btn, lv_color_hex(pal::BUTTON_BG), 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(btn, 2, 0);
  lv_obj_set_style_border_color(btn, lv_color_hex(pal::OUTLINE), 0);
  lv_obj_set_style_radius(btn, 8, 0);
  lv_obj_t *bl = label(btn, f, pal::TEXT, T_ENROLL_CANCEL);
  lv_obj_center(bl);
  lv_obj_add_event_cb(btn, on_cancel, LV_EVENT_CLICKED, NULL);
}

// Row of a round icon and a text column, centred in the given band.
static lv_obj_t *enrollBody(lv_obj_t *root, int y, int h, int gap)
{
  lv_obj_t *row = plain(root);
  lv_obj_set_pos(row, 0, y);
  lv_obj_set_size(row, SCREEN_W, h);
  flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(row, 22, 0);
  lv_obj_set_style_pad_column(row, gap, 0);
  return row;
}

static lv_obj_t *textColumn(lv_obj_t *row, int width, int gap)
{
  lv_obj_t *col = plain(row);
  lv_obj_set_size(col, width, LV_SIZE_CONTENT);
  flex(col, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(col, gap, 0);
  return col;
}

static void enroll_wait(lv_obj_t *root)
{
  enrollTopBar(root, true);
  enrollProgress(root);
  lv_obj_t *row = enrollBody(root, 48, SCREEN_H - 48 - 58, 22);
  lv_obj_t *outer = disc(row, 116, pal::ENROLL_ICON_OUTER_BG);
  lv_obj_t *inner = disc(outer, 84, pal::ENROLL_ICON_INNER_BG);
  lv_obj_center(inner);
  lv_obj_center(icon(inner, &img_card_tap_46, pal::ACCENT));
  int colW = SCREEN_W - 22 - 116 - 22 - 22;
  lv_obj_t *col = textColumn(row, colW, 6);
  s_enrName = lineLabel(col, &lv_font_b600_32, pal::TEXT, colW, LV_TEXT_ALIGN_LEFT);
  lv_label_set_text(s_enrName, s_enrNameStr);
  wrapLabel(col, &lv_font_b500_19, pal::TEXT_SECONDARY, colW, T_ENROLL_SUB);
  lv_obj_t *note = wrapLabel(col, &lv_font_b400_14, pal::TEXT_MUTED, colW, T_ENROLL_NOTE);
  lv_obj_set_style_margin_top(note, 4, 0);
  enrollCancelButton(root);
}

static void enroll_done(lv_obj_t *root)
{
  enrollTopBar(root, false);
  const lv_font_t *footF = &lv_font_b400_13;
  int footH = footF->line_height + 14;
  lv_obj_t *row = enrollBody(root, 44, SCREEN_H - 44 - footH, 22);
  lv_obj_t *check = disc(row, 104, pal::IN_BG);
  lv_obj_center(icon(check, &img_check_54, pal::ON_COLOR));
  int colW = SCREEN_W - 22 - 104 - 22 - 22;
  lv_obj_t *col = textColumn(row, colW, 6);
  label(col, &lv_font_sc700_40, pal::TEXT, T_ENROLLED_TITLE);
  lv_obj_t *nm = lineLabel(col, &lv_font_b600_26, pal::TEXT, colW, LV_TEXT_ALIGN_LEFT);
  lv_label_set_text(nm, s_resView.name);
  lv_obj_t *note = wrapLabel(col, &lv_font_b400_15, pal::TEXT_MUTED, colW, T_ENROLLED_NOTE);
  lv_obj_set_style_margin_top(note, 4, 0);
  lv_obj_t *foot = label(root, footF, pal::TEXT_MUTED, T_ENROLLED_FOOT);
  lv_obj_set_pos(foot, 16, SCREEN_H - 14 - footF->line_height);
}

static void enroll_conflict(lv_obj_t *root)
{
  enrollTopBar(root, true);
  enrollProgress(root);
  lv_obj_t *row = enrollBody(root, 48, SCREEN_H - 48 - 58, 20);
  lv_obj_t *warn = disc(row, 92, pal::ERROR_BG);
  lv_obj_center(icon(warn, &img_warning_44, pal::ON_COLOR));
  int colW = SCREEN_W - 22 - 92 - 20 - 22;
  lv_obj_t *col = textColumn(row, colW, 5);
  label(col, &lv_font_b600_24, pal::TEXT, T_CONFLICT_TITLE);
  char abl[96];
  if (s_resView.name[0])
  {
    lv_obj_t *nm = lineLabel(col, &lv_font_b700_22, pal::ERROR_TEXT, colW, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(nm, s_resView.name);
    ablative(s_resView.name, abl, sizeof(abl));
  }
  else snprintf(abl, sizeof(abl), "%s", T_CONFLICT_SOMEONE_ABL);
  char note[200];
  snprintf(note, sizeof(note), T_CONFLICT_NOTE_FMT, abl);
  lv_obj_t *nl = wrapLabel(col, &lv_font_b400_15, pal::TEXT_MUTED, colW, note);
  lv_obj_set_style_margin_top(nl, 4, 0);
  enrollCancelButton(root);
}

// Pointers are reset first: the children of the previous mode are deleted here.
static void enroll_fill(lv_obj_t *root)
{
  lv_obj_clean(root);
  s_enrName = nullptr;
  s_enrSecs = nullptr;
  s_enrFill = nullptr;
  lv_obj_set_style_bg_color(root, lv_color_hex(pal::GROUND), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  switch (s_enrMode)
  {
  case ENR_DONE: enroll_done(root); break;
  case ENR_CONFLICT: enroll_conflict(root); break;
  default: enroll_wait(root); break;
  }
}

static void build_enroll(lv_obj_t *root) { enroll_fill(root); }

static void destroyed_enroll()
{
  s_enrName = nullptr;
  s_enrSecs = nullptr;
  s_enrFill = nullptr;
}

// ---- result panel ------------------------------------------------------------------------

struct ResSpec
{
  uint32_t bg, bar, fill, disc, ink, sub;
  const lv_image_dsc_t *icon;
  int discD;
  int hdrH;
  const lv_font_t *titleFont;
  const char *title;
  const char *head;
  const char *note;
};

// Birthday celebration (13.5 s, in step with the birthday song played separately by tone_play):
//   phase 1 (0 .. PHASE2)      cake rises, candles light, first confetti burst, title/name still faint
//   phase 2 (PHASE2 .. PHASE3) "iyi ki doğdun" fully visible, name pulses, confetti rains
//   phase 3 (PHASE3 .. PHASE4) coloured beads wave across the bottom, the bird glides in from the right edge
//   phase 4 (PHASE4 .. TOTAL)  bird lands beside the cake, sparse confetti, entry time line fades in
// Phase times are measured from the start of the result screen and are tuned against the clip.
// One lv_timer drives everything: a fixed pool of particle objects is moved and re-shaped, nothing is created or
// deleted during the show. The timer is deleted by bday_stop() (rebuild, close, tap).
#define BDAY_PHASE2_MS 4400
#define BDAY_PHASE3_MS 8900
#define BDAY_PHASE4_MS 11500
#define BDAY_TOTAL_MS 13500
#define BDAY_TICK_MS 60
#define BDAY_CONFETTI_COUNT 24
#define BDAY_RISE_MS 1000        // cake rise
#define BDAY_FLAME_ON_MS 900     // candles light up
#define BDAY_BURST_X (SCREEN_W / 2)
#define BDAY_BURST_Y 140
#define BDAY_BEAD_D 10
#define BDAY_BEAD_BASE_Y 252
#define BDAY_BIRD_LAND_MS 500    // glide lasts until PHASE4 + this
#define BDAY_PAD_X 26            // root padding: ignore-layout children are positioned inside it
#define BDAY_PAD_Y 20
#define BDAY_FAINT_OPA 70

struct Particle
{
  lv_obj_t *o;
  int16_t w, h;
  bool round;
  bool shown;
  int16_t x0, vx, vyBurst, vyRain;
  uint16_t delay, off;
};

static Particle s_bp[BDAY_CONFETTI_COUNT];
static lv_timer_t *s_bdayTimer;
static lv_obj_t *s_bdayCake;
static lv_obj_t *s_bdayFlame[3];
static lv_obj_t *s_bdayBird;
static lv_obj_t *s_bdayTitle;
static lv_obj_t *s_bdayName;
static lv_obj_t *s_bdaySub;
static int s_bdayBirdX, s_bdayBirdY; // final (landed) screen position
static int s_bdayPhase;
static int s_bdayTitleOpa = -1;
static int s_bdaySubOpa = -1;
static int s_bdayNameMix = -1;
static int s_bdayFlameH[3];

// Positions are screen coordinates; the root's padding is subtracted.
static void placeAbs(lv_obj_t *o, int sx, int sy) { lv_obj_set_pos(o, sx - BDAY_PAD_X, sy - BDAY_PAD_Y); }

static void bday_stop()
{
  if (s_bdayTimer)
  {
    lv_timer_delete(s_bdayTimer);
    s_bdayTimer = nullptr;
  }
  for (int i = 0; i < BDAY_CONFETTI_COUNT; i++) s_bp[i].o = nullptr;
  s_bdayCake = s_bdayBird = s_bdayTitle = s_bdayName = s_bdaySub = nullptr;
  for (int i = 0; i < 3; i++) s_bdayFlame[i] = nullptr;
}

// Touching the celebration ends it at once, together with the song.
static void on_bday_tap(lv_event_t *)
{
  tone_stop();
  s_resUntil = 0;
  screens_close(SCR_RESULT);
}

static void pShow(Particle &p, bool on)
{
  if (p.shown == on) return;
  p.shown = on;
  show(p.o, on);
}

static void pShape(Particle &p, bool bead)
{
  int w = bead ? BDAY_BEAD_D : p.w, h = bead ? BDAY_BEAD_D : p.h;
  lv_obj_set_size(p.o, w, h);
  lv_obj_set_style_radius(p.o, (bead || p.round) ? w / 2 : 1, 0);
}

static void birthday_confetti(lv_obj_t *root)
{
  const int nColors = sizeof(pal::BDAY_CONFETTI) / sizeof(pal::BDAY_CONFETTI[0]);
  uint32_t seed = 0x2F6E2B1u; // fixed seed: the same pattern every time, no rand() state touched
  auto next = [&seed]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
  for (int i = 0; i < BDAY_CONFETTI_COUNT; i++)
  {
    Particle &p = s_bp[i];
    p.w = 6 + (int)(next() % 5); // 6..10 px
    p.round = (next() & 1) != 0;
    p.h = p.round ? p.w : p.w + 2 + (int)(next() % 3);
    p.x0 = (i * (SCREEN_W - 12) / BDAY_CONFETTI_COUNT) + (int)(next() % 14);
    p.vx = -170 + (int)(next() % 341);
    p.vyBurst = -300 + (int)(next() % 161);
    p.vyRain = 90 + (int)(next() % 81);
    p.delay = 450 + next() % 400;
    p.off = next() % 200;
    p.shown = false;
    p.o = box(root, 0, 0, p.w, p.h, pal::BDAY_CONFETTI[(i + (int)(next() % 3)) % nColors], p.round ? p.w / 2 : 1);
    lv_obj_add_flag(p.o, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_flag(p.o, LV_OBJ_FLAG_HIDDEN);
  }
}

// Rain: starts above the screen (staggered by off), wraps from the bottom back to the top.
static bool pRain(Particle &p, int i, float tau, float speed, int &x, int &y)
{
  const int L = SCREEN_H + 24;
  float s = p.vyRain * speed * tau - p.off;
  if (s < 0) return false;
  y = (int)fmodf(s, (float)L) - 12;
  x = p.x0 + (int)(8.0f * sinf(tau * 4.0f + i));
  return true;
}

static void bday_tick(lv_timer_t *)
{
  uint32_t t = millis() - s_resStart;
  if (t > BDAY_TOTAL_MS) t = BDAY_TOTAL_MS;
  float ts = t / 1000.0f;
  int phase = t < BDAY_PHASE2_MS ? 1 : t < BDAY_PHASE3_MS ? 2 : t < BDAY_PHASE4_MS ? 3 : 4;

  if (phase != s_bdayPhase)
  {
    bool beads = phase == 3;
    if (beads != (s_bdayPhase == 3))
      for (int i = 0; i < BDAY_CONFETTI_COUNT; i++) pShape(s_bp[i], beads);
    s_bdayPhase = phase;
  }

  // Particles
  for (int i = 0; i < BDAY_CONFETTI_COUNT; i++)
  {
    Particle &p = s_bp[i];
    int x = 0, y = 0;
    bool on = false;
    switch (phase)
    {
    case 1:
      if (t >= p.delay)
      {
        float tau = (t - p.delay) / 1000.0f;
        x = BDAY_BURST_X + (int)(p.vx * tau);
        y = BDAY_BURST_Y + (int)(p.vyBurst * tau + 140.0f * tau * tau); // gravity 280 px/s^2
        on = y < SCREEN_H && x > -12 && x < SCREEN_W + 12;
      }
      break;
    case 2:
      on = pRain(p, i, (t - BDAY_PHASE2_MS) / 1000.0f, 1.0f, x, y);
      break;
    case 3:
      x = 12 + i * (SCREEN_W - 24) / (BDAY_CONFETTI_COUNT - 1) - BDAY_BEAD_D / 2;
      y = BDAY_BEAD_BASE_Y - BDAY_BEAD_D / 2 + (int)(6.0f * sinf(ts * 6.0f + i * 0.55f));
      on = true;
      break;
    default:
      on = i % 3 == 0 && pRain(p, i, (t - BDAY_PHASE4_MS) / 1000.0f, 0.8f, x, y);
      break;
    }
    if (on) placeAbs(p.o, x, y);
    pShow(p, on);
  }

  // Cake: rises with an overshoot, then bobs. Candle flames flicker once lit.
  if (s_bdayCake)
  {
    float ty;
    if (t < BDAY_RISE_MS)
    {
      float q = t / (float)BDAY_RISE_MS - 1.0f;
      float f = 1.0f + 2.70158f * q * q * q + 1.70158f * q * q; // ease-out-back
      ty = 200.0f * (1.0f - f);
    }
    else ty = -3.5f * (1.0f - cosf((t - BDAY_RISE_MS) / 1000.0f * 5.2f));
    lv_obj_set_style_translate_y(s_bdayCake, (int)ty, 0);
    bool lit = t >= BDAY_FLAME_ON_MS;
    for (int i = 0; i < 3; i++)
    {
      if (!s_bdayFlame[i]) continue;
      show(s_bdayFlame[i], lit);
      if (!lit) continue;
      int h = 8 + (int)lroundf(3.0f * sinf(ts * 21.0f + i * 2.1f));
      if (h != s_bdayFlameH[i])
      {
        s_bdayFlameH[i] = h;
        lv_obj_set_height(s_bdayFlame[i], h);
        lv_obj_set_y(s_bdayFlame[i], 16 - h);
      }
    }
  }

  // Title and name: faint until phase 2, then fully visible.
  if (s_bdayTitle)
  {
    int opa = BDAY_FAINT_OPA;
    if (t >= BDAY_PHASE2_MS - 500)
    {
      int d = (int)(t - (BDAY_PHASE2_MS - 500));
      opa = d >= 700 ? 255 : BDAY_FAINT_OPA + (255 - BDAY_FAINT_OPA) * d / 700;
      opa &= ~7;
    }
    if (opa != s_bdayTitleOpa)
    {
      s_bdayTitleOpa = opa;
      lv_obj_set_style_text_opa(s_bdayTitle, (lv_opa_t)opa, 0);
      if (s_bdayName) lv_obj_set_style_text_opa(s_bdayName, (lv_opa_t)opa, 0);
    }
  }
  if (s_bdayName)
  {
    // Colour pulse on the beat (about 120 per minute) during phase 2.
    int mix = phase == 2 ? (int)((sinf(ts * 12.57f) * 0.5f + 0.5f) * 255.0f) & ~31 : 0;
    if (mix != s_bdayNameMix)
    {
      s_bdayNameMix = mix;
      lv_color_t c = lv_color_mix(lv_color_hex(pal::BDAY_NAME_ACCENT), lv_color_hex(pal::ON_COLOR), (uint8_t)mix);
      lv_obj_set_style_text_color(s_bdayName, c, 0);
    }
  }

  // Bird: hidden until phase 3, glides in from the right edge with a sine wobble, lands in phase 4.
  if (s_bdayBird)
  {
    bool flying = t >= BDAY_PHASE3_MS;
    show(s_bdayBird, flying);
    if (flying)
    {
      float p = (t - BDAY_PHASE3_MS) / (float)(BDAY_PHASE4_MS + BDAY_BIRD_LAND_MS - BDAY_PHASE3_MS);
      if (p > 1.0f) p = 1.0f;
      float e = 1.0f - (1.0f - p) * (1.0f - p);
      int startX = SCREEN_W + 4;
      int x = startX + (int)((s_bdayBirdX - startX) * e);
      int y = s_bdayBirdY + (int)((1.0f - p) * (-12.0f + 14.0f * sinf(p * 13.0f)));
      placeAbs(s_bdayBird, x, y);
    }
  }

  // Entry time line fades in during phase 4.
  if (s_bdaySub)
  {
    int opa = 0;
    if (t >= BDAY_PHASE4_MS)
    {
      int d = (int)(t - BDAY_PHASE4_MS);
      opa = d >= 600 ? 255 : 255 * d / 600;
      opa &= ~7;
    }
    if (opa != s_bdaySubOpa)
    {
      s_bdaySubOpa = opa;
      lv_obj_set_style_text_opa(s_bdaySub, (lv_opa_t)opa, 0);
    }
  }
}

static void birthday_build(lv_obj_t *root, const ResultView &v)
{
  const int innerW = SCREEN_W - 52;
  setColor(root, pal::BDAY_BG);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  flex(root, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(root, BDAY_PAD_X, 0);
  lv_obj_set_style_pad_top(root, BDAY_PAD_Y, 0);
  lv_obj_set_style_pad_row(root, 0, 0);
  lv_obj_add_event_cb(root, on_bday_tap, LV_EVENT_CLICKED, NULL);

  birthday_confetti(root); // created first: everything below is drawn over it

  // Title: 54 px, 40 px when it does not fit. The box is the font's line height (İ dot / Ğ breve are not clipped).
  const lv_font_t *const titleFonts[] = {&lv_font_sc700_54, &lv_font_sc700_40};
  const lv_font_t *tf = fitFont(T_RESULT_BIRTHDAY, innerW - 16, titleFonts, 2);
  lv_obj_t *tl = lineLabel(root, tf, pal::ON_COLOR, innerW, LV_TEXT_ALIGN_CENTER);
  lv_label_set_text(tl, T_RESULT_BIRTHDAY);
  lv_obj_set_style_text_letter_space(tl, 1, 0);
  lv_obj_set_style_text_opa(tl, BDAY_FAINT_OPA, 0);

  lv_obj_t *dc = disc(root, 64, pal::BDAY_ICON_BG);
  lv_obj_set_style_margin_top(dc, 4, 0);
  lv_obj_center(icon(dc, &img_cake_44, pal::ON_COLOR));
  // Candle flames above the three dots of the cake icon (dots at x 8/12/16 of 24, y 4.5, icon drawn at 44 px).
  const int flameCx[3] = {25, 32, 39};
  for (int i = 0; i < 3; i++)
  {
    s_bdayFlameH[i] = 0;
    s_bdayFlame[i] = box(dc, flameCx[i] - 3, 8, 6, 8, pal::BDAY_FLAME, 3);
    lv_obj_add_flag(s_bdayFlame[i], LV_OBJ_FLAG_HIDDEN);
  }

  const lv_font_t *const nameFonts[] = {&lv_font_b600_36, &lv_font_b600_30, &lv_font_b600_26};
  const lv_font_t *nf = fitFont(v.name, innerW, nameFonts, 3);
  lv_obj_t *nl = lineLabel(root, nf, pal::ON_COLOR, innerW, LV_TEXT_ALIGN_CENTER);
  lv_label_set_text(nl, v.name);
  lv_obj_set_style_margin_top(nl, 10, 0);
  lv_obj_set_style_text_opa(nl, BDAY_FAINT_OPA, 0);

  s_bdaySub = nullptr;
  if (v.time[0])
  {
    char sub[32];
    snprintf(sub, sizeof(sub), T_RESULT_BIRTHDAY_SUB_FMT, v.time);
    lv_obj_t *sl = lineLabel(root, &lv_font_b500_21, pal::BDAY_SUB_TEXT, innerW, LV_TEXT_ALIGN_CENTER);
    lv_label_set_text(sl, sub);
    lv_obj_set_style_margin_top(sl, 6, 0);
    lv_obj_set_style_text_opa(sl, LV_OPA_TRANSP, 0);
    s_bdaySub = sl;
  }

  // The cake's final place decides where the bird lands (right beside it); read before the rise offset is applied.
  lv_obj_update_layout(root);
  lv_area_t ca;
  lv_obj_get_coords(dc, &ca);
  const int birdD = 56;
  s_bdayBirdX = ca.x2 + 1 + 10;
  s_bdayBirdY = ca.y1 + (64 - birdD) / 2;
  lv_obj_t *bd = disc(root, birdD, pal::BDAY_ICON_BG);
  lv_obj_add_flag(bd, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_add_flag(bd, LV_OBJ_FLAG_HIDDEN);
  lv_obj_center(icon(bd, &img_bird_40, pal::ON_COLOR));
  placeAbs(bd, SCREEN_W + 4, s_bdayBirdY);

  lv_obj_set_style_translate_y(dc, 200, 0); // below the screen until the rise starts
  s_bdayCake = dc;
  s_bdayBird = bd;
  s_bdayTitle = tl;
  s_bdayName = nl;
  s_bdayPhase = 0;
  s_bdayTitleOpa = s_bdaySubOpa = s_bdayNameMix = -1;

  s_resBar = makeBar(root, 0, 0, SCREEN_W, 6, 0, pal::BDAY_BAR, pal::ON_COLOR, &s_resFill);
  lv_obj_add_flag(s_resBar, LV_OBJ_FLAG_IGNORE_LAYOUT);
  placeAbs(s_resBar, 0, SCREEN_H - 6);
  lv_obj_set_width(s_resFill, SCREEN_W);

  s_bdayTimer = lv_timer_create(bday_tick, BDAY_TICK_MS, nullptr);
  bday_tick(s_bdayTimer); // first frame without waiting for the period
}

static void result_build(lv_obj_t *root, const ResultView &v)
{
  bday_stop(); // timer first: it holds pointers into the objects cleaned below
  lv_obj_remove_event_cb(root, on_bday_tap); // only the celebration closes on touch
  lv_obj_clean(root);
  s_resBar = nullptr;
  s_resFill = nullptr;
  s_resFillPct = -1;

  if (v.kind == RES_IN && v.birthday)
  {
    birthday_build(root, v);
    return;
  }

  char nameBuf[64];
  snprintf(nameBuf, sizeof(nameBuf), "%s", v.name);
  char subBuf[64] = "";
  bool person = false;
  bool isIO = false;
  int nameMt = 16, noteMt = 8;
  const lv_font_t *const nameFonts[] = {&lv_font_b600_36, &lv_font_b600_30, &lv_font_b600_26};
  int nameFrom = 0;

  ResSpec r = {pal::ERROR_BG, pal::ERROR_BAR, pal::ON_COLOR, pal::ERROR_ICON_BG, pal::ON_COLOR, pal::ERROR_SUB_TEXT,
               &img_close_38, 62, 62, &lv_font_sc700_54, T_RESULT_UNKNOWN, T_RESULT_UNKNOWN_HEAD, T_RESULT_UNKNOWN_NOTE};
  switch (v.kind)
  {
  case RES_IN:
    r = {pal::IN_BG, pal::IN_BAR, pal::ON_COLOR, pal::IN_ICON_BG, pal::ON_COLOR, pal::IN_SUB_TEXT, &img_check_44, 78, 84,
         &lv_font_sc700_88, T_RESULT_IN, nullptr, nullptr};
    isIO = true;
    person = true;
    if (v.time[0]) snprintf(subBuf, sizeof(subBuf), T_RESULT_IN_SUB_FMT, v.time);
    break;
  case RES_OUT:
    r = {pal::OUT_BG, pal::OUT_BAR, pal::OUT_TEXT, pal::OUT_ICON_BG, pal::OUT_TEXT, pal::OUT_SUB_TEXT, &img_logout_40, 78, 84,
         &lv_font_sc700_88, T_RESULT_OUT, nullptr, nullptr};
    isIO = true;
    person = true;
    if (v.time[0]) snprintf(subBuf, sizeof(subBuf), T_RESULT_OUT_SUB_FMT, v.time);
    break;
  case RES_INACTIVE:
    r.icon = &img_user_x_36;
    r.title = T_RESULT_INACTIVE;
    r.head = nullptr;
    r.note = T_RESULT_INACTIVE_NOTE;
    person = true;
    nameMt = 20;
    noteMt = 10;
    nameFrom = 1; // 30 px first
    break;
  case RES_RANDOM:
    r.icon = &img_card_off_36;
    r.titleFont = &lv_font_sc700_40;
    r.title = T_RESULT_RANDOM;
    r.head = T_RESULT_RANDOM_HEAD;
    r.note = T_RESULT_RANDOM_NOTE;
    break;
  case RES_QUEUE_FULL:
    r = {pal::DEVICE_WARN_BG, pal::DEVICE_WARN_BAR, pal::ON_COLOR, pal::DEVICE_WARN_ICON_BG, pal::ON_COLOR, pal::DEVICE_WARN_SUB_TEXT,
         &img_inbox_36, 62, 62, &lv_font_sc700_54, T_RESULT_QUEUE_FULL, T_RESULT_QUEUE_HEAD, T_RESULT_QUEUE_FULL_NOTE};
    break;
  case RES_QUEUE_ERROR:
    r = {pal::DEVICE_WARN_BG, pal::DEVICE_WARN_BAR, pal::ON_COLOR, pal::DEVICE_WARN_ICON_BG, pal::ON_COLOR, pal::DEVICE_WARN_SUB_TEXT,
         &img_warning_36, 62, 62, &lv_font_sc700_54, T_RESULT_QUEUE_ERROR, T_RESULT_QUEUE_HEAD, T_RESULT_QUEUE_ERROR_NOTE};
    break;
  case RES_UNPAIRED:
    r = {pal::DEVICE_WARN_BG, pal::DEVICE_WARN_BAR, pal::ON_COLOR, pal::DEVICE_WARN_ICON_BG, pal::ON_COLOR, pal::DEVICE_WARN_SUB_TEXT,
         &img_unlink_36, 62, 62, &lv_font_sc700_54, T_RESULT_UNPAIRED, T_RESULT_UNPAIRED_HEAD, T_RESULT_UNPAIRED_NOTE};
    break;
  case RES_NO_TIME:
  case RES_NO_TIME_WIFI:
    r = {pal::DEVICE_WARN_BG, pal::DEVICE_WARN_BAR, pal::ON_COLOR, pal::DEVICE_WARN_ICON_BG, pal::ON_COLOR, pal::DEVICE_WARN_SUB_TEXT,
         &img_warning_36, 62, 62, &lv_font_sc700_40, T_RESULT_NO_TIME,
         v.kind == RES_NO_TIME_WIFI ? T_RESULT_NO_TIME_WIFI_HEAD : T_RESULT_NO_TIME_HEAD,
         v.kind == RES_NO_TIME_WIFI ? T_RESULT_NO_TIME_WIFI_NOTE : T_RESULT_NO_TIME_NOTE};
    break;
  case RES_NO_ROSTER:
    r = {pal::DEVICE_WARN_BG, pal::DEVICE_WARN_BAR, pal::ON_COLOR, pal::DEVICE_WARN_ICON_BG, pal::ON_COLOR, pal::DEVICE_WARN_SUB_TEXT,
         &img_warning_36, 62, 62, &lv_font_sc700_40, T_RESULT_NO_ROSTER, T_RESULT_NO_ROSTER_HEAD, T_RESULT_NO_ROSTER_NOTE};
    break;
  default: break; // RES_UNKNOWN keeps the defaults; ENROLLED / CONFLICT never get here
  }

  const int innerW = SCREEN_W - 52;
  setColor(root, r.bg);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  flex(root, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_hor(root, 26, 0);
  lv_obj_set_style_pad_row(root, 0, 0);

  // Header: title left, round icon right. A title that does not fit drops to the 40 px font.
  const lv_font_t *tf = r.titleFont;
  int titleSpace = innerW - r.discD - 12;
  if (tf == &lv_font_sc700_54 && textWidth(r.title, tf) + 6 > titleSpace) tf = &lv_font_sc700_40;
  // The header is never shorter than the title's line box (Ş cedilla / İ dot would be clipped); the
  // extra height is taken from the top padding and a negative bottom margin so the layout stays put.
  int hdrH = r.hdrH > tf->line_height ? r.hdrH : tf->line_height;
  int extra = hdrH - r.hdrH;
  lv_obj_set_style_pad_top(root, (isIO ? 22 : 24) - extra / 2, 0);
  lv_obj_t *hdr = plain(root);
  lv_obj_set_size(hdr, innerW, hdrH);
  lv_obj_set_style_margin_bottom(hdr, -(extra - extra / 2), 0);
  lv_obj_add_flag(hdr, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  flex(hdr, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *tl = label(hdr, tf, r.ink, r.title);
  lv_obj_set_style_text_letter_space(tl, 1, 0);
  lv_obj_t *dc = disc(hdr, r.discD, r.disc);
  lv_obj_center(icon(dc, r.icon, r.ink));

  if (person)
  {
    const lv_font_t *nf = fitFont(nameBuf, innerW, nameFonts + nameFrom, 3 - nameFrom);
    lv_obj_t *nl = lineLabel(root, nf, r.ink, innerW, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(nl, nameBuf);
    lv_obj_set_style_margin_top(nl, nameMt, 0);
  }
  if (r.head)
  {
    lv_obj_t *hl = wrapLabel(root, &lv_font_b600_24, r.ink, innerW, r.head);
    lv_obj_set_style_margin_top(hl, 22, 0);
  }
  if (r.note)
  {
    lv_obj_t *nl = wrapLabel(root, &lv_font_b500_18, r.sub, innerW, r.note);
    lv_obj_set_style_margin_top(nl, noteMt, 0);
  }
  if (subBuf[0])
  {
    // Entry / exit: the greeting under the name. Saved: the time under the note.
    lv_obj_t *sl = wrapLabel(root, isIO ? &lv_font_b500_21 : &lv_font_b400_16, r.sub, innerW, subBuf);
    lv_obj_set_style_margin_top(sl, isIO ? 8 : 12, 0);
  }

  s_resBar = makeBar(root, 0, SCREEN_H - 6, SCREEN_W, 6, 0, r.bar, r.fill, &s_resFill);
  lv_obj_add_flag(s_resBar, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_width(s_resFill, SCREEN_W);
}

static void build_result(lv_obj_t *root) { result_build(root, s_resView); }

static void destroyed_result()
{
  bday_stop();
  s_resBar = nullptr;
  s_resFill = nullptr;
}

// ---- identify -----------------------------------------------------------------------------

static void on_identify_tap(lv_event_t *) { ui_identify(false); }

static void build_identify(lv_obj_t *root)
{
  lv_obj_set_style_bg_color(root, lv_color_hex(pal::ACCENT), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  flex(root, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(root, 26, 0);
  lv_obj_set_style_pad_ver(root, 20, 0);
  lv_obj_set_style_pad_row(root, 12, 0);
  lv_obj_t *dc = disc(root, 70, pal::ON_ACCENT);
  lv_obj_center(icon(dc, &img_speaker_38, pal::ACCENT));
  lv_obj_t *t = label(root, &lv_font_sc700_54, pal::ON_ACCENT, T_IDENTIFY);
  lv_obj_set_style_text_letter_space(t, 1, 0);
  s_idName = lineLabel(root, &lv_font_b600_20, pal::ON_ACCENT, SCREEN_W - 52, LV_TEXT_ALIGN_CENTER);
  lv_label_set_text(s_idName, s_devName);
  wrapLabel(root, &lv_font_b400_15, pal::BUTTON_BG, SCREEN_W - 52, T_IDENTIFY_SUB);
  lv_obj_set_style_text_align(lv_obj_get_child(root, -1), LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_add_event_cb(root, on_identify_tap, LV_EVENT_CLICKED, NULL);
}

static void destroyed_identify() { s_idName = nullptr; }

// ---- info screens --------------------------------------------------------------------------

static void info_fill(lv_obj_t *root)
{
  lv_obj_clean(root);
  s_maintPctLabel = nullptr;
  s_maintFill = nullptr;
  s_maintSecsLabel = nullptr;
  lv_obj_set_style_bg_color(root, lv_color_hex(pal::GROUND), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  flex(root, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_hor(root, 26, 0);
  lv_obj_set_style_pad_row(root, 0, 0);
  const int innerW = SCREEN_W - 52;

  if (s_infoKind == INFO_MAINT)
  {
    lv_obj_set_style_pad_top(root, 24, 0);
    lv_obj_set_style_pad_bottom(root, 20, 0);
    lv_obj_t *hdr = plain(root);
    lv_obj_set_size(hdr, innerW, LV_SIZE_CONTENT);
    flex(hdr, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START);
    lv_obj_t *left = plain(hdr);
    lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    flex(left, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(left, 6, 0);
    label(left, &lv_font_sc700_46, pal::TEXT, T_MAINT_TITLE);
    label(left, &lv_font_b600_20, pal::TEXT, T_MAINT_SUB);
    s_maintPctLabel = label(hdr, &lv_font_sc700_64, pal::ACCENT, "");
    lv_obj_t *note = wrapLabel(root, &lv_font_b400_16, pal::TEXT_MUTED, innerW, T_MAINT_NOTE);
    lv_obj_set_style_margin_top(note, 14, 0);
    lv_obj_t *spacer = plain(root);
    lv_obj_set_size(spacer, 1, 1);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_t *bar = makeBar(root, 0, 0, innerW, 14, 7, pal::BUTTON_BG, pal::PRIMARY_BUTTON_BG, &s_maintFill);
    (void)bar;
    lv_obj_t *foot = plain(root);
    lv_obj_set_size(foot, innerW, LV_SIZE_CONTENT);
    lv_obj_set_style_margin_top(foot, 12, 0);
    flex(foot, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER);
    s_maintSecsLabel = label(foot, &lv_font_b600_16, pal::TEXT, "");
    lv_obj_t *nc = plain(foot);
    lv_obj_set_size(nc, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    flex(nc, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(nc, 8, 0);
    icon(nc, &img_display_off_20, pal::TEXT_MUTED);
    label(nc, &lv_font_b400_16, pal::TEXT_MUTED, T_MAINT_NO_CARD);
  }
  else
  {
    lv_obj_set_style_pad_top(root, 24, 0);
    lv_obj_set_style_pad_bottom(root, 18, 0);
    lv_obj_t *hdr = plain(root);
    lv_obj_set_size(hdr, innerW, 56);
    flex(hdr, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(hdr, 14, 0);
    lv_obj_t *dc = disc(hdr, 56, pal::UPDATE_ICON_BG);
    lv_obj_center(icon(dc, &img_refresh_30, pal::OUT_BG));
    lv_obj_t *ut = lineLabel(hdr, &lv_font_sc700_46, pal::OUT_BG, innerW - 70, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(ut, T_UPDATE_TITLE);
    char b[96];
    snprintf(b, sizeof(b), T_UPDATE_VERSION_FMT, s_updVersion);
    lv_obj_t *ver = wrapLabel(root, &lv_font_b600_20, pal::TEXT, innerW, b);
    lv_obj_set_style_margin_top(ver, 18, 0);
    lv_obj_t *note = wrapLabel(root, &lv_font_b400_16, pal::TEXT_MUTED, innerW, T_UPDATE_NOTE);
    lv_obj_set_style_margin_top(note, 6, 0);
    lv_obj_t *spacer = plain(root);
    lv_obj_set_size(spacer, 1, 1);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_t *card = box(root, 0, 0, innerW, 44, pal::SURFACE, 8);
    flex(card, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(card, 14, 0);
    lv_obj_set_style_pad_column(card, 10, 0);
    icon(card, &img_card_20, pal::ACCENT);
    label(card, &lv_font_b600_15, pal::ACCENT, T_UPDATE_CARDS_OK);
  }
}

static void maint_update()
{
  if (s_infoKind != INFO_MAINT || !s_maintPctLabel) return;
  char b[24];
  snprintf(b, sizeof(b), "%s%d", T_MAINT_PERCENT, s_maintPct);
  lv_label_set_text(s_maintPctLabel, b);
  snprintf(b, sizeof(b), T_MAINT_LEFT_FMT, s_maintSecs);
  lv_label_set_text(s_maintSecsLabel, b);
  setBarFill(s_maintFill, SCREEN_W - 52, s_maintPct);
}

static void build_info(lv_obj_t *root)
{
  // "Update required" must not block the admin long press on the standby screen below it.
  if (s_infoKind == INFO_UPDATE) lv_obj_add_flag(root, LV_OBJ_FLAG_EVENT_BUBBLE);
  info_fill(root);
  maint_update();
}

static void destroyed_info()
{
  s_maintPctLabel = nullptr;
  s_maintFill = nullptr;
  s_maintSecsLabel = nullptr;
}

static void info_show(InfoKind kind)
{
  if (screens_is_open(SCR_INFO))
  {
    if (s_infoKind != kind)
    {
      s_infoKind = kind;
      info_fill(screens_root(SCR_INFO));
    }
    return;
  }
  s_infoKind = kind;
  screens_open(SCR_INFO);
}

static void info_hide(InfoKind kind)
{
  if (s_infoKind != kind) return;
  s_infoKind = INFO_NONE;
  screens_close(SCR_INFO);
}

void ui_show_maintenance(int pct, int secsLeft)
{
  s_maintPct = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
  s_maintSecs = secsLeft < 0 ? 0 : secsLeft;
  info_show(INFO_MAINT);
  maint_update();
}

void ui_hide_maintenance() { info_hide(INFO_MAINT); }

void ui_show_update_required(const char *fwVersion)
{
  char v[24];
  snprintf(v, sizeof(v), "%s", fwVersion ? fwVersion : "");
  bool changed = strcmp(v, s_updVersion) != 0;
  snprintf(s_updVersion, sizeof(s_updVersion), "%s", v);
  bool wasOpen = s_infoKind == INFO_UPDATE && screens_is_open(SCR_INFO);
  info_show(INFO_UPDATE);
  if (wasOpen && changed) info_fill(screens_root(SCR_INFO));
}

void ui_hide_update_required() { info_hide(INFO_UPDATE); }

// ---- build ------------------------------------------------------------------------------------

void ui_set_enroll_cancel_cb(void (*cb)()) { s_cancelCb = cb; }

static lv_obj_t *wifiGroup(lv_obj_t *parent)
{
  lv_obj_t *g = plain(parent);
  lv_obj_set_size(g, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  flex(g, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g, 5, 0);
  lv_obj_t *ic = plain(g);
  lv_obj_set_size(ic, 19, 17);
  static const lv_image_dsc_t *const arcs[3] = {&img_wifi_arc1_17, &img_wifi_arc2_17, &img_wifi_arc3_17};
  for (int i = 0; i < 3; i++) s_wifiArc[i] = icon(ic, arcs[i], pal::OUTLINE);
  s_wifiDot = icon(ic, &img_wifi_dot_17, pal::OUTLINE);
  s_wifiX = icon(ic, &img_close_12, pal::ERROR_TEXT);
  lv_obj_set_pos(s_wifiX, 7, 5);
  s_wifiText = label(g, &lv_font_b400_13, pal::TEXT_MUTED, T_WIFI_NONE);
  return g;
}

static lv_obj_t *serverGroup(lv_obj_t *parent)
{
  lv_obj_t *g = plain(parent);
  lv_obj_set_size(g, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  flex(g, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g, 5, 0);
  lv_obj_t *ic = plain(g);
  lv_obj_set_size(ic, 16, 16);
  lv_obj_add_flag(ic, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  icon(ic, &img_server_16, pal::ICON_LIGHT);
  s_srvDot = box(ic, 9, 9, 10, 10, pal::ERROR_ICON_BG, 5);
  lv_obj_set_style_border_width(s_srvDot, 2, 0);
  lv_obj_set_style_border_color(s_srvDot, lv_color_hex(pal::ON_ACCENT), 0);
  s_srvText = label(g, &lv_font_b400_13, pal::ERROR_TEXT, T_SERVER_DOWN);
  return g;
}

void ui_build()
{
  lv_obj_t *scr = lv_screen_active();
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr, lv_color_hex(pal::GROUND), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  // QR card: white, with an empty 162 px container the QR renderer fills.
  s_qrBox = box(scr, 16, 16, 180, 180, pal::ON_COLOR, 10);
  lv_obj_set_style_clip_corner(s_qrBox, true, 0);
  s_qrArea = plain(s_qrBox);
  lv_obj_set_pos(s_qrArea, 9, 9);
  lv_obj_set_size(s_qrArea, 162, 162);
  // Offline cover (drawn above whatever is in the QR area).
  s_qrOverlay = box(s_qrBox, 0, 0, 180, 180, pal::GROUND, 0);
  lv_obj_set_style_bg_opa(s_qrOverlay, (lv_opa_t)89, 0); // 35 %
  lv_obj_t *oc = box(s_qrOverlay, 0, 0, 146, LV_SIZE_CONTENT, pal::GROUND, 8);
  lv_obj_set_height(oc, LV_SIZE_CONTENT);
  flex(oc, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(oc, 10, 0);
  lv_obj_set_style_pad_row(oc, 4, 0);
  lv_obj_center(oc);
  s_qrOverlayIcon = icon(oc, &img_wifi_off_26, pal::ERROR_TEXT);
  s_qrOverlayTitle = label(oc, &lv_font_b700_15, pal::TEXT, T_QR_OVERLAY_NO_SERVER);
  lv_label_set_long_mode(s_qrOverlayTitle, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(s_qrOverlayTitle, 126);
  lv_obj_set_style_text_align(s_qrOverlayTitle, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *os = label(oc, &lv_font_b400_12, pal::TEXT_MUTED, T_QR_OVERLAY_SUB);
  lv_obj_set_width(os, 126);
  lv_label_set_long_mode(os, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_align(os, LV_TEXT_ALIGN_CENTER, 0);
  show(s_qrOverlay, false);

  s_qrCaption = label(scr, &lv_font_b500_13, pal::TEXT_MUTED, T_QR_CAPTION_ON);
  lv_label_set_long_mode(s_qrCaption, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(s_qrCaption, 180, lv_font_b500_13.line_height);
  lv_obj_set_style_text_align(s_qrCaption, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_qrCaption, 16, 16 + 180 + 6);
  snprintf(c_qrCaption, sizeof(c_qrCaption), "%s", T_QR_CAPTION_ON);
  snprintf(c_qrTitle, sizeof(c_qrTitle), "%s", T_QR_OVERLAY_NO_SERVER);

  // Clock block (positions are set by layoutIdle).
  s_clock = label(scr, &lv_font_sc600_92, pal::TEXT, T_CLOCK_UNSET);
  lv_obj_set_style_text_letter_space(s_clock, -1, 0);
  s_date = label(scr, &lv_font_b500_20, pal::TEXT_SECONDARY, T_DATE_UNSET);
  s_noticeDisc = disc(scr, 36, pal::BUTTON_BG);
  s_noticeIcon = icon(s_noticeDisc, &img_card_tap_20, pal::ACCENT);
  lv_obj_center(s_noticeIcon);
  s_notice = lineLabel(scr, &lv_font_b600_23, pal::TEXT, 200, LV_TEXT_ALIGN_LEFT);
  s_sub = lineLabel(scr, &lv_font_b400_15, pal::TEXT_MUTED, 200, LV_TEXT_ALIGN_LEFT);
  setText(s_notice, c_notice, sizeof(c_notice), T_NOTICE_IDLE);
  layoutIdle();

  // Bottom bar.
  lv_obj_t *bar = box(scr, 0, SCREEN_H - 30, SCREEN_W, 30, pal::ON_ACCENT, 0);
  s_name = lineLabel(bar, &lv_font_b600_13, pal::ICON_LIGHT, 200, LV_TEXT_ALIGN_LEFT);
  lv_obj_align(s_name, LV_ALIGN_LEFT_MID, 16, 0);
  lv_obj_t *right = plain(bar);
  lv_obj_set_size(right, LV_SIZE_CONTENT, 30);
  flex(right, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(right, 14, 0);
  lv_obj_align(right, LV_ALIGN_RIGHT_MID, -16, 0);
  s_update = label(right, &lv_font_b600_13, pal::OUT_BG, T_UPDATE_AVAILABLE);
  show(s_update, false);
  s_pending = label(right, &lv_font_b600_13, pal::OUT_BG, "");
  show(s_pending, false);
  wifiGroup(right);
  serverGroup(right);

  // Long-press card (hidden until ui_set_hold_progress).
  s_hold = box(scr, 0, 0, SCREEN_W, SCREEN_H, pal::ON_ACCENT, 0);
  lv_obj_set_style_bg_opa(s_hold, LV_OPA_60, 0);
  lv_obj_t *hc = box(s_hold, 0, 0, 230, LV_SIZE_CONTENT, pal::SURFACE, 12);
  lv_obj_set_height(hc, LV_SIZE_CONTENT);
  lv_obj_set_style_border_width(hc, 2, 0);
  lv_obj_set_style_border_color(hc, lv_color_hex(pal::DIVIDER), 0);
  flex(hc, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(hc, 16, 0);
  lv_obj_set_style_pad_row(hc, 10, 0);
  lv_obj_center(hc);
  lv_obj_t *ringBox = plain(hc);
  lv_obj_set_size(ringBox, 72, 72);
  s_holdArc = lv_arc_create(ringBox);
  lv_obj_set_size(s_holdArc, 67, 67);
  lv_obj_center(s_holdArc);
  lv_obj_remove_flag(s_holdArc, LV_OBJ_FLAG_CLICKABLE);
  lv_arc_set_rotation(s_holdArc, 270);
  lv_arc_set_bg_angles(s_holdArc, 0, 360);
  lv_arc_set_range(s_holdArc, 0, 100);
  lv_arc_set_value(s_holdArc, 0);
  lv_obj_set_style_bg_opa(s_holdArc, LV_OPA_TRANSP, 0);
  lv_obj_set_style_arc_width(s_holdArc, 7, LV_PART_MAIN);
  lv_obj_set_style_arc_color(s_holdArc, lv_color_hex(pal::DIVIDER), LV_PART_MAIN);
  lv_obj_set_style_arc_width(s_holdArc, 7, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(s_holdArc, lv_color_hex(pal::ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(s_holdArc, true, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(s_holdArc, false, LV_PART_MAIN);
  lv_obj_set_style_opa(s_holdArc, LV_OPA_TRANSP, LV_PART_KNOB);
  lv_obj_set_style_pad_all(s_holdArc, 0, LV_PART_KNOB);
  label(hc, &lv_font_b600_17, pal::TEXT, T_HOLD_TITLE);
  label(hc, &lv_font_b400_14, pal::TEXT_MUTED, T_HOLD_SUB);
  show(s_hold, false);

  screens_register(SCR_INFO, {build_info, destroyed_info});
  screens_register(SCR_ENROLL, {build_enroll, destroyed_enroll});
  screens_register(SCR_RESULT, {build_result, destroyed_result});
  screens_register(SCR_IDENTIFY, {build_identify, destroyed_identify});
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  ui_text_check();
#endif
}

lv_obj_t *ui_qr_area() { return s_qrArea; }

// ---- idle screen updates -------------------------------------------------------------------

static void applyWifi(int level)
{
  static const char *names[] = {T_WIFI_NONE, T_WIFI_WEAK, T_WIFI_MEDIUM, T_WIFI_STRONG};
  bool down = level == 0;
  uint32_t lit = level == 1 ? pal::OUT_BG : pal::ICON_LIGHT;
  for (int i = 0; i < 3; i++)
    lv_obj_set_style_image_recolor(s_wifiArc[i], lv_color_hex(level > i ? lit : pal::OUTLINE), 0);
  lv_obj_set_style_image_recolor(s_wifiDot, lv_color_hex(down ? pal::OUTLINE : lit), 0);
  show(s_wifiX, down);
  setText(s_wifiText, c_wifi, sizeof(c_wifi), names[level]);
  lv_obj_set_style_text_color(s_wifiText, lv_color_hex(down ? pal::ERROR_TEXT : (level == 1 ? pal::OUT_BG : pal::TEXT_MUTED)), 0);
}

static void applyQrState(bool wifiDown)
{
  // Unpaired / switched off win over "offline": there is nothing to wait for. Clock waiting only counts while online.
  const char *title = nullptr;
  if (s_qrState == QR_UNPAIRED) title = T_QR_OVERLAY_UNPAIRED;
  else if (s_qrState == QR_DISABLED) title = T_QR_OVERLAY_DISABLED;
  else if (!s_online)
    title = !wifiDown ? T_QR_OVERLAY_NO_SERVER :
            (s_wifiReason == WR_NOT_FOUND ? T_QR_OVERLAY_WIFI_NOT_FOUND :
             (s_wifiReason == WR_AUTH ? T_QR_OVERLAY_WIFI_AUTH : T_QR_OVERLAY_NO_WIFI));
  else if (s_qrState == QR_NO_TIME) title = T_QR_OVERLAY_NO_TIME;
  bool covered = title != nullptr;
  show(s_qrOverlay, covered);
  setText(s_qrCaption, c_qrCaption, sizeof(c_qrCaption), covered ? T_QR_CAPTION_OFF : T_QR_CAPTION_ON);
  if (title) setText(s_qrOverlayTitle, c_qrTitle, sizeof(c_qrTitle), title);
  show(s_qrOverlayIcon, !s_online || s_qrState == QR_OFFLINE); // the wifi-off glyph only fits network problems
}

void ui_set_qr_state(QrState s)
{
  if (s == s_qrState) return;
  s_qrState = s;
  applyQrState(s_lastLevel <= 0);
}

void ui_set_status(int level, bool serverUp, uint32_t pending, WifiReason wifiReason)
{
  if (level < 0) level = 0;
  if (level > 3) level = 3;
  bool changed = false;
  bool reasonChanged = wifiReason != s_wifiReason;
  s_wifiReason = wifiReason;
  if (level != s_lastLevel || (int)serverUp != s_lastServer || reasonChanged)
  {
    if (level != s_lastLevel)
    {
      s_lastLevel = level;
      applyWifi(level);
    }
    if ((int)serverUp != s_lastServer)
    {
      s_lastServer = serverUp;
      setColor(s_srvDot, serverUp ? pal::PRIMARY_BUTTON_BG : pal::ERROR_ICON_BG);
      setText(s_srvText, c_server, sizeof(c_server), serverUp ? T_SERVER_UP : T_SERVER_DOWN);
      lv_obj_set_style_text_color(s_srvText, lv_color_hex(serverUp ? pal::TEXT_MUTED : pal::ERROR_TEXT), 0);
    }
    changed = s_online != serverUp;
    s_online = serverUp;
    applyQrState(level == 0);
    if (changed) layoutIdle();
  }
  char b[32] = "";
  if (pending) snprintf(b, sizeof(b), T_PENDING_FMT, (unsigned)pending);
  if (strcmp(b, c_pending) != 0)
  {
    snprintf(c_pending, sizeof(c_pending), "%s", b);
    lv_label_set_text(s_pending, b);
    show(s_pending, pending != 0);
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
    snprintf(dl, sizeof(dl), T_DATE_FMT, t.tm_mday, months[t.tm_mon % 12], days[t.tm_wday % 7]);
  }
  else
  {
    snprintf(hm, sizeof(hm), "%s", T_CLOCK_UNSET);
    snprintf(dl, sizeof(dl), "%s", T_DATE_UNSET);
  }
  setText(s_clock, c_clock, sizeof(c_clock), hm);
  setText(s_date, c_date, sizeof(c_date), dl);
}

void ui_set_device_name(const char *name)
{
  const char *n = name ? name : "";
  setText(s_name, c_name, sizeof(c_name), n);
  snprintf(s_devName, sizeof(s_devName), "%s", n);
  if (s_idName) lv_label_set_text(s_idName, s_devName);
}

void ui_set_notice(NoticeLevel level, const char *text, const char *sub)
{
  uint32_t fg = pal::TEXT, ic = pal::ACCENT;
  switch (level)
  {
  case NOTICE_WARN: fg = ic = pal::OUT_BG; break;
  case NOTICE_ERROR: fg = ic = pal::ERROR_TEXT; break;
  default: break;
  }
  bool levelChanged = level != s_noticeLevel || sub != s_noticeSub;
  s_noticeLevel = level;
  s_noticeSub = sub;
  lv_obj_set_style_text_color(s_notice, lv_color_hex(fg), 0);
  lv_obj_set_style_image_recolor(s_noticeIcon, lv_color_hex(ic), 0);
  bool textChanged = strncmp(c_notice, text, sizeof(c_notice)) != 0;
  setText(s_notice, c_notice, sizeof(c_notice), text);
  if (levelChanged || textChanged) layoutIdle();
}

void ui_set_update_available(bool on) { show(s_update, on); }

void ui_set_hold_progress(int pct) { applyHoldProgress(pct); }

// ---- result overlay --------------------------------------------------------------------------

static void armResultTimer(uint32_t ms)
{
  s_resStart = millis();
  s_resDur = ms ? ms : 1;
  s_resUntil = s_resStart + ms;
  if (!s_resUntil) s_resUntil = 1;
  s_resFillPct = -1;
}

void ui_show_result(const ResultView &v, uint32_t ms)
{
  s_resView = v;
  if (v.kind == RES_IN && v.birthday && ms < BDAY_TOTAL_MS) ms = BDAY_TOTAL_MS; // celebration stays up
  armResultTimer(ms);
  if (v.kind == RES_ENROLLED || v.kind == RES_CONFLICT)
  {
    // Shown on the enrolment screen (own design), not on the generic result screen.
    s_enrMode = v.kind == RES_ENROLLED ? ENR_DONE : ENR_CONFLICT;
    s_enrHidePending = false;
    if (screens_is_open(SCR_ENROLL)) enroll_fill(screens_root(SCR_ENROLL));
    else
    {
      s_enrByResult = true;
      screens_open(SCR_ENROLL); // build reads the mode and the stored view
    }
    return;
  }
  if (screens_is_open(SCR_RESULT)) result_build(screens_root(SCR_RESULT), s_resView);
  else screens_open(SCR_RESULT); // build applies the stored view
}

bool ui_result_active() { return s_resUntil != 0 && (screens_is_open(SCR_RESULT) || s_enrMode != ENR_WAIT); }

// ---- enrolment ---------------------------------------------------------------------------

void ui_enroll_show(const char *staffName, int secsLeft)
{
  if (secsLeft < 0) secsLeft = 0;
  bool nameChanged = strncmp(s_enrNameStr, staffName, sizeof(s_enrNameStr)) != 0;
  if (nameChanged) snprintf(s_enrNameStr, sizeof(s_enrNameStr), "%s", staffName);
  bool secsChanged = secsLeft != s_enrSecsVal;
  s_enrSecsVal = secsLeft;
  s_enrByResult = false; // the session owns the panel now
  if (!screens_is_open(SCR_ENROLL))
  {
    s_enrMode = ENR_WAIT;
    screens_open(SCR_ENROLL); // build reads the stored name and seconds
    return;
  }
  if (s_enrMode == ENR_DONE) return;
  if (nameChanged && s_enrName) lv_label_set_text(s_enrName, s_enrNameStr);
  if (secsChanged)
  {
    if (s_enrSecs)
    {
      char b[24];
      snprintf(b, sizeof(b), T_ENROLL_SECS_FMT, s_enrSecsVal);
      lv_label_set_text(s_enrSecs, b);
    }
    setBarFill(s_enrFill, SCREEN_W, s_enrSecsVal * 100 / ENROLL_WINDOW_S);
  }
}

static void enroll_close()
{
  screens_close(SCR_ENROLL);
  s_enrSecsVal = ENROLL_WINDOW_S;
  s_enrMode = ENR_WAIT;
  s_enrByResult = false;
  s_enrHidePending = false;
}

void ui_enroll_hide()
{
  if (s_enrMode == ENR_DONE && screens_is_open(SCR_ENROLL) && s_resUntil)
  {
    // The server ends the session right after "enrolled"; keep "Kart atandı" up for its full time.
    s_enrHidePending = true;
    return;
  }
  if (s_enrMode == ENR_CONFLICT) s_resUntil = 0;
  enroll_close();
}

bool ui_enroll_active() { return screens_is_open(SCR_ENROLL); }

// ---- identify / tick -----------------------------------------------------------------------

void ui_identify(bool on)
{
  s_idUntil = on ? millis() + 4000 : 0;
  if (on) screens_open(SCR_IDENTIFY);
  else screens_close(SCR_IDENTIFY);
}

void ui_tick()
{
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  showcase_tick();
#endif
  uint32_t now = millis();

  if (s_enrMode != ENR_WAIT && !screens_is_open(SCR_ENROLL)) // closed from outside
  {
    s_enrMode = ENR_WAIT;
    s_enrByResult = false;
    s_enrHidePending = false;
    s_resUntil = 0;
  }
  if (s_resUntil && s_enrMode == ENR_WAIT && !screens_is_open(SCR_RESULT)) s_resUntil = 0; // closed from outside (dev command)

  if (s_resUntil)
  {
    if ((int32_t)(now - s_resUntil) >= 0)
    {
      s_resUntil = 0;
      if (s_enrMode != ENR_WAIT)
      {
        if (s_enrHidePending || s_enrByResult) enroll_close();
        else
        {
          s_enrMode = ENR_WAIT; // the session is still enrolling: back to the waiting screen
          enroll_fill(screens_root(SCR_ENROLL));
        }
      }
      else screens_close(SCR_RESULT);
    }
    else if (s_enrMode == ENR_WAIT && s_resFill)
    {
      // Bottom bar shrinks over the result time.
      int pct = (int)(100u * (uint32_t)(s_resUntil - now) / s_resDur);
      if (pct != s_resFillPct)
      {
        s_resFillPct = pct;
        setBarFill(s_resFill, SCREEN_W, pct);
      }
    }
  }

  if (s_idUntil && (int32_t)(now - s_idUntil) >= 0) ui_identify(false);
}

// ---- dev demo ---------------------------------------------------------------------------------

void ui_demo(const char *what)
{
  if (!what) return;
  ui_hide_maintenance();
  ui_hide_update_required();
  ui_set_hold_progress(0);
  if (strcmp(what, "wifiyok") == 0) ui_set_status(0, false, 3);
  else if (strcmp(what, "zayif") == 0) ui_set_status(1, true, 0);
  else if (strcmp(what, "sunucuyok") == 0) ui_set_status(2, false, 3);
  else if (strcmp(what, "guncellemevar") == 0)
  {
    ui_set_status(3, true, 0);
    ui_set_update_available(true);
  }
  else if (strcmp(what, "uzunbas") == 0) ui_set_hold_progress(60);
  else if (strcmp(what, "bakim") == 0) ui_show_maintenance(70, 3);
  else if (strcmp(what, "guncellemegerekli") == 0) ui_show_update_required("0.2.0");
  else if (strcmp(what, "dogumgunu") == 0)
  {
    ResultView v = {};
    v.kind = RES_IN;
    snprintf(v.name, sizeof(v.name), "%s", "Ayşe Yılmaz");
    snprintf(v.time, sizeof(v.time), "%s", "09:00");
    v.birthday = true;
    ui_show_result(v, BDAY_TOTAL_MS);
  }
  else if (strcmp(what, "listebekleniyor") == 0)
  {
    ResultView v = {};
    v.kind = RES_NO_ROSTER;
    ui_show_result(v, 6000);
  }
  else if (strcmp(what, "kayiteski") == 0)
  {
    char buf[48];
    snprintf(buf, sizeof(buf), T_NOTICE_QUEUE_OLD_FMT, 3u);
    ui_set_notice(NOTICE_WARN, buf);
  }
  else if (strcmp(what, "normal") == 0)
  {
    ui_set_status(3, true, 0);
    ui_set_update_available(false);
  }
}
