# ekran-testi varlıkları

Font ve ikon C dosyalarını üreten araçlar. Çıktılar `../src/fonts/` ve `../src/icons/` altına gider.

- Fontlar: `lv_font_conv@1.5.3` (npx), Barlow / Barlow Semi Condensed (OFL, `ttf/`), 4 bpp, sıkıştırmasız, 39 font.
- İkonlar: `lucide-static@1.70.0` (SVG kaynağı + `lucide.ttf`), `@resvg/resvg-js@2.6.2` (SVG -> PNG).
- LVGL görüntü dönüşümü: `cihaz/.pio/libdeps/dev/lvgl/scripts/LVGLImage.py` (A8, C dizisi), `.venv` içinde `pypng==0.20220715.0`, `lz4==4.4.5`.
- Üç ikon yolu: B = `img_<ad>.c` (A8 resim), A = `lv_font_lucide_<ad>_<px>.c` + `ICON_LUCIDE_*`, C = `svg_<ad>.h` (lv_svg).

Yeniden üretme (assets/ içinde, PowerShell):

    npm install
    python -m venv .venv; .venv\Scripts\python -m pip install pypng==0.20220715.0 lz4==4.4.5
    powershell -File build_fonts.ps1      # src/fonts/*.c, fonts.h, font-sizes.txt
    node make_icons.mjs                   # PNG, img_*.c, Lucide fontları, svg_*.h, icons.h

Not: `LVGLImage.py` cihaz projesinin `.pio` klasörüne bağlıdır; önce `cihaz` içinde `pio run -e dev` ile libdeps inmiş olmalı.
`font-sizes.txt` C kaynak boyutudur, flash boyutu değildir.
