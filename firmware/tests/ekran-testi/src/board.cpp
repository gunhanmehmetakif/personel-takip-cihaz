#include "board.h"
#include "touch.h"
#include "palette.h"
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <lvgl.h>

#define GFX_BL 1
#define SCREEN_W 480
#define SCREEN_H 272
#define DRAW_LINES 40 // partial render buffer height

static Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    45 /* cs */, 47 /* sck */, 21 /* d0 */, 48 /* d1 */, 40 /* d2 */, 39 /* d3 */);
static Arduino_GFX *panel = new Arduino_NV3041A(bus, GFX_NOT_DEFINED /* RST */, 0 /* rotation */, true /* IPS */);
static Arduino_Canvas *gfx = new Arduino_Canvas(SCREEN_W, SCREEN_H, panel);

static lv_display_t *s_disp;
static uint8_t *s_drawBuf;
static bool s_dirty; // canvas changed since the last push to the panel
static BoardStats s_stats;
static uint32_t s_renderStart;

static void on_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)px, w, h);
  s_dirty = true;
  lv_display_flush_ready(disp);
}

static void on_render_start(lv_event_t *)
{
  s_renderStart = millis();
}

static void on_refr_ready(lv_event_t *)
{
  s_stats.refreshes++;
  s_stats.renderMs += millis() - s_renderStart;
}

// A GT911 that has wedged reports the same point forever. LVGL then believes a
// finger is still down and stops issuing clicks anywhere on screen, while the
// display keeps updating - which looks exactly like "the buttons died".
#define TOUCH_STUCK_MS 6000
static uint32_t s_pressStartMs = 0;

static void on_touch_read(lv_indev_t *, lv_indev_data_t *data)
{
  int16_t x, y;
  if (touch_read(x, y))
  {
    uint32_t now = millis();
    if (!s_pressStartMs) s_pressStartMs = now;
    if (now - s_pressStartMs > TOUCH_STUCK_MS)
    {
      // Nothing in this UI is held for six seconds, so treat it as a fault and
      // rebuild the controller rather than staying deaf until the next reboot.
      Serial.println("touch: takildi, yeniden baslatiliyor");
      s_pressStartMs = 0;
      data->state = LV_INDEV_STATE_RELEASED;
      touch_bringup();
      return;
    }
    data->state = LV_INDEV_STATE_PRESSED;
    data->point.x = x;
    data->point.y = y;
  }
  else
  {
    s_pressStartMs = 0;
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

static uint32_t tick_ms()
{
  return millis();
}

bool board_begin()
{
#ifdef EKRAN_QSPI_HZ
  Serial.printf("panel: qspi %d\n", (int)EKRAN_QSPI_HZ);
  bool gfxOk = gfx->begin(EKRAN_QSPI_HZ);
#else
  Serial.println("panel: qspi varsayilan 32000000");
  bool gfxOk = gfx->begin();
#endif
  if (!gfxOk)
  {
    Serial.println("board: gfx->begin() failed");
    return false;
  }
  gfx->fillScreen(RGB565_BLACK);
  gfx->flush();

  // NV3041A ripple fix (BULGULAR B41); gamma starts at the "U" table.
  board_write_reg(0x65, 0x01);
  Serial.println("panel: chopper 0x65=01");
  gamma_apply(100);

  pinMode(GFX_BL, OUTPUT);
  digitalWrite(GFX_BL, HIGH);

  touch_bringup();

  lv_init();
  lv_tick_set_cb(tick_ms);

  // Internal RAM is faster for the render target; fall back to anything.
  size_t bufSize = SCREEN_W * DRAW_LINES * 2;
  s_drawBuf = (uint8_t *)heap_caps_malloc(bufSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!s_drawBuf) s_drawBuf = (uint8_t *)heap_caps_malloc(bufSize, MALLOC_CAP_8BIT);
  if (!s_drawBuf)
  {
    Serial.println("board: draw buffer allocation failed");
    return false;
  }

  s_disp = lv_display_create(SCREEN_W, SCREEN_H);
  lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(s_disp, s_drawBuf, NULL, bufSize, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(s_disp, on_flush);
  lv_display_add_event_cb(s_disp, on_render_start, LV_EVENT_RENDER_START, NULL);
  lv_display_add_event_cb(s_disp, on_refr_ready, LV_EVENT_REFR_READY, NULL);

  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, on_touch_read);
  return true;
}

uint32_t board_poll()
{
  uint32_t wait = lv_timer_handler();
  if (s_dirty)
  {
    uint32_t t0 = millis();
    gfx->flush();
    s_stats.flushMs += millis() - t0;
    s_dirty = false;
  }
  return wait;
}

BoardStats board_take_stats()
{
  BoardStats s = s_stats;
  s_stats = BoardStats{};
  return s;
}

void board_set_brightness(uint8_t percent)
{
  if (percent < 10) percent = 10;
  if (percent > 100) percent = 100;
  analogWrite(GFX_BL, percent * 255 / 100);
}

// NV3041A registers are write-protected; the vendor init brackets them with 0xFF=0xA5 ... 0xFF=0x00.
// Call only from the main loop, outside board_poll(): the canvas flush is synchronous there.
void board_write_reg(uint8_t cmd, uint8_t val)
{
  bus->beginWrite();
  bus->writeC8D8(0xFF, 0xA5);
  bus->writeC8D8(cmd, val);
  bus->writeC8D8(0xFF, 0x00);
  bus->endWrite();
}

// Gamma registers: {address, K value, U value}. Power (C1, C2, C6, 7A, 6F, 78, 67) and gate (51-54)
// registers are deliberately absent: the U power values brought the ripple back.
struct GammaReg
{
  uint8_t reg, k, u;
};
static const GammaReg GAMMA[] = {
    {0x80, 0x00, 0x04}, {0xA1, 0x06, 0x05}, {0x82, 0x02, 0x06}, {0xA2, 0x01, 0x04}, {0x86, 0x11, 0x2C},
    {0xA6, 0x10, 0x2A}, {0x87, 0x27, 0x46}, {0xA7, 0x27, 0x44}, {0x83, 0x37, 0x39}, {0xA3, 0x37, 0x39},
    {0x84, 0x35, 0x3A}, {0xA4, 0x35, 0x3A}, {0x88, 0x0B, 0x08}, {0xA8, 0x0B, 0x08}, {0x89, 0x14, 0x0F},
    {0xA9, 0x14, 0x0F}, {0x8A, 0x1A, 0x17}, {0xAA, 0x1A, 0x17}, {0x8B, 0x0A, 0x10}, {0xAB, 0x0A, 0x10},
    {0x8C, 0x14, 0x16}, {0xAC, 0x08, 0x16}, {0x8D, 0x17, 0x14}, {0xAD, 0x07, 0x14}, {0x8E, 0x16, 0x11},
    {0xAE, 0x06, 0x11}, {0x8F, 0x1B, 0x14}, {0xAF, 0x07, 0x14}, {0x90, 0x04, 0x06}, {0xB0, 0x04, 0x06},
    {0x91, 0x0A, 0x0F}, {0xB1, 0x0A, 0x0F}, {0xB2, 0x15, 0x16},
};

// pct 0 = K table, 100 = U table, linear in between (rounded).
void gamma_apply(uint8_t pct)
{
  if (pct > 100) pct = 100;
  for (const GammaReg &g : GAMMA)
  {
    int v = (int)g.k * 100 + ((int)g.u - (int)g.k) * (int)pct; // x100
    board_write_reg(g.reg, (uint8_t)((v + 50) / 100));
  }
  g_gammaPct = pct;
}
