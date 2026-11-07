# PLAN — Personel Takip Cihazı

Onay: 2026-11-07 (kullanıcı). Dayanak: T1-T9 test ölçümleri (BULGULAR B36-B43). Her adım kendi commit'iyle kapanır;
adım sonunda flash ve hız ölçülüp DURUM'a yazılır.

## Ölçülmüş temel

| Konu | Ölçüm |
|---|---|
| Flash | 1.608 / 3.932 KB (%41), tek kopya `factory`, güncelleme USB ile (OTA yok) |
| Fontlar | Tasarımın 39 boyutu, büyük başlıklar kısılmış: ~360 KB (bugünkülere göre +~250 KB) |
| İkonlar | Tasarım SVG'sinden A8 resim, ~1 KB/ikon, 12 ikon 34 ms |
| Klavye + liste + QR + uzun basma | ~30 KB |
| Tahmini son hal | ~2,0 MB (%52) |
| Hız | Ekran çizimi 32-42 ms; tuş→ekran ~106 ms; liste kaydırma 15 kare/sn; WiFi tarama 2,9 s; QR üretim+çizim ~91 ms |
| Panel | 0x65=01 + üretici gamma: dalgalanma yok (B41) |

## Roller

- Personel (günde birkaç kez): kartı yaklaştırır, sonuç < 1 sn; dokunmaz. Varsayılan ekran: bekleme.
- Yönetici (nadiren): 3 sn basılı tutma + PIN → menü. Kart tanımlama panelden başlar.
- Kurulumcu (bir kez): WiFi seç, şifre, 8 haneli kod (~2 dk). Güncelleme: cihazı bilgisayara takıp panelden.

## Adımlar

| Adım | İçerik | Kullanıcı testi |
|---|---|---|
| 0. Tasarım tamamlama | Eksikler: PIN, onay penceresi, sunucu adresi, klavye 123 katmanı, kurulum hataları (şifre yanlış, kod geçersiz/süresi dolmuş, sunucuya ulaşılamadı), PERSONEL PASİF, BU KART KULLANILAMAZ, KUYRUK DOLU, KAYIT HATASI, EŞLEŞME YOK, BEN BURADAYIM, Güncelleme gerekli, "Güncelleme var" uyarısı, çevrimdışı bulanık QR. "Güncelleniyor" kalkar, Bakım kalır. Bekleme sağ sütunu dengelenir | Tasarım sayfasında onay |
| 1. Ortak altyapı | Sabit metinler tek dosyada; büyük fontların harfleri oradan otomatik; ikon hattı (SVG→A8); palet; ekran geçişleri; çizim tamponu büyütme ölçümü (kaydırma hızı) | Ekranlara bakmak |
| 2. C3 günlük ekranlar | Bekleme (QR'sız), Giriş, Çıkış, Kaydedildi, tüm sonuç/hata ekranları, kart tanımlama/çakışma/atandı, Cihazı bul — tasarıma birebir | Kart okutma; sahte sunucudan hata durumları |
| 3. C2 kurulum | Açılış adımları, WiFi listesi + tarama, Türkçe klavye, eşleştirme tuş takımı, sunucu adresi, hata ekranları; seri kurulum yalnız geliştirmede | Ayarları silinmiş cihazı ekrandan kurmak |
| 4. C4 QR | HMAC-SHA256 QR (162 px, 20 sn), çevrimdışı sabit bulanık resim, `capabilities` + `qr`, checkin akışı | Telefonla giriş |
| 5. C5 yönetim | Uzun basma + PIN, menü (bilgi, parlaklık, ses, WiFi değiştir, sunucu adresi, yeniden başlat, eşleşmeyi kaldır + onay), sürüm + "Güncelleme var" (sözleşme alanı + sahte sunucu + testler), kapatma kodları 4409/4426 (B3), Bakım ekranı | Menüyü baştan sona kullanmak |
| 6. Dayanıklılık | 24-48 saat, elektrik kesme, WiFi kesintisi, kuyruk dolma, bellek izleme | Cihazı prizde bırakmak, fişi çekmek |
| 7. C6 teslim | Sözleşme v1 (`otaUpdate` çıkar, sürüm alanı girer); panelde USB güncelleme sayfası (yükleme bitince port bırakılır) | Panelden güncelleme |

## Adım 1 alt adımları (onay 2026-11-07)

Dayanak: tasarım envanteri (35 ekran → 39 font, 7 büyük SC font, 22 ikon / ~33 boyut, 42 renk).

| # | İş | Dosyalar |
|---|---|---|
| 1.1 | `src/ui_text.h` (X-makro: ad, font, metin); `build_fonts.ps1` 39 font, büyük SC fontların harfleri ui_text.h'den + rakamlar; ui.cpp/session.cpp metinleri ve font adları | `fonts/`, `src/fonts/`, `src/ui_text.h`, `ui.cpp`, `session.cpp`, `include/lv_conf.h` |
| 1.2 | İkon hattı: tasarımdan SVG çıkarma + Node/resvg ile A8 C dizisi; WiFi 4 katman | `icons/`, `src/icons/` |
| 1.3 | Palet `src/ui_palette.h` (tasarım hex'leri) | `ui_palette.h`, `ui.cpp` |
| 1.4 | Ekran yöneticisi: bekleme kalıcı, diğerleri kur/sil, animasyonsuz; bellek ölçümü | `ui.cpp`, `ui.h` |
| 1.5 | `dev` vitrini (ikonlar, başlıklar, kaydırma + kare/sn) + açılışta eksik harf kontrolü | yeni `ui_showcase.cpp`, `cli.cpp` |
| 1.6 | Çizim tamponu 40/68/136 satır × tek/çift ölçümü, seçilen değer | `board.cpp` |
| 1.7 | dev/release derleme, flash + hız DURUM'a | — |
