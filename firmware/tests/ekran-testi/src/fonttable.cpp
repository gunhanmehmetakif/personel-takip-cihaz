// Every generated font, referenced so the linker keeps them all (T3: flash cost of the full set).
#include "screens.h"
#include "fonts/fonts.h"
#include "icons/icons.h"

#define TXT(n) {#n, &lv_font_##n, true},
const FontEntry ALL_FONTS[] = {
  TXT(b400_12)
  TXT(b400_13)
  TXT(b400_14)
  TXT(b400_15)
  TXT(b400_16)
  TXT(b400_17)
  TXT(b400_18)
  TXT(b500_12)
  TXT(b500_13)
  TXT(b500_16)
  TXT(b500_18)
  TXT(b500_19)
  TXT(b500_20)
  TXT(b500_21)
  TXT(b600_13)
  TXT(b600_14)
  TXT(b600_15)
  TXT(b600_16)
  TXT(b600_17)
  TXT(b600_18)
  TXT(b600_20)
  TXT(b600_22)
  TXT(b600_23)
  TXT(b600_24)
  TXT(b600_26)
  TXT(b600_32)
  TXT(b600_36)
  TXT(b700_15)
  TXT(b700_16)
  TXT(b700_22)
  TXT(sc600_22)
  TXT(sc600_26)
  TXT(sc600_92)
  TXT(sc700_40)
  TXT(sc700_46)
  TXT(sc700_54)
  TXT(sc700_64)
  TXT(sc700_66)
  TXT(sc700_88)
  {"lucide_tik_44", &lv_font_lucide_tik_44, false},
  {"lucide_cikis_40", &lv_font_lucide_cikis_40, false},
  {"lucide_wifi_17", &lv_font_lucide_wifi_17, false},
};
const int ALL_FONTS_COUNT = sizeof(ALL_FONTS) / sizeof(ALL_FONTS[0]);
