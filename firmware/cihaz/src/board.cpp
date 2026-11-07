#include "board.h"
#include "touch.h"
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <lvgl.h>

#define GFX_BL 1
#define SCREEN_W 480
#define SCREEN_H 272
#define DRAW_LINES 40 // partial render buffer height

static Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    45 /* cs */, 47 /* sck */, 21 /* d0 */, 48 /* d1 */, 40 /* d2 */, 39 /* d3 */);
static Arduino_NV3041A *panel = new Arduino_NV3041A(bus, GFX_NOT_DEFINED /* RST */, 0 /* rotation */, true /* IPS */);
// Legacy path only: PSRAM framebuffer, pushed whole by board_poll. nullptr while the direct path is active.
static Arduino_Canvas *gfx = nullptr;

static lv_display_t *s_disp;
static uint8_t *s_drawBuf;
static bool s_dirty; // canvas changed since the last push to the panel
static BoardStats s_stats;
static uint32_t s_renderStart;

static uint8_t *s_drawBuf2;
static int s_lines = DRAW_LINES;
static bool s_dbl = false;
static bool s_bufPsram = false;
static uint32_t s_renderStartUs;
static BoardDrawStats s_draw; // lines/dbl/psram are filled on read

static void on_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
  int64_t t0 = esp_timer_get_time();
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  if (gfx)
  {
    gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)px, w, h);
    s_dirty = true;
  }
  else
  {
    // Direct path: LVGL's RGB565 is little-endian in memory, the panel wants the high byte first.
    // writeBytes() sends the buffer as is (no swap, unlike writePixels), so swap in place first.
    lv_draw_sw_rgb565_swap(px, w * h);
    int64_t p0 = esp_timer_get_time();
    panel->startWrite();
    panel->writeAddrWindow(area->x1, area->y1, w, h);
    bus->writeBytes(px, w * h * 2);
    panel->endWrite();
    s_draw.pushUs += (uint32_t)(esp_timer_get_time() - p0);
  }
  lv_display_flush_ready(disp);
  s_draw.flushCbUs += (uint32_t)(esp_timer_get_time() - t0);
}

static void on_render_start(lv_event_t *)
{
  s_renderStart = millis();
  s_renderStartUs = (uint32_t)esp_timer_get_time();
}

static void on_render_ready(lv_event_t *)
{
  s_draw.renderUs += (uint32_t)esp_timer_get_time() - s_renderStartUs;
}

// Allocates one draw buffer: internal DMA-capable RAM first, then PSRAM.
static uint8_t *alloc_draw_buf(size_t size, bool &psram)
{
  uint8_t *p = (uint8_t *)heap_caps_aligned_alloc(64, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
  psram = false;
  if (!p)
  {
    p = (uint8_t *)heap_caps_aligned_alloc(64, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    psram = p != nullptr;
  }
  return p;
}

static void on_refr_ready(lv_event_t *)
{
  s_stats.refreshes++;
  if (!gfx) s_draw.frames++;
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

// Panel fixes over Arduino_GFX 1.6.9 init: chopper 0x65=0x01 removes visible flicker/banding (BULGULAR B41);
// gamma from the vendor demo (JC4827W543, Arduino_GFX 1.4.4). Power/gate registers stay as the library sets them.
static const uint8_t PANEL_REGS[][2] = {
    {0x65, 0x01},
    {0x80, 0x04}, {0xA1, 0x05}, {0x82, 0x06}, {0xA2, 0x04}, {0x86, 0x2C}, {0xA6, 0x2A},
    {0x87, 0x46}, {0xA7, 0x44}, {0x83, 0x39}, {0xA3, 0x39}, {0x84, 0x3A}, {0xA4, 0x3A},
    {0x88, 0x08}, {0xA8, 0x08}, {0x89, 0x0F}, {0xA9, 0x0F}, {0x8A, 0x17}, {0xAA, 0x17},
    {0x8B, 0x10}, {0xAB, 0x10}, {0x8C, 0x16}, {0xAC, 0x16}, {0x8D, 0x14}, {0xAD, 0x14},
    {0x8E, 0x11}, {0xAE, 0x11}, {0x8F, 0x14}, {0xAF, 0x14}, {0x90, 0x06}, {0xB0, 0x06},
    {0x91, 0x0F}, {0xB1, 0x0F}, {0xB2, 0x16},
};

// NV3041A registers are write-protected: bracket them with 0xFF=0xA5 ... 0xFF=0x00.
static void apply_panel_fixes()
{
  bus->beginWrite();
  bus->writeC8D8(0xFF, 0xA5);
  for (const auto &r : PANEL_REGS) bus->writeC8D8(r[0], r[1]);
  bus->writeC8D8(0xFF, 0x00);
  bus->endWrite();
  Serial.println("board: panel ayari (chopper + gamma) yazildi");
}

bool board_begin()
{
  if (!panel->begin())
  {
    Serial.println("board: panel->begin() failed");
    return false;
  }
  apply_panel_fixes();
  panel->fillScreen(RGB565_BLACK);

  pinMode(GFX_BL, OUTPUT);
  digitalWrite(GFX_BL, HIGH);

  touch_bringup();

  lv_init();
  lv_tick_set_cb(tick_ms);

  // Internal DMA-capable RAM: it is both the render target and the SPI source of the direct path.
  size_t bufSize = SCREEN_W * DRAW_LINES * 2;
  s_drawBuf = alloc_draw_buf(bufSize, s_bufPsram);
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
  lv_display_add_event_cb(s_disp, on_render_ready, LV_EVENT_RENDER_READY, NULL);

  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, on_touch_read);
  return true;
}

uint32_t board_poll()
{
  uint32_t wait = lv_timer_handler();
  if (gfx && s_dirty)
  {
    uint32_t t0 = millis();
    int64_t u0 = esp_timer_get_time();
    gfx->flush();
    s_draw.pushUs += (uint32_t)(esp_timer_get_time() - u0);
    s_draw.frames++;
    s_stats.flushMs += millis() - t0;
    s_dirty = false;
  }
  return wait;
}

bool board_set_draw_buffer(int lines, bool dbl)
{
  if (lines < 8 || lines > SCREEN_H || !s_disp) return false;
  size_t size = (size_t)SCREEN_W * lines * 2;

  bool psram1 = false, psram2 = false;
  uint8_t *b1 = alloc_draw_buf(size, psram1);
  if (!b1) return false;
  uint8_t *b2 = nullptr;
  if (dbl)
  {
    b2 = alloc_draw_buf(size, psram2);
    if (!b2)
    {
      heap_caps_free(b1);
      return false;
    }
  }

  // Called from the loop task between lv_timer_handler runs, so nothing is rendering.
  uint8_t *old1 = s_drawBuf, *old2 = s_drawBuf2;
  lv_display_set_buffers(s_disp, b1, b2, size, LV_DISPLAY_RENDER_MODE_PARTIAL);
  s_drawBuf = b1;
  s_drawBuf2 = b2;
  s_lines = lines;
  s_dbl = dbl;
  s_bufPsram = psram1 || psram2;
  if (old1) heap_caps_free(old1);
  if (old2) heap_caps_free(old2);
  lv_obj_invalidate(lv_screen_active());
  return true;
}

void board_draw_stats(BoardDrawStats &out, bool reset)
{
  out = s_draw;
  out.lines = s_lines;
  out.dbl = s_dbl;
  out.psram = s_bufPsram;
  if (reset)
  {
    s_draw.frames = 0;
    s_draw.renderUs = 0;
    s_draw.flushCbUs = 0;
    s_draw.pushUs = 0;
  }
}

void board_set_canvas(bool on)
{
  if (on == (gfx != nullptr)) return;
  if (on)
  {
    Arduino_Canvas *c = new Arduino_Canvas(SCREEN_W, SCREEN_H, panel);
    // The panel is already initialised; only allocate the framebuffer.
    if (!c->begin(GFX_SKIP_OUTPUT_BEGIN))
    {
      delete c;
      Serial.println("board: canvas allocation failed");
      return;
    }
    gfx = c;
  }
  else
  {
    Arduino_Canvas *c = gfx;
    gfx = nullptr;
    delete c; // frees the framebuffer
  }
  s_dirty = false;
  if (s_disp) lv_obj_invalidate(lv_screen_active());
}

bool board_canvas()
{
  return gfx != nullptr;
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
