# Cihaz ikonları

Tasarım ekranlarındaki ikonları LVGL 9.5 A8 resimlerine çevirir. Çıktı `../src/icons/` altına yazılır.

Kurulum: `npm ci` (Node 22).

1. `node extract_icons.mjs <tasarım klasörü>`: tasarım sayfasının `*.dc.html` dosyalarındaki satır içi `<svg>`'leri
   `svg/<ad>.svg` ve `icons.json` (boyut + çizgi kalınlığı varyantları, ekranlar) olarak çıkarır. QR ve ilerleme
   halkası ikon sayılmaz, atlanır.
2. `node make_icons.mjs`: her varyantı `@resvg/resvg-js` ile çizer; alfa kanalından `img_<ad>_<boyut>.c`
   (aynı boyutta farklı kalınlık varsa `_s<kalınlık*10>` eki), `icons.h` ve `icons_table.c` (vitrin tablosu) üretir.

Girdi: tasarım sayfasının dosyaları (Artifact read ile indirilir); repoda yoktur.
Ek çıktı: `preview/` (varyant başına PNG, git'e girmez). Üretilen dosyalar elle düzenlenmez.
