// Named panel colors: design value (from the HTML designs) and device value (what the screens
// actually draw, tuned on the Renk ayari screen). Screens read the device value.
#pragma once
#include <stdint.h>

enum PaletteId
{
  PAL_ZEMIN,
  PAL_ALT,
  PAL_KUTU,
  PAL_GIRIS,
  PAL_CIKIS,
  PAL_KAYDEDILDI,
  PAL_HATA,
  PAL_YAZI,
  PAL_YAZI2,
  PAL_VURGU,
  PAL_COUNT
};

struct PaletteEntry
{
  const char *name;      // on-screen name (Turkish)
  const char *shortName; // swatch caption, fits ~60 px at 12 px font
  const char *asciiName; // serial output
  uint32_t design;
  uint32_t device;
};
extern PaletteEntry PALETTE[PAL_COUNT];

// Last gamma mix written to the panel (0 = K, 100 = U).
extern uint8_t g_gammaPct;

static inline uint32_t pal(PaletteId id)
{
  return PALETTE[id].device;
}

// device = design for every entry, gamma = 100 (the gamma register write is up to the caller).
void palette_reset();

// One serial line: "renk: gamma=NN; Zemin=#RRGGBB;..." (device values, ASCII names).
void palette_print();
