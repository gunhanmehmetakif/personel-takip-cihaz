/*
 * Sound audition. Type a line + Enter on the serial port (115200):
 *   1 read tick   2 IN (rising)   3 OUT (falling)   4 error (current)
 *   5 IN 3-note   6 OUT 3-note    7 IN low/long     8 OUT low/long
 *   9 IN soft+high  0 OUT soft+low
 *   g f1 f2 ms    custom two-tone, e.g. "g 1200 1800 80"
 *   m merhaba   h hos geldin   c gule gule   (spoken Turkish clips)
 *   b birthday melody   k birthday spoken clip   bk melody then spoken
 *   v N           volume 0-100 (default 60)
 */
#include <Arduino.h>
#include <math.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
#include "clips.h"

#define SAMPLE_RATE 16000
#define CHUNK 128
#define DMA_DESC 8
#define MAX_FRAMES 80000 // 5 s, PSRAM

struct Seg { uint16_t hz, ms; };

static i2s_chan_handle_t s_tx;
static uint8_t s_volume = 60;
static int16_t *s_buf; // PSRAM, allocated in setup
static int16_t s_silence[CHUNK * 2];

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

// Same melody and note shaping as firmware/cihaz/src/tone.cpp (render_note).
static const Seg BDAY[] = {{392, 175}, {392, 55}, {440, 230}, {392, 230}, {523, 230}, {494, 460},
                           {392, 175}, {392, 55}, {440, 230}, {392, 230}, {587, 230}, {523, 460}};

static uint32_t render_note(const Seg &seg, float amp, uint32_t at)
{
  uint32_t total = (uint32_t)SAMPLE_RATE * seg.ms / 1000;
  if (at + total > MAX_FRAMES) total = MAX_FRAMES - at;
  uint32_t tail = (uint32_t)SAMPLE_RATE * (seg.ms >= 100 ? 14 : 8) / 1000;
  uint32_t sound = total > tail ? total - tail : 0;
  uint32_t ramp = (uint32_t)SAMPLE_RATE * 10 / 1000;
  if (ramp > sound / 2) ramp = sound / 2;
  const float step = 2.0f * (float)M_PI * seg.hz / SAMPLE_RATE;
  float phase = 0;
  for (uint32_t k = 0; k < total; k++)
  {
    float env = 0;
    if (k < sound)
    {
      env = 1.0f;
      if (k < ramp) env = 0.5f * (1.0f - cosf((float)M_PI * k / ramp));
      else if (sound - k <= ramp) env = 0.5f * (1.0f - cosf((float)M_PI * (sound - k) / ramp));
    }
    int16_t x = (int16_t)(sinf(phase) * env * amp);
    phase += step;
    s_buf[(at + k) * 2] = x;
    s_buf[(at + k) * 2 + 1] = x;
  }
  return at + total;
}

static void play_buffer(uint32_t frames);

// melody and/or spoken clip, rendered into one buffer like the device (variant bits: 1 melody, 2 spoken)
static void play_birthday(int variant)
{
  if (s_volume == 0 || !s_buf) return;
  float v = s_volume / 100.0f;
  float amp = v * v * 16000.0f;
  float gain = v * v * 1.6f;
  uint32_t frames = 0;
  if (variant & 1)
    for (const Seg &sg : BDAY) frames = render_note(sg, amp, frames);
  if (variant == 3)
  {
    uint32_t gap = (uint32_t)SAMPLE_RATE * 200 / 1000;
    memset(s_buf + (size_t)frames * 2, 0, (size_t)gap * 4);
    frames += gap;
  }
  if (variant & 2)
  {
    uint32_t n = sizeof(CLIP_DOGUMGUNU) / 2;
    for (uint32_t k = 0; k < n && frames + k < MAX_FRAMES; k++)
    {
      int32_t x = (int32_t)(CLIP_DOGUMGUNU[k] * gain);
      if (x > 32767) x = 32767;
      if (x < -32768) x = -32768;
      s_buf[(frames + k) * 2] = s_buf[(frames + k) * 2 + 1] = (int16_t)x;
    }
    frames += n;
  }
  Serial.printf("dogum gunu: %u kare (%.2f sn)\n", (unsigned)frames, frames / (float)SAMPLE_RATE);
  play_buffer(frames);
}

static void play(const Seg *segs, int n)
{
  if (s_volume == 0) return;
  float v = s_volume / 100.0f;
  float amp = v * v * 16000.0f;
  uint32_t frames = 0;
  for (int i = 0; i < n; i++) frames = render_segment(segs[i], amp, frames);
  play_buffer(frames);
}

static void play_buffer(uint32_t frames)
{
  size_t bytes = (size_t)frames * 4, loaded = 0;
  i2s_channel_preload_data(s_tx, s_buf, bytes, &loaded);
  esp_err_t en = i2s_channel_enable(s_tx);
  while (en == ESP_OK && loaded < bytes)
  {
    size_t w = 0;
    if (i2s_channel_write(s_tx, (uint8_t *)s_buf + loaded, bytes - loaded, &w, 500) != ESP_OK) break;
    loaded += w;
  }
  for (int i = 0; i < 2; i++)
  {
    size_t w = 0;
    i2s_channel_write(s_tx, s_silence, sizeof(s_silence), &w, 500);
  }
  delay(DMA_DESC * CHUNK * 1000 / SAMPLE_RATE + 16);
  if (en == ESP_OK) i2s_channel_disable(s_tx);
}

static void play_clip(const int16_t *pcm, uint32_t n)
{
  if (s_volume == 0) return;
  float gain = (s_volume / 100.0f) * (s_volume / 100.0f) * 1.6f; // clips are normalised: 60 % ~ 0.58
  uint32_t frames = n > MAX_FRAMES ? MAX_FRAMES : n;
  for (uint32_t k = 0; k < frames; k++)
  {
    int32_t v = (int32_t)(pcm[k] * gain);
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    s_buf[k * 2] = s_buf[k * 2 + 1] = (int16_t)v;
  }
  play_buffer(frames);
}

#define PLAY(...) do { static const Seg q[] = {__VA_ARGS__}; play(q, sizeof(q) / sizeof(q[0])); } while (0)

void setup()
{
  Serial.begin(115200);
  s_buf = (int16_t *)heap_caps_malloc((size_t)MAX_FRAMES * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_buf) Serial.println("PSRAM tamponu ayrilamadi");
  // On-board NS4168 pins parked low, as in the device firmware.
  const int park[] = {2, 41, 42};
  for (int p : park) { pinMode(p, OUTPUT); digitalWrite(p, LOW); }

  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  cc.dma_desc_num = DMA_DESC;
  cc.dma_frame_num = CHUNK;
  cc.auto_clear_after_cb = true;
  esp_err_t err = i2s_new_channel(&cc, &s_tx, NULL);
  if (err == ESP_OK)
  {
    i2s_std_config_t sc = {};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE);
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    sc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    sc.gpio_cfg.bclk = GPIO_NUM_9;
    sc.gpio_cfg.ws = GPIO_NUM_14;
    sc.gpio_cfg.dout = GPIO_NUM_16;
    sc.gpio_cfg.din = I2S_GPIO_UNUSED;
    err = i2s_channel_init_std_mode(s_tx, &sc);
  }
  Serial.printf("ses-testi hazir (i2s: %s). Tuslar: 1-9,0, b k bk, g f1 f2 ms, v N\n", err == ESP_OK ? "ok" : esp_err_to_name(err));
}

void loop()
{
  static char line[48];
  static int n = 0;
  while (Serial.available())
  {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') { if (n < (int)sizeof(line) - 1) line[n++] = c; continue; }
    line[n] = 0;
    n = 0;
    int a, b, d;
    if (sscanf(line, "g %d %d %d", &a, &b, &d) == 3)
    {
      Seg s[2] = {{(uint16_t)a, (uint16_t)d}, {(uint16_t)b, (uint16_t)(d * 5 / 4)}};
      play(s, 2);
    }
    else if (sscanf(line, "v %d", &a) == 1) { s_volume = a < 0 ? 0 : a > 100 ? 100 : a; Serial.printf("ses seviyesi %u\n", s_volume); }
    else if (!strcmp(line, "m")) play_clip(CLIP_MERHABA, sizeof(CLIP_MERHABA) / 2);
    else if (!strcmp(line, "h")) play_clip(CLIP_HOSGELDIN, sizeof(CLIP_HOSGELDIN) / 2);
    else if (!strcmp(line, "b")) play_birthday(1);
    else if (!strcmp(line, "k")) play_birthday(2);
    else if (!strcmp(line, "bk")) play_birthday(3);
    else if (!strcmp(line, "c")) play_clip(CLIP_GULEGULE, sizeof(CLIP_GULEGULE) / 2);
    else if (!strcmp(line, "1")) PLAY({1500, 50});
    else if (!strcmp(line, "2")) PLAY({1200, 70}, {1800, 90});
    else if (!strcmp(line, "3")) PLAY({1800, 70}, {1200, 90});
    else if (!strcmp(line, "4")) PLAY({400, 200});
    else if (!strcmp(line, "5")) PLAY({1000, 50}, {1400, 50}, {1900, 70});
    else if (!strcmp(line, "6")) PLAY({1900, 50}, {1400, 50}, {1000, 70});
    else if (!strcmp(line, "7")) PLAY({880, 100}, {1320, 140});
    else if (!strcmp(line, "8")) PLAY({1320, 100}, {880, 140});
    else if (!strcmp(line, "9")) PLAY({2000, 60}, {2600, 100});
    else if (!strcmp(line, "0")) PLAY({700, 60}, {500, 100});
    else if (line[0]) Serial.println("? tuslar: 1-9,0  g f1 f2 ms  v N");
  }
}
