/*******************************************************************************
 * ekran-testi - standalone screen test for JC4827W543 (480x272, NV3041A, GT911).
 * T2: icon paths (A font glyph / B A8 image / C SVG), T3: flash cost + look of
 * all generated fonts, T9: first-draw time per screen. Touch advances the screen.
 *
 * Touches nothing but the display and the touch controller: no NVS, no queue
 * partition, no WiFi, no PN532, no audio. Results go to the serial port (115200).
 ******************************************************************************/
#include <Arduino.h>
#include <lvgl.h>
#include "board.h"
#include "screens.h"
#include "fonts/fonts.h"
#include "palette.h"
#include "tests.h"

// ThorVG (env "tam") draws on the loop task's stack.
SET_LOOP_TASK_STACK_SIZE(32 * 1024)

static lv_obj_t *s_tag; // "1/9 Ad" label on the top layer
static int s_cur = -1;
static volatile bool s_next;

static void print_mem(const char *what)
{
  Serial.printf("%s: heap %u (en buyuk %u) psram %u\n", what,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

void screen_request_next()
{
  s_next = true;
}

static void on_click(lv_event_t *)
{
  if (s_cur == 0 || s_cur >= FIRST_TEST_SCREEN) return; // these screens have their own "Sonraki" button
  s_next = true; // handled in loop(): the pressed object must not be deleted from inside its own event
}

static void make_tag()
{
  s_tag = lv_label_create(lv_layer_top());
  lv_obj_set_style_text_font(s_tag, &lv_font_b400_12, 0);
  lv_obj_set_style_text_color(s_tag, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_color(s_tag, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(s_tag, LV_OPA_60, 0);
  lv_obj_set_style_pad_hor(s_tag, 4, 0);
  lv_obj_set_style_pad_ver(s_tag, 1, 0);
  lv_obj_set_pos(s_tag, 0, 0);
}

// Builds and shows screen idx, deleting the previous one. The first draw is timed
// around lv_refr_now(); render / flush ms come from board_take_stats().
static void show(int idx, bool log)
{
  char buf[48];
  snprintf(buf, sizeof(buf), "%d/%d %s", idx + 1, SCREEN_COUNT, SCREENS[idx].title);
  lv_label_set_text(s_tag, buf);

  lv_obj_t *old = s_cur >= 0 ? lv_screen_active() : NULL;
  lv_obj_t *scr = screen_build(idx);

  board_poll();
  board_take_stats();
  lv_screen_load(scr);
  uint32_t t0 = micros();
  lv_refr_now(NULL);
  uint32_t first = micros() - t0;
  board_poll(); // pushes the canvas to the panel
  BoardStats st = board_take_stats();

  // Same screen again, full invalidate: warm path.
  uint32_t rep = 0;
  for (int i = 0; i < 3; i++)
  {
    lv_obj_invalidate(scr);
    t0 = micros();
    lv_refr_now(NULL);
    rep += micros() - t0;
    board_poll();
  }
  board_take_stats();

  if (old) lv_obj_delete(old);
  if (log)
    Serial.printf("ekran %d/%d %s: ilk cizim %.1f ms (render %u flush %u), tekrar %.1f ms\n", idx + 1, SCREEN_COUNT,
                  SCREENS[idx].id, first / 1000.0f, (unsigned)st.renderMs, (unsigned)st.flushMs, rep / 3000.0f);
  s_cur = idx;
}

// T3: every font is referenced (so the linker keeps it) and checked for Turkish letters.
static void report_fonts()
{
  const uint32_t letters[] = {0x15E /*S cedilla*/, 0x130 /*I dot*/, 0x11E /*G breve*/, 0x11F, 0x131, 0xD6, 0xDC, 0xC7};
  int full = 0;
  uint32_t lhSum = 0;
  for (int i = 0; i < ALL_FONTS_COUNT; i++)
  {
    const FontEntry &e = ALL_FONTS[i];
    lhSum += e.font->line_height;
    if (!e.text) continue;
    bool ok = true;
    for (uint32_t ch : letters)
    {
      lv_font_glyph_dsc_t d;
      if (!lv_font_get_glyph_dsc(e.font, &d, ch, 0)) ok = false;
    }
    if (ok) full++;
    else Serial.printf("font %s: Turkce harflerin hepsi yok\n", e.name);
  }
  Serial.printf("fontlar: %d adet, Turkce tam %d, satir yuksekligi toplami %u\n", ALL_FONTS_COUNT, full,
                (unsigned)lhSum);
}

// Serial console for flicker experiments: reg / porch / bl. Polled without blocking.
static char s_last[96] = "(yok)";

static void redraw()
{
  lv_obj_invalidate(lv_screen_active());
}

static void handle_line(char *line)
{
  unsigned a = 0, b = 0;
  char msg[96];
  if (sscanf(line, "reg %x %x", &a, &b) == 2)
  {
    board_write_reg((uint8_t)a, (uint8_t)b);
    snprintf(msg, sizeof(msg), "reg %02X=%02X", a & 0xFF, b & 0xFF);
  }
  else if (sscanf(line, "porch %x %x", &a, &b) == 2)
  {
    board_write_reg(0x44, (uint8_t)a);
    board_write_reg(0x45, (uint8_t)b);
    snprintf(msg, sizeof(msg), "porch VBP=%02X VFP=%02X", a & 0xFF, b & 0xFF);
  }
  else if (strncmp(line, "bl dc", 5) == 0)
  {
    ledcDetach(1);
    pinMode(1, OUTPUT);
    digitalWrite(1, HIGH);
    snprintf(msg, sizeof(msg), "bl dc");
  }
  else if (sscanf(line, "bl %u", &a) == 1 && a > 0)
  {
    analogWriteFrequency(1, a);
    analogWrite(1, 255);
    snprintf(msg, sizeof(msg), "bl %u Hz", a);
  }
  else if (sscanf(line, "gamma %u", &a) == 1)
  {
    if (a > 100) a = 100;
    gamma_apply((uint8_t)a);
    snprintf(msg, sizeof(msg), "gamma %u", a);
    if (s_cur == 0) show(0, false); // rebuild so the slider shows the new mix
  }
  else if (line[0] == '?')
  {
    Serial.println("komutlar: reg AA VV | porch VBP VFP (hex, varsayilan 15 15) | gamma NN (0 K .. 100 U) | bl HZ | bl dc | ?");
    Serial.printf("son: %s\n", s_last);
    return;
  }
  else
  {
    Serial.println("hata: bilinmeyen komut, ? yaz");
    return;
  }
  snprintf(s_last, sizeof(s_last), "%s", msg);
  redraw();
  Serial.printf("tamam: %s\n", msg);
}

static void poll_serial()
{
  static char buf[48];
  static size_t n = 0;
  while (Serial.available())
  {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r')
    {
      if (n)
      {
        buf[n] = 0;
        n = 0;
        handle_line(buf);
      }
    }
    else if (n < sizeof(buf) - 1) buf[n++] = c;
  }
}

void setup()
{
  // The NS4168 has no enable pin; leave its I2S lines floating and it amplifies the QSPI noise.
  const uint8_t parked[] = {2, 41, 42};
  for (uint8_t p : parked)
  {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }

  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  delay(1500); // let a monitor attach before the boot log

  Serial.println("ekran-testi basliyor");
#ifdef EKRAN_SVG
  Serial.println("ortam: tam (SVG acik)");
#else
  Serial.println("ortam: svgsiz (SVG kapali)");
#endif
  print_mem("acilis (board oncesi)");

  if (!board_begin())
  {
    Serial.println("board_begin basarisiz");
    return;
  }
#ifndef EKRAN_BL_DC
  board_set_brightness(100);
#else
  Serial.println("isik: PWM yok, arka isik duz acik");
#endif
  tests_init();
  make_tag();
  lv_indev_add_event_cb(lv_indev_get_next(NULL), on_click, LV_EVENT_CLICKED, NULL);

  print_mem("board sonrasi");
  report_fonts();

  // Boot: first draw of each icon path (screens 3-5), then the Renk ayari screen.
  show(2, true);
  print_mem("A yolu sonrasi");
  show(3, true);
  print_mem("B yolu sonrasi");
  show(4, true);
  print_mem("C yolu sonrasi");
  show(0, true);
  print_mem("acilis bitti");
}

void loop()
{
  uint32_t wait = board_poll();
  tests_frame_done();
  poll_serial();
  int g = screen_take_gamma();
  if (g >= 0) gamma_apply((uint8_t)g); // outside board_poll(), as board_write_reg() requires
  if (s_next)
  {
    s_next = false;
    int from = s_cur;
    show((s_cur + 1) % SCREEN_COUNT, true);
    char buf[40];
    snprintf(buf, sizeof(buf), "gecis %d->%d", from + 1, s_cur + 1);
    print_mem(buf);
  }
  delay(wait > 20 ? 20 : (wait ? wait : 1));
}
