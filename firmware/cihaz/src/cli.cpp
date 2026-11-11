#include "cli.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "net.h"
#include "nfc.h"
#include "queue.h"
#include "session.h"
#include "settings.h"
#include "tone.h"
#include "ui.h"
#include "ui_admin.h"
#include "ui_screens.h"
#include "ui_setup.h"
#include "ui_showcase.h"
#include "board.h"
#include "url.h"

#define PW_TIMEOUT_MS 60000

static bool s_queueOk;
static char s_line[160];
static size_t s_len;
static bool s_overflow;
#ifdef DEV_ALLOW_PLAINTEXT_LAN
static bool s_wantPassword; // the next line is the WiFi password
static char s_pendingSsid[33];
static uint32_t s_pwStarted;
#endif

void cli_begin(bool queueOk) { s_queueOk = queueOk; }

static void help()
{
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  Serial.println("komutlar: wifi <ssid> | server <url> | pair <8 hane> | unpair | status | wsstest <wss url>");
  Serial.println("          a (kuyrugu onayla) | t / e (bip) | T2026-11-05 14:30:00 (DS3231 ayarla)");
  Serial.println("          admin ac | admin pin|pinyanlis|menu|onay|yeniden|sifirla (sahte kancalar)");
  Serial.println("          mem | ui open|close enroll|result|identify|setup|wifi|pair|server | vitrin [1|2|3|kapat] | tampon <satir> <1|2> | bday [stop] (yalniz dev)");
#else
  Serial.println("komutlar: status | a (kuyrugu onayla) | t / e (bip) | T2026-11-05 14:30:00 (DS3231 ayarla)");
#endif
}

static void set_rtc(const char *s)
{
  int y, mo, d, h, mi, sec, used = 0;
  if (sscanf(s, "%d-%d-%d %d:%d:%d%n", &y, &mo, &d, &h, &mi, &sec, &used) != 6 || s[used] != 0)
  {
    Serial.println("rtc: HATA bicim, beklenen T2026-11-05 14:30:00");
    return;
  }
  DateTime dt = {(uint16_t)y, (uint8_t)mo, (uint8_t)d, (uint8_t)h, (uint8_t)mi, (uint8_t)sec};
  if (y < 2000 || y > 2099 || !rtc_fields_ok(dt)) Serial.println("rtc: HATA aralik disi");
  else if (!nfc_request_settime(dt)) Serial.println("rtc: HATA mesgul, tekrar dene");
}

#ifdef DEV_ALLOW_PLAINTEXT_LAN
static void cmd_server(const char *arg)
{
  char canon[sizeof(g_set.server)];
  switch (url_normalize_server(arg, canon, sizeof(canon)))
  {
  case SRV_OK:
    snprintf(g_set.server, sizeof(g_set.server), "%s", canon);
    settings_save_server();
    Serial.printf("server: ayarlandi %s\n", g_set.server);
    break;
  case SRV_POLICY:
    Serial.println("server: REDDEDILDI, http:// yalniz ozel ag IPv4 adresine (10.x, 172.16-31.x, 192.168.x) izinli");
    break;
  case SRV_SYNTAX:
    Serial.println("server: HATA, ornek: https://panel.ornek.com veya http://192.168.1.20:8080");
    break;
  }
}

// LVGL uses the C library malloc (LV_STDLIB_CLIB), so heap_caps shows everything it allocates.
static void cmd_mem()
{
  Serial.printf("mem: internal bos=%u en buyuk blok=%u | psram bos=%u\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static void cmd_admin(const char *arg)
{
  if (strcmp(arg, "ac") == 0) admin_open();
  else if (!strcmp(arg, "pin") || !strcmp(arg, "pinyanlis") || !strcmp(arg, "menu") || !strcmp(arg, "onay") ||
           !strcmp(arg, "yeniden") ||
           !strcmp(arg, "sifirla"))
    admin_demo(arg);
  else Serial.println("admin: HATA, ornek: admin ac | admin pin | pinyanlis | menu | onay | yeniden | sifirla");
}

static void cmd_ui(const char *arg)
{
  if (strncmp(arg, "demo ", 5) == 0)
  {
    ui_demo(arg + 5);
    return;
  }
  bool open;
  if (strncmp(arg, "open ", 5) == 0) open = true;
  else if (strncmp(arg, "close ", 6) == 0) open = false;
  else
  {
    Serial.println("ui: HATA, ornek: ui open enroll | ui close result (enroll, result, identify)");
    return;
  }
  const char *which = arg + (open ? 5 : 6);
  while (*which == ' ') which++;
  if (strcmp(which, "enroll") == 0)
  {
    if (open) ui_enroll_show("Ahmet Yılmaz", 42);
    else ui_enroll_hide();
  }
  else if (strcmp(which, "result") == 0)
  {
    if (open)
    {
      ResultView v = {};
      v.kind = RES_IN;
      snprintf(v.name, sizeof(v.name), "%s", "Ahmet Yılmaz");
      snprintf(v.time, sizeof(v.time), "%s", "08:57");
      ui_show_result(v, 5000);
    }
    else screens_close(SCR_RESULT);
  }
  else if (strcmp(which, "identify") == 0)
  {
    if (open) screens_open(SCR_IDENTIFY);
    else screens_close(SCR_IDENTIFY);
  }
  else if (!strcmp(which, "setup") || !strcmp(which, "wifi") || !strcmp(which, "pair") || !strcmp(which, "server"))
  {
    if (!open) setup_close();
    else if (!strcmp(which, "setup")) setup_open(SETUP_BOOT);
    else if (!strcmp(which, "wifi")) setup_open(SETUP_WIFI_LIST);
    else if (!strcmp(which, "pair")) setup_open(SETUP_PAIR);
    else setup_open(SETUP_SERVER);
  }
  else Serial.println("ui: HATA, ekran: enroll | result | identify | setup | wifi | pair | server");
}

static void cmd_vitrin(const char *arg)
{
  if (strcmp(arg, "kapat") == 0)
  {
    showcase_close();
    return;
  }
  int page = 1;
  if (arg[0])
  {
    if (arg[1] || arg[0] < '1' || arg[0] > '3')
    {
      Serial.println("vitrin: HATA, ornek: vitrin | vitrin 2 | vitrin kapat (sayfa 1-3)");
      return;
    }
    page = arg[0] - '0';
  }
  showcase_open(page);
}

static void cmd_tampon(const char *arg)
{
  int lines = 0, n = 0, used = 0;
  if (sscanf(arg, "%d %d%n", &lines, &n, &used) != 2 || arg[used] != 0 || (n != 1 && n != 2))
  {
    Serial.println("tampon: HATA, ornek: tampon 40 2 (satir 8-272, 1=tek 2=cift)");
    return;
  }
  bool ok = board_set_draw_buffer(lines, n == 2);
  BoardDrawStats st;
  board_draw_stats(st, true);
  Serial.printf("tampon: %s, simdi %d satir %s %s\n", ok ? "tamam" : "HATA (eski ayar korundu)", st.lines,
                st.dbl ? "cift" : "tek", st.psram ? "psram" : "dahili");
}

static void cmd_pair(const char *arg)
{
  if (strlen(arg) != 8)
  {
    Serial.println("pair: HATA, 8 haneli kod gerekli");
    return;
  }
  for (int i = 0; i < 8; i++)
    if (arg[i] < '0' || arg[i] > '9')
    {
      Serial.println("pair: HATA, kod yalniz rakam icermeli");
      return;
    }
  session_pair(arg);
}
#endif

static void process_line(char *line)
{
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  if (s_wantPassword)
  {
    s_wantPassword = false;
    size_t n = strlen(line);
    if (n >= sizeof(g_set.pass))
    {
      Serial.println("wifi: HATA, sifre en fazla 64 karakter");
    }
    else
    {
      snprintf(g_set.ssid, sizeof(g_set.ssid), "%s", s_pendingSsid);
      memcpy(g_set.pass, line, n + 1);
      settings_save_wifi();
      net_wifi(g_set.ssid, g_set.pass);
      Serial.printf("wifi: kaydedildi \"%s\" (sifre %u karakter, gosterilmez)\n", g_set.ssid, (unsigned)n);
    }
    memset(line, 0, n); // do not leave the password in the line buffer
    return;
  }
#endif

  while (*line == ' ') line++;
  char *arg = strchr(line, ' ');
  if (arg)
  {
    *arg++ = 0;
    while (*arg == ' ') arg++;
    size_t n = strlen(arg);
    while (n && arg[n - 1] == ' ') arg[--n] = 0;
  }
  const char *a = arg ? arg : "";
  (void)a; // release build: no command takes an argument

  if (!line[0]) return;
  if (strcmp(line, "status") == 0) session_print_status();
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  else if (strcmp(line, "wifi") == 0)
  {
    size_t n = strlen(a);
    if (n < 1 || n > 32)
    {
      Serial.println("wifi: HATA, ag adi 1-32 karakter");
      return;
    }
    memcpy(s_pendingSsid, a, n + 1);
    s_wantPassword = true;
    s_pwStarted = millis();
    Serial.println("wifi: sifreyi yazip Enter'a basin (acik ag icin bos birakin, yazdiklariniz kaydedilir ama gosterilmez)");
  }
  else if (strcmp(line, "server") == 0) cmd_server(a);
  else if (strcmp(line, "pair") == 0) cmd_pair(a);
  else if (strcmp(line, "unpair") == 0) session_unpair();
  else if (strcmp(line, "wsstest") == 0)
  {
    if (!net_wstest(a)) Serial.println("wsstest: kuyruk dolu");
  }
  else if (strcmp(line, "mem") == 0) cmd_mem();
  else if (strcmp(line, "ui") == 0) cmd_ui(a);
  else if (strcmp(line, "admin") == 0) cmd_admin(a);
  else if (strcmp(line, "vitrin") == 0) cmd_vitrin(a);
  else if (strcmp(line, "tampon") == 0) cmd_tampon(a);
  else if (strcmp(line, "itme") == 0)
  {
    if (strcmp(a, "tam") == 0) board_set_canvas(true);
    else if (strcmp(a, "bolge") == 0) board_set_canvas(false);
    Serial.printf("itme: %s (itme tam | itme bolge)\n", board_canvas() ? "tam kare (canvas)" : "bolge");
  }
  else if (strcmp(line, "bday") == 0)
  {
    if (strcmp(a, "stop") == 0)
    {
      tone_stop();
      Serial.println("bday: durduruldu");
    }
    else
    {
      Serial.println("bday: sarki (bday stop ile durdurulur)");
      tone_play(TONE_BIRTHDAY);
    }
  }
#endif
  else if (strcmp(line, "help") == 0) help();
  else if (strcmp(line, "a") == 0 && s_queueOk)
  {
    int n = queue_ack(queue_unacked(), nullptr);
    Serial.printf("queue: %d kayit onaylandi, bekleyen=%u\n", n, (unsigned)queue_unacked());
  }
  else if (strcmp(line, "t") == 0) tone_play(TONE_READ);
  else if (strcmp(line, "i") == 0) tone_play(TONE_IN);
  else if (strcmp(line, "o") == 0) tone_play(TONE_OUT);
  else if (strcmp(line, "e") == 0) tone_play(TONE_ERR);
  else if (line[0] == 'T' && line[1] >= '0' && line[1] <= '9') set_rtc(line + 1);
  else
  {
    Serial.println("bilinmeyen komut, 'help' yazin");
  }
}

void cli_poll()
{
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  if (s_wantPassword && millis() - s_pwStarted > PW_TIMEOUT_MS)
  {
    s_wantPassword = false;
    Serial.println("wifi: sifre beklemesi zaman asimina ugradi, iptal");
  }
#endif
  while (Serial.available())
  {
    int c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n')
    {
      if (s_len < sizeof(s_line) - 1) s_line[s_len++] = (char)c;
      else s_overflow = true;
      continue;
    }
    s_line[s_len] = 0;
    bool over = s_overflow;
    s_len = 0;
    s_overflow = false;
    if (over)
    {
#ifdef DEV_ALLOW_PLAINTEXT_LAN
      s_wantPassword = false;
#endif
      Serial.println("komut cok uzun, yoksayildi");
      continue;
    }
    process_line(s_line);
    memset(s_line, 0, sizeof(s_line));
  }
}
