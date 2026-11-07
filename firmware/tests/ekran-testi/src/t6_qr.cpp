// T6: QR code (LV_USE_QRCODE) with the contract section 3 content, three sizes and the 20 s window refresh.
// Also holds qr_box_create(), which T7 reuses.
#include "tests.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

// Byte-mode capacity at error correction level M (what lv_qrcode uses), versions 1..10.
static const int CAP_M[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213};

void qr_content(char *buf, size_t n, uint32_t window)
{
  snprintf(buf, n, "https://personel.example.com/k/K7Q2.%08u.Xb3kP0aZ19qLm2Rt", (unsigned)window);
}

lv_obj_t *qr_box_create(lv_obj_t *parent, int target, const char *data, QrInfo *info)
{
  int len = (int)strlen(data);
  int modules = 0;
  for (int v = 1; v <= 10; v++)
    if (len <= CAP_M[v - 1])
    {
      modules = 17 + 4 * v;
      break;
    }
  if (!modules) return NULL;

  // Largest whole px/module that leaves a quiet zone of 4+ modules on each side; one step more when
  // that only grows the box by up to 4 px (the box then is exactly (modules + 8) * scale).
  int total = modules + 8;
  int scale = target / total;
  if (scale < 1) scale = 1;
  int boxPx = target;
  if (total * (scale + 1) - target <= 4)
  {
    scale++;
    boxPx = total * scale;
  }
  int qrPx = modules * scale;
  int quiet = (boxPx - qrPx) / 2;
  boxPx = qrPx + 2 * quiet;

  lv_obj_t *box = th_box(parent, boxPx, boxPx, 0xFFFFFF, 8);
  lv_obj_t *qr = lv_qrcode_create(box);
  lv_qrcode_set_size(qr, qrPx);
  lv_qrcode_set_dark_color(qr, TC(0x11241C));
  lv_qrcode_set_light_color(qr, TC(0xFFFFFF));
  lv_qrcode_set_quiet_zone(qr, false); // lv_qrcode's own margin is smaller than 4 modules; the box provides it
  lv_obj_set_pos(qr, quiet, quiet);
  uint32_t t0 = micros();
  lv_qrcode_update(qr, data, (uint32_t)len);
  uint32_t dt = micros() - t0;

  if (info)
  {
    info->boxPx = boxPx;
    info->modules = modules;
    info->scale = scale;
    info->quiet = (float)quiet / scale;
    info->uretUs = dt;
  }
  return box;
}

static const int SIZES[3] = {145, 162, 180};

static lv_obj_t *s_scr, *s_box, *s_info, *s_autoLbl, *s_winLbl, *s_lastLbl;
static lv_obj_t *s_sizeBtn[3];
static lv_timer_t *s_initTimer, *s_autoTimer;
static int s_target = 162;
static uint32_t s_window = 89699999;
static QrInfo s_in;
static bool s_logRefresh; // next drawn frame also prints the "qr yenile" line
static char s_text[160];

static void on_drawn(uint32_t, uint32_t renderUs, void *)
{
  Serial.printf("qr: %d px, %d modul, %d px/modul, uret %.1f ms, cizim %.1f ms\n", s_in.boxPx, s_in.modules,
                s_in.scale, s_in.uretUs / 1000.0f, renderUs / 1000.0f);
  if (s_logRefresh)
  {
    s_logRefresh = false;
    Serial.printf("qr yenile: window=%u uret %.1f ms cizim %.1f ms\n", (unsigned)s_window, s_in.uretUs / 1000.0f,
                  renderUs / 1000.0f);
  }
  if (s_info)
  {
    snprintf(s_text, sizeof(s_text), "kutu %d px, %d modül\n%d px/modül, sessiz kenar %.1f\nüret %.1f ms, çizim %.1f ms\nwindow %u",
             s_in.boxPx, s_in.modules, s_in.scale, s_in.quiet, s_in.uretUs / 1000.0f, renderUs / 1000.0f,
             (unsigned)s_window);
    lv_label_set_text(s_info, s_text);
  }
}

static void paint_size_buttons()
{
  for (int i = 0; i < 3; i++) lv_obj_set_style_bg_color(s_sizeBtn[i], TC(SIZES[i] == s_target ? 0x1E7A47 : 0x2A4A3B), 0);
}

// Rebuilds the QR for s_target / s_window and measures generation and drawing.
static void regen()
{
  if (!s_scr) return;
  if (s_box)
  {
    lv_obj_delete(s_box);
    s_box = NULL;
  }
  char url[96];
  qr_content(url, sizeof(url), s_window);
  s_box = qr_box_create(s_scr, s_target, url, &s_in);
  if (!s_box) return;
  lv_obj_set_pos(s_box, 116 - s_in.boxPx / 2, 150 - s_in.boxPx / 2);
  paint_size_buttons();
  if (s_winLbl)
  {
    char w[24];
    snprintf(w, sizeof(w), "window %u", (unsigned)s_window);
    lv_label_set_text(s_winLbl, w);
  }
  tests_arm(on_drawn, NULL);
}

static void on_init_timer(lv_timer_t *)
{
  s_initTimer = NULL; // one-shot: LVGL deletes it after this run
  regen();
}

// window +1, regenerate and redraw; shows the uptime of the refresh and arms the "qr yenile" serial line.
static void do_refresh()
{
  s_window++;
  s_logRefresh = true;
  if (s_lastLbl)
  {
    char t[40];
    snprintf(t, sizeof(t), "son yenileme: uptime %u sn", (unsigned)(millis() / 1000));
    lv_label_set_text(s_lastLbl, t);
  }
  regen();
}

static void on_auto_timer(lv_timer_t *)
{
  do_refresh();
}

static void on_size(lv_event_t *e)
{
  s_target = (int)(intptr_t)lv_event_get_user_data(e);
  regen();
}

static void on_refresh(lv_event_t *)
{
  // Toggle only: the timer fires every 20 s while it exists.
  if (s_autoTimer)
  {
    lv_timer_delete(s_autoTimer);
    s_autoTimer = NULL;
    Serial.println("qr yenile: zamanlayici kapandi");
    lv_label_set_text(s_autoLbl, "20 sn'de bir yenile: kapalı");
  }
  else
  {
    s_autoTimer = lv_timer_create(on_auto_timer, 20000, NULL);
    lv_timer_set_repeat_count(s_autoTimer, -1);
    Serial.println("qr yenile: zamanlayici acildi (20 sn)");
    lv_label_set_text(s_autoLbl, "20 sn'de bir yenile: açık");
  }
}

static void on_delete(lv_event_t *)
{
  tests_disarm();
  if (s_initTimer) lv_timer_delete(s_initTimer);
  if (s_autoTimer) lv_timer_delete(s_autoTimer);
  s_initTimer = s_autoTimer = NULL;
  s_scr = s_box = s_info = s_autoLbl = s_winLbl = s_lastLbl = NULL;
}

lv_obj_t *build_t6_qr()
{
  s_scr = th_screen(0x11241C);
  th_on_delete(s_scr, on_delete);
  s_box = NULL;

  lv_obj_t *title = th_label(s_scr, &lv_font_b600_16, 0xA9B8AE, "QR testi");
  lv_obj_set_pos(title, 16, 14);
  th_next_button(s_scr);
  s_winLbl = th_label(s_scr, &lv_font_b600_16, 0x7FD19C, "window -", 160);
  lv_obj_set_pos(s_winLbl, 120, 14);

  s_info = th_label(s_scr, &lv_font_b500_13, 0xA9B8AE, "...", 232);
  lv_obj_set_pos(s_info, 232, 60);

  s_lastLbl = th_label(s_scr, &lv_font_b500_13, 0xA9B8AE, "son yenileme: -", 232);
  lv_obj_set_pos(s_lastLbl, 232, 128);

  for (int i = 0; i < 3; i++)
  {
    char b[8];
    snprintf(b, sizeof(b), "%d", SIZES[i]);
    s_sizeBtn[i] = th_button(s_scr, 232 + i * 68, 150, 62, 40, b, &lv_font_b600_15, on_size, (void *)(intptr_t)SIZES[i]);
  }
  lv_obj_t *ref = th_button(s_scr, 232, 198, 232, 40, "20 sn'de bir yenile: kapalı", &lv_font_b600_15, on_refresh);
  s_autoLbl = lv_obj_get_child(ref, 0);
  paint_size_buttons();

  // The first generation runs after the screen is up (an armed measurement dies with the previous screen).
  s_initTimer = lv_timer_create(on_init_timer, 200, NULL);
  lv_timer_set_repeat_count(s_initTimer, 1);
  return s_scr;
}
