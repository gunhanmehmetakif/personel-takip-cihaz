#include "palette.h"
#include <Arduino.h>

#define PE(name, shortName, asciiName, hex) {name, shortName, asciiName, hex, hex}

PaletteEntry PALETTE[PAL_COUNT] = {
    PE("Zemin", "Zemin", "Zemin", 0x11241C),
    PE("Alt çubuk", "Alt bar", "Alt cubuk", 0x0C1B15),
    PE("Kutu", "Kutu", "Kutu", 0x1F3A2E),
    PE("Giriş yeşili", "Giriş", "Giris yesili", 0x1E7A47),
    PE("Çıkış turuncusu", "Çıkış", "Cikis turuncusu", 0xE3A33B),
    PE("Kaydedildi mavisi", "Kayıt", "Kaydedildi mavisi", 0x2D4657),
    PE("Hata kırmızısı", "Hata", "Hata kirmizisi", 0xA8332A),
    PE("Ana yazı", "Ana yazı", "Ana yazi", 0xF1EEE4),
    PE("İkincil yazı", "2. yazı", "Ikincil yazi", 0xA9B8AE),
    PE("Vurgu yeşili", "Vurgu", "Vurgu yesili", 0x7FD19C),
};

uint8_t g_gammaPct = 100;

void palette_reset()
{
  for (int i = 0; i < PAL_COUNT; i++) PALETTE[i].device = PALETTE[i].design;
  g_gammaPct = 100;
}

void palette_print()
{
  char buf[320];
  int n = snprintf(buf, sizeof(buf), "renk: gamma=%u; ", (unsigned)g_gammaPct);
  for (int i = 0; i < PAL_COUNT && n > 0 && n < (int)sizeof(buf); i++)
    n += snprintf(buf + n, sizeof(buf) - n, "%s=#%06X;", PALETTE[i].asciiName, (unsigned)PALETTE[i].device);
  Serial.println(buf);
}
