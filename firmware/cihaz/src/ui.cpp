#include "ui.h"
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
#define C_SAVED 0x41596B // blue-grey: stored, not confirmed
#define C_BAR_OFF 0x2E4A3B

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

static lv_obj_t *s_resPanel;
static lv_obj_t *s_resTitle;
static lv_obj_t *s_resSub1;
static lv_obj_t *s_resSub2;
static uint32_t s_resUntil;

static lv_obj_t *s_enrPanel;
static lv_obj_t *s_enrName;
static lv_obj_t *s_enrSecs;
static void (*s_cancelCb)();
static int s_enrLast = -1;

static lv_obj_t *s_idPanel;
static uint32_t s_idUntil;
static bool s_idShown;

static void on_cancel(lv_event_t *)
{
  if (s_cancelCb) s_cancelCb();
}

void ui_set_enroll_cancel_cb(void (*cb)()) { s_cancelCb = cb; }

void ui_build()
{
  lv_obj_t *scr = lv_screen_active();
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr, lv_color_hex(C_GROUND), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  // Status bar: boxes follow the font's line_height (the dotted I and cedilla stick out of the cap height).
  const lv_font_t *barFont = &lv_font_barlow_sb_16;
  int barH = barFont->line_height + 12;
  lv_obj_t *bar = box(scr, 0, 0, SCREEN_W, barH, C_SURFACE, 0);
  for (int i = 0; i < 3; i++)
  {
    int h = 6 + i * 5;
    s_bars[i] = box(bar, PAD + i * 7, (barH + 16) / 2 - h, 5, h, C_BAR_OFF, 1);
  }
  s_wifiText = label(bar, barFont, C_MUTED, "WiFi yok");
  lv_obj_align(s_wifiText, LV_ALIGN_LEFT_MID, PAD + 28, 0);

  s_dot = box(bar, 190, (barH - 10) / 2, 10, 10, C_ERROR, 5);
  s_serverText = label(bar, barFont, C_MUTED, "Sunucu yok");
  lv_obj_align(s_serverText, LV_ALIGN_LEFT_MID, 206, 0);

  s_pending = label(bar, barFont, C_MUTED, "Bekleyen 0");
  lv_obj_align(s_pending, LV_ALIGN_RIGHT_MID, -PAD, 0);

  // Clock.
  s_clock = label(scr, &lv_font_barlowsc_sb_92, C_TEXT, "--:--");
  lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, barH + 6);
  int y = barH + 6 + lv_font_barlowsc_sb_92.line_height + 2;
  s_date = lineLabel(scr, &lv_font_barlow_sb_20, C_MUTED, SCREEN_W - 2 * PAD, LV_TEXT_ALIGN_CENTER);
  lv_obj_set_pos(s_date, PAD, y);
  lv_label_set_text(s_date, "Saat ayarlı değil");
  y += lv_font_barlow_sb_20.line_height + 2;
  s_name = lineLabel(scr, &lv_font_barlow_med_18, C_ACCENT, SCREEN_W - 2 * PAD, LV_TEXT_ALIGN_CENTER);
  lv_obj_set_pos(s_name, PAD, y);

  // Idle / notice line.
  const lv_font_t *nf = &lv_font_barlow_sb_36;
  int nh = nf->line_height + 14;
  s_noticeBox = box(scr, PAD, SCREEN_H - PAD - nh, SCREEN_W - 2 * PAD, nh, C_SURFACE, 12);
  s_notice = lineLabel(s_noticeBox, nf, C_ACCENT, SCREEN_W - 2 * PAD - 16, LV_TEXT_ALIGN_CENTER);
  lv_obj_align(s_notice, LV_ALIGN_CENTER, 0, 0);
  lv_label_set_text(s_notice, "Kartınızı okutun");

  // Enrolment overlay.
  s_enrPanel = box(scr, 0, 0, SCREEN_W, SCREEN_H, C_GROUND, 0);
  lv_obj_set_flex_flow(s_enrPanel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_enrPanel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(s_enrPanel, PAD, 0);
  lv_obj_set_style_pad_row(s_enrPanel, 2, 0);
  lv_obj_t *t1 = label(s_enrPanel, &lv_font_barlow_sb_24, C_ACCENT, "Kart tanımlama");
  (void)t1;
  s_enrName = lineLabel(s_enrPanel, &lv_font_barlow_sb_36, C_TEXT, SCREEN_W - 2 * PAD, LV_TEXT_ALIGN_CENTER);
  s_enrSecs = label(s_enrPanel, &lv_font_barlowsc_sb_92, C_TEXT, "60");
  label(s_enrPanel, &lv_font_barlow_sb_20, C_MUTED, "saniye kaldı · kartı okuyucuya yaklaştırın");
  lv_obj_t *btn = lv_button_create(s_enrPanel);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, 200, lv_font_barlow_sb_24.line_height + 18);
  lv_obj_set_style_bg_color(btn, lv_color_hex(C_ERROR), 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_70, LV_STATE_PRESSED);
  lv_obj_set_style_radius(btn, 12, 0);
  lv_obj_t *bl = label(btn, &lv_font_barlow_sb_24, C_TEXT, "İptal");
  lv_obj_center(bl);
  lv_obj_add_event_cb(btn, on_cancel, LV_EVENT_CLICKED, NULL);
  lv_obj_add_flag(s_enrPanel, LV_OBJ_FLAG_HIDDEN);

  // Result overlay.
  s_resPanel = box(scr, 0, 0, SCREEN_W, SCREEN_H, C_IN, 0);
  lv_obj_set_flex_flow(s_resPanel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_resPanel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(s_resPanel, PAD, 0);
  lv_obj_set_style_pad_row(s_resPanel, 4, 0);
  s_resTitle = label(s_resPanel, &lv_font_barlowsc_b_88, C_TEXT, "");
  lv_label_set_long_mode(s_resTitle, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(s_resTitle, SCREEN_W - 2 * PAD);
  lv_obj_set_style_text_align(s_resTitle, LV_TEXT_ALIGN_CENTER, 0);
  s_resSub1 = label(s_resPanel, &lv_font_barlow_sb_36, C_TEXT, "");
  lv_label_set_long_mode(s_resSub1, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(s_resSub1, SCREEN_W - 2 * PAD);
  lv_obj_set_style_text_align(s_resSub1, LV_TEXT_ALIGN_CENTER, 0);
  s_resSub2 = label(s_resPanel, &lv_font_barlow_sb_36, C_TEXT, "");
  lv_obj_set_width(s_resSub2, SCREEN_W - 2 * PAD);
  lv_obj_set_style_text_align(s_resSub2, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_add_flag(s_resPanel, LV_OBJ_FLAG_HIDDEN);

  // Identify overlay (blinks).
  s_idPanel = box(scr, 0, 0, SCREEN_W, SCREEN_H, C_TEXT, 0);
  lv_obj_t *il = label(s_idPanel, &lv_font_barlowsc_b_54, C_GROUND, "BEN BURADAYIM");
  lv_obj_center(il);
  lv_obj_add_flag(s_idPanel, LV_OBJ_FLAG_HIDDEN);
}

// ---- idle screen updates -------------------------------------------------------------

void ui_set_status(int level, bool serverUp, uint32_t pending)
{
  if (level != s_lastLevel)
  {
    s_lastLevel = level;
    static const char *names[] = {"WiFi yok", "Zayıf", "Orta", "Güçlü"};
    static const uint32_t colors[] = {C_MUTED, C_OUT, C_TEXT, C_ACCENT};
    setText(s_wifiText, c_wifi, sizeof(c_wifi), names[level]);
    lv_obj_set_style_text_color(s_wifiText, lv_color_hex(colors[level]), 0);
    for (int i = 0; i < 3; i++) setColor(s_bars[i], i < level ? colors[level] : C_BAR_OFF);
  }
  if ((int)serverUp != s_lastServer)
  {
    s_lastServer = serverUp;
    setColor(s_dot, serverUp ? C_ACCENT : C_ERROR);
    setText(s_serverText, c_server, sizeof(c_server), serverUp ? "Sunucu bağlı" : "Sunucu yok");
    lv_obj_set_style_text_color(s_serverText, lv_color_hex(serverUp ? C_TEXT : C_MUTED), 0);
  }
  char b[24];
  snprintf(b, sizeof(b), "Bekleyen %u", (unsigned)pending);
  if (strcmp(b, c_pending) != 0)
  {
    setText(s_pending, c_pending, sizeof(c_pending), b);
    lv_obj_set_style_text_color(s_pending, lv_color_hex(pending ? C_OUT : C_MUTED), 0);
  }
}

void ui_set_clock(bool known, const struct tm &t)
{
  static const char *days[] = {"Pazar", "Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi"};
  static const char *months[] = {"Ocak", "Şubat", "Mart", "Nisan", "Mayıs", "Haziran",
                                 "Temmuz", "Ağustos", "Eylül", "Ekim", "Kasım", "Aralık"};
  char hm[8], dl[40];
  if (known)
  {
    snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(dl, sizeof(dl), "%d %s %d · %s", t.tm_mday, months[t.tm_mon % 12], t.tm_year + 1900, days[t.tm_wday % 7]);
  }
  else
  {
    snprintf(hm, sizeof(hm), "--:--");
    snprintf(dl, sizeof(dl), "Saat ayarlı değil");
  }
  setText(s_clock, c_clock, sizeof(c_clock), hm);
  setText(s_date, c_date, sizeof(c_date), dl);
}

void ui_set_device_name(const char *name) { setText(s_name, c_name, sizeof(c_name), name ? name : ""); }

void ui_set_notice(NoticeLevel level, const char *text)
{
  uint32_t bg = C_SURFACE, fg = C_ACCENT;
  switch (level)
  {
  case NOTICE_INFO: fg = C_TEXT; break;
  case NOTICE_WARN: bg = C_OUT; fg = C_OUT_TEXT; break;
  case NOTICE_ERROR: bg = C_ERROR; fg = C_TEXT; break;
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

void ui_show_result(const ResultView &v, uint32_t ms)
{
  uint32_t bg = C_ERROR, fg = C_TEXT;
  const char *title = "";
  char sub1[96] = "";
  const char *sub2 = v.time;
  // Title fonts carry only these letters; see fonts/build_fonts.ps1 ($resultWord, $titles).
  switch (v.kind)
  {
  case RES_IN: bg = C_IN; title = "GİRİŞ"; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_OUT: bg = C_OUT; fg = C_OUT_TEXT; title = "ÇIKIŞ"; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_UNKNOWN: title = "TANIMSIZ KART"; break;
  case RES_INACTIVE: title = "PERSONEL PASİF"; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_ENROLLED: bg = C_IN; title = "KART ATANDI"; snprintf(sub1, sizeof(sub1), "%s", v.name); break;
  case RES_CONFLICT:
  {
    title = "TANIMLANAMADI";
    char d[80];
    dative(v.name, d, sizeof(d));
    snprintf(sub1, sizeof(sub1), "Bu kart %s tanımlı", d);
    break;
  }
  case RES_SAVED: bg = C_SAVED; title = "KAYDEDİLDİ"; snprintf(sub1, sizeof(sub1), "Bağlantı gelince gönderilecek"); break;
  case RES_RANDOM: title = "BU KART KULLANILAMAZ"; snprintf(sub1, sizeof(sub1), "Kart her okutmada farklı kimlik veriyor"); break;
  case RES_QUEUE_FULL: title = "KUYRUK DOLU"; snprintf(sub1, sizeof(sub1), "Yöneticiye haber verin"); break;
  case RES_QUEUE_ERROR: title = "KAYIT HATASI"; break;
  case RES_UNPAIRED: title = "EŞLEŞME YOK"; snprintf(sub1, sizeof(sub1), "Cihaz henüz eşleşmedi"); break;
  }

  const lv_font_t *tf = &lv_font_barlowsc_b_88;
  if (v.kind != RES_IN && v.kind != RES_OUT)
  {
    tf = &lv_font_barlowsc_b_54;
    if (textWidth(title, tf) > SCREEN_W - 2 * PAD - 8) tf = &lv_font_barlowsc_b_40;
  }
  setColor(s_resPanel, bg);
  lv_obj_set_style_text_font(s_resTitle, tf, 0);
  lv_obj_set_style_text_color(s_resTitle, lv_color_hex(fg), 0);
  lv_label_set_text(s_resTitle, title);

  // Long names drop to the smaller font before they wrap.
  const lv_font_t *sf = &lv_font_barlow_sb_36;
  if ((v.kind == RES_IN || v.kind == RES_OUT || v.kind == RES_ENROLLED || v.kind == RES_INACTIVE) &&
      textWidth(sub1, sf) > SCREEN_W - 2 * PAD - 8)
    sf = &lv_font_barlow_sb_24;
  if (v.kind == RES_SAVED || v.kind == RES_RANDOM || v.kind == RES_QUEUE_FULL || v.kind == RES_UNPAIRED) sf = &lv_font_barlow_sb_24;
  lv_obj_set_style_text_font(s_resSub1, sf, 0);
  lv_obj_set_style_text_color(s_resSub1, lv_color_hex(fg), 0);
  lv_label_set_text(s_resSub1, sub1);
  if (sub1[0]) lv_obj_remove_flag(s_resSub1, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s_resSub1, LV_OBJ_FLAG_HIDDEN);

  lv_obj_set_style_text_color(s_resSub2, lv_color_hex(fg), 0);
  lv_label_set_text(s_resSub2, sub2);
  if (sub2[0]) lv_obj_remove_flag(s_resSub2, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s_resSub2, LV_OBJ_FLAG_HIDDEN);

  lv_obj_remove_flag(s_resPanel, LV_OBJ_FLAG_HIDDEN);
  s_resUntil = millis() + ms;
  if (!s_resUntil) s_resUntil = 1;
}

bool ui_result_active() { return s_resUntil != 0; }

// ---- enrolment ---------------------------------------------------------------------------

void ui_enroll_show(const char *staffName, int secsLeft)
{
  static char nameCache[56];
  if (strncmp(nameCache, staffName, sizeof(nameCache)) != 0)
  {
    snprintf(nameCache, sizeof(nameCache), "%s", staffName);
    lv_label_set_text(s_enrName, staffName);
  }
  if (secsLeft < 0) secsLeft = 0;
  if (secsLeft != s_enrLast)
  {
    s_enrLast = secsLeft;
    lv_label_set_text_fmt(s_enrSecs, "%d", secsLeft);
  }
  lv_obj_remove_flag(s_enrPanel, LV_OBJ_FLAG_HIDDEN);
}

void ui_enroll_hide()
{
  lv_obj_add_flag(s_enrPanel, LV_OBJ_FLAG_HIDDEN);
  s_enrLast = -1;
}

bool ui_enroll_active() { return !lv_obj_has_flag(s_enrPanel, LV_OBJ_FLAG_HIDDEN); }

// ---- identify / tick -----------------------------------------------------------------------

void ui_identify(bool on)
{
  s_idUntil = on ? millis() + 4000 : 0;
  if (!on && s_idShown)
  {
    lv_obj_add_flag(s_idPanel, LV_OBJ_FLAG_HIDDEN);
    s_idShown = false;
  }
}

void ui_tick()
{
  uint32_t now = millis();
  if (s_resUntil && (int32_t)(now - s_resUntil) >= 0)
  {
    s_resUntil = 0;
    lv_obj_add_flag(s_resPanel, LV_OBJ_FLAG_HIDDEN);
  }
  if (s_idUntil)
  {
    if ((int32_t)(now - s_idUntil) >= 0) ui_identify(false);
    else
    {
      bool show = (now / 350) % 2 == 0;
      if (show != s_idShown)
      {
        s_idShown = show;
        if (show) lv_obj_remove_flag(s_idPanel, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_idPanel, LV_OBJ_FLAG_HIDDEN);
      }
    }
  }
}
