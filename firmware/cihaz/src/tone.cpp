// See tone.h for the wiring table. ESP-IDF 5 i2s_std driver (the legacy driver/i2s.h is deprecated).
#include "tone.h"
#include <Arduino.h>
#include <math.h>
#include <driver/i2s_std.h>

#define AMP_BCLK_PIN GPIO_NUM_9
#define AMP_WS_PIN GPIO_NUM_14
#define AMP_DATA_PIN GPIO_NUM_16
#define SAMPLE_RATE 16000
#define CHUNK 128 // frames per DMA descriptor
#define DMA_DESC 8
#define MAX_FRAMES 4800 // longest sequence: 300 ms

struct Seg
{
  uint16_t hz;
  uint16_t ms;
};

static const Seg SEQ_OK[] = {{1500, 60}, {2000, 80}};
static const Seg SEQ_ERR[] = {{400, 200}};

static QueueHandle_t s_q;
static i2s_chan_handle_t s_tx;
static volatile bool s_enabled = true;
static volatile uint8_t s_volume = 60;

// Rendered sequence, stereo interleaved (same sample on both slots: the amp is mono).
static int16_t s_buf[MAX_FRAMES * 2];
static int16_t s_silence[CHUNK * 2];

void tone_set_enabled(bool on) { s_enabled = on; }
void tone_set_volume(uint8_t percent) { s_volume = percent > 100 ? 100 : percent; }

void tone_play(ToneKind kind)
{
  if (s_q) xQueueSend(s_q, &kind, 0);
}

// Appends one sine segment with 8 ms raised-cosine edges; returns the new frame count.
static uint32_t render_segment(const Seg &seg, float amp, uint32_t at)
{
  uint32_t total = (uint32_t)SAMPLE_RATE * seg.ms / 1000;
  if (at + total > MAX_FRAMES) total = MAX_FRAMES - at;
  uint32_t ramp = (uint32_t)SAMPLE_RATE * 8 / 1000;
  if (ramp > total / 2) ramp = total / 2;
  const float step = 2.0f * (float)M_PI * seg.hz / SAMPLE_RATE;
  float phase = 0;
  for (uint32_t k = 0; k < total; k++)
  {
    float env = 1.0f;
    if (k < ramp) env = 0.5f * (1.0f - cosf((float)M_PI * k / ramp));
    else if (total - k <= ramp) env = 0.5f * (1.0f - cosf((float)M_PI * (total - k) / ramp));
    int16_t s = (int16_t)(sinf(phase) * env * amp);
    phase += step;
    s_buf[(at + k) * 2] = s;
    s_buf[(at + k) * 2 + 1] = s;
  }
  return at + total;
}

static void tone_task(void *)
{
  for (;;)
  {
    ToneKind kind;
    if (xQueueReceive(s_q, &kind, portMAX_DELAY) != pdTRUE) continue;
    uint8_t vol = s_volume;
    if (!s_enabled || vol == 0) continue;

    float v = vol / 100.0f;
    float amp = v * v * 16000.0f; // quadratic: 50 % sounds about half as loud
    uint32_t frames = 0;
    if (kind == TONE_ERR)
      for (const Seg &s : SEQ_ERR) frames = render_segment(s, amp, frames);
    else
      for (const Seg &s : SEQ_OK) frames = render_segment(s, amp, frames);

    // Fill the DMA ring while the channel is still stopped so the tone starts on the first
    // frame instead of after a ring's worth of zeros, then enable and stream the rest.
    size_t bytes = (size_t)frames * 4, loaded = 0;
    i2s_channel_preload_data(s_tx, s_buf, bytes, &loaded);
    esp_err_t en = i2s_channel_enable(s_tx);
    size_t written = 0;
    while (en == ESP_OK && loaded < bytes)
    {
      size_t w = 0;
      if (i2s_channel_write(s_tx, (uint8_t *)s_buf + loaded, bytes - loaded, &w, 500) != ESP_OK) break;
      loaded += w;
      written += w;
    }
    for (int i = 0; i < 2; i++) // flush the tail with zeros
    {
      size_t w = 0;
      i2s_channel_write(s_tx, s_silence, sizeof(s_silence), &w, 500);
    }
    vTaskDelay(pdMS_TO_TICKS(DMA_DESC * CHUNK * 1000 / SAMPLE_RATE + 16)); // let the ring drain

    // Stopping removes BCLK and LRCLK together, as the datasheet requires, and parks the amp.
    if (en == ESP_OK) i2s_channel_disable(s_tx);
    Serial.printf("tone: kind=%d vol=%u frames=%u streamed=%u en=%s\n", (int)kind, vol, (unsigned)frames,
                  (unsigned)written, esp_err_to_name(en));
  }
}

void tone_begin()
{
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  cc.dma_desc_num = DMA_DESC;
  cc.dma_frame_num = CHUNK;
  cc.auto_clear_after_cb = true; // an underrun plays silence, not stale audio
  esp_err_t err = i2s_new_channel(&cc, &s_tx, NULL);

  if (err == ESP_OK)
  {
    i2s_std_config_t sc = {};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE);
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    sc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    sc.gpio_cfg.bclk = AMP_BCLK_PIN;
    sc.gpio_cfg.ws = AMP_WS_PIN;
    sc.gpio_cfg.dout = AMP_DATA_PIN;
    sc.gpio_cfg.din = I2S_GPIO_UNUSED;
    err = i2s_channel_init_std_mode(s_tx, &sc);
  }
  Serial.printf("tone: amp BCLK=%d LRC=%d DIN=%d -> %s\n", (int)AMP_BCLK_PIN, (int)AMP_WS_PIN,
                (int)AMP_DATA_PIN, err == ESP_OK ? "ok" : esp_err_to_name(err));
  if (err != ESP_OK) return; // channel stays disabled: clocks idle, amp in standby

  s_q = xQueueCreate(4, sizeof(ToneKind));
  xTaskCreatePinnedToCore(tone_task, "tone", 4096, NULL, 3, NULL, 0);
}
