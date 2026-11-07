#include "qr.h"
#include <Arduino.h>
#include <lvgl.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <string.h>
#include "session.h"
#include "settings.h"
#include "timekeeper.h"
#include "ui.h"
#include "ui_palette.h"
#include "ui_setup.h"

#define AREA_PX 162
#define CARD_PX 180 // white card around the area (9 px padding)
#define SIG_CHARS 16

enum QrMode : uint8_t
{
  QM_NONE,
  QM_LIVE,
  QM_DUMMY,
};

// Byte-mode capacity at error correction level M (what lv_qrcode uses), versions 1..10.
static const int CAP_M[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213};
static const char DUMMY[] = "https://qr.invalid/k/XXXX.00000000.XXXXXXXXXXXXXXXX";

static lv_obj_t *s_qr;
static int s_modules;
static QrMode s_mode = QM_NONE;
static uint32_t s_window;

static int modules_for(size_t len)
{
  for (int v = 1; v <= 10; v++)
    if ((int)len <= CAP_M[v - 1]) return 17 + 4 * v;
  return 0;
}

// Whole px per module, with a quiet zone of 4+ modules inside the white card.
static int scale_for(int modules)
{
  int scale = 1;
  for (int s = 1; s <= 8; s++)
    if (modules * s <= AREA_PX && modules * s + 8 * s <= CARD_PX) scale = s;
  return scale;
}

static void draw(const char *data, QrMode mode)
{
  lv_obj_t *area = ui_qr_area();
  if (!area) return;
  size_t len = strlen(data);
  int modules = modules_for(len);
  if (!modules) return;
  int px = modules * scale_for(modules);

  if (!s_qr)
  {
    s_qr = lv_qrcode_create(area);
    lv_obj_remove_flag(s_qr, LV_OBJ_FLAG_CLICKABLE);
    lv_qrcode_set_dark_color(s_qr, lv_color_hex(pal::GROUND));
    lv_qrcode_set_light_color(s_qr, lv_color_hex(pal::ON_COLOR));
    lv_qrcode_set_quiet_zone(s_qr, false); // the white card provides the margin
    s_modules = 0;
  }
  if (modules != s_modules)
  {
    lv_qrcode_set_size(s_qr, px);
    s_modules = modules;
  }
  lv_obj_align(s_qr, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_style_opa(s_qr, mode == QM_DUMMY ? LV_OPA_30 : LV_OPA_COVER, 0);
  lv_qrcode_update(s_qr, data, (uint32_t)len);
}

// base64url -> bytes; returns the decoded length, 0 on any error.
static size_t b64url_decode(const char *in, uint8_t *out, size_t cap)
{
  char tmp[96];
  size_t n = strlen(in);
  if (n == 0 || n + 4 >= sizeof(tmp)) return 0;
  for (size_t i = 0; i < n; i++) tmp[i] = in[i] == '-' ? '+' : (in[i] == '_' ? '/' : in[i]);
  while (n % 4) tmp[n++] = '=';
  tmp[n] = 0;
  size_t olen = 0;
  if (mbedtls_base64_decode(out, cap, &olen, (const uint8_t *)tmp, n) != 0) return 0;
  return olen;
}

// First SIG_CHARS characters of base64url(HMAC-SHA256(key, msg)); false on failure.
static bool sign(const uint8_t *key, size_t keyLen, const char *msg, char *out)
{
  uint8_t mac[32];
  const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!info || mbedtls_md_hmac(info, key, keyLen, (const uint8_t *)msg, strlen(msg), mac) != 0) return false;
  uint8_t b64[48];
  size_t olen = 0;
  if (mbedtls_base64_encode(b64, sizeof(b64), &olen, mac, sizeof(mac)) != 0 || olen < SIG_CHARS) return false;
  for (int i = 0; i < SIG_CHARS; i++)
  {
    char c = (char)b64[i];
    out[i] = c == '+' ? '-' : (c == '/' ? '_' : c);
  }
  out[SIG_CHARS] = 0;
  return true;
}

// Builds the signed content for `window`; false when the secret or the sizes do not work out.
static bool build_content(uint32_t window, char *out, size_t cap)
{
  uint8_t key[48];
  size_t keyLen = b64url_decode(g_set.qrSecret, key, sizeof(key));
  if (keyLen == 0) return false;
  char msg[40], sig[SIG_CHARS + 1];
  snprintf(msg, sizeof(msg), "%s.%u", g_set.deviceId, (unsigned)window);
  bool ok = sign(key, keyLen, msg, sig);
  memset(key, 0, sizeof(key));
  if (!ok) return false;
  int n = snprintf(out, cap, "%s%s.%s", g_set.qrBaseUrl, msg, sig);
  return n > 0 && (size_t)n < cap;
}

void qr_begin()
{
  s_qr = nullptr;
  s_modules = 0;
  s_mode = QM_NONE;
  s_window = 0;
}

void qr_tick()
{
  // Never compete with a card result, enrolment or the setup flow for the frame.
  if (ui_result_active() || ui_enroll_active() || setup_active()) return;

  uint32_t now = time_synced() ? time_unix() : 0;
  uint32_t period = g_set.qrPeriodSec ? g_set.qrPeriodSec : 20;
  bool live = g_set.paired && g_set.qrEnabled && g_set.qrSecret[0] && g_set.qrBaseUrl[0] && now && session_link_ready();
  ui_set_qr_state(!g_set.paired ? QR_UNPAIRED
                  : (!g_set.qrEnabled || !g_set.qrSecret[0] || !g_set.qrBaseUrl[0]) ? QR_DISABLED
                  : !session_link_ready() ? QR_OFFLINE
                  : !now ? QR_NO_TIME
                         : QR_LIVE);

  if (live)
  {
    uint32_t window = now / period;
    if (s_mode == QM_LIVE && window == s_window) return;
    char content[160];
    if (build_content(window, content, sizeof(content)))
    {
      draw(content, QM_LIVE);
      s_mode = QM_LIVE;
      s_window = window;
      return;
    }
    ui_set_qr_state(QR_DISABLED); // the secret does not decode: no usable QR
  }
  if (s_mode == QM_DUMMY) return;
  draw(DUMMY, QM_DUMMY);
  s_mode = QM_DUMMY;
}
