# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-07. Plan: `docs/PLAN.md`. Kararlar: `docs/PRD.md` §8. Sözleşme: `docs/cihaz-api-sozlesmesi.md`
(v0). İddialar: `docs/BULGULAR.md` (kapananlar `docs/arsiv/`). Test düzeni: `docs/test-duzeni.md`. Panel: ayrı proje
`C:\Users\MehmetAkif\projeler\kodbox_entegre`. Ekran tasarımları (35 ekran): https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Fazlar

| Faz | Durum |
|---|---|
| Planlama, donanım, kuyruk testi, C0 sahte sunucu, C1 Adım A + B | Bitti, kartta doğrulandı (kalan: uzun süreli bellek testi, B28) |
| Testler T1-T9 (`firmware/tests/web-yukleme`, `firmware/tests/ekran-testi`) | Bitti (B36-B43) |
| PLAN Adım 0 tasarım tamamlama | Bitti: 18 yeni ekran; kullanıcı "genel olarak güzel" (2026-11-07) |
| PLAN Adım 1 ortak altyapı | 1.1-1.6 yapıldı, kartta denendi (2026-11-07); kullanıcı testi + commit bekliyor |
| PLAN Adım 2-7 | Başlamadı |

2026-11-06/07 yapılanlar: başlık fontları daraltıldı; OTA kaldırıldı, güncelleme panelden USB ile (Chrome'dan yükleme
kartta çalıştı, eşleşme/WiFi/kuyruk korundu); bölüm tablosu tek kopya `factory` 3,75 MB (flash %40,9, 1.608 KB);
ekran dalgalanması çözüldü (NV3041A 0x65=01 + üretici gamma, `board.cpp`, B41); ikon yolu A8 resim; 39 font, klavye,
liste, WiFi tarama, QR (162 px), uzun basma ölçüldü (B42/B43). Kartta şu an cihaz yazılımı (`dev`) yüklü, sahte
sunucuyla eşleşik. Tüm iş commit'li.

## Sıradaki adımlar

1. **Adım 1 kapanışı:** kullanıcı testi (bekleme/giriş/çıkış aynı mı; seri `vitrin 1..3`) → commit. Yapılanlar: `src/ui_text.h` (X-makro, 61 metin, büyük fontların harfleri `fonts/build_fonts.ps1` ile buradan), 39 font (`b400_*`…`sc700_*`), ikon hattı `firmware/cihaz/icons/` (tasarımdan SVG → A8, 24 ikon / 33 resim, 29 KB), `src/ui_palette.h` (42 renk + 2 LEGACY), `ui_screens` (bekleme kalıcı, diğerleri kur/sil; 270 aç/kapa sızıntısız; sonuç ~3 ms), `dev` vitrin + açılışta eksik harf kontrolü (0 eksik), `tampon` komutu. Flash: release 1.636 KB (%41,6), dev 1.726 KB. Tampon 40 satır tek dahili kaldı (B44).
   Karar bekleyen: panele yalnız değişen bölgeyi itmek / canvas'sız DMA (kaydırma 12 kare/sn, itme 41 ms/kare).
2. Adım 2 C3 → 3 C2 → 4 C4 → 5 C5 → 6 dayanıklılık → 7 C6 (`docs/PLAN.md`).
3. Onay bekleyen öneri: yönetim PIN kuralları (PRD 2026-11-07). C5'te sözleşmeye PIN uzunluğu + USB'den sıfırlama.
4. Küçük işler: `nfc.cpp` "kurtarilamaz" logu yalnız değişince; B24; kapatma kodları C5'te (B3); sertifika ad
   uyuşmazlığı testi gerçek panelle; panel USB sayfasında yükleme sonrası port bırakma (B38).

## Açık konular

- Sözleşme v1 öncesi: sahte sunucu README "belirsiz" bölümü; `otaUpdate` çıkacak, sürüm alanı (`latestFw`) girecek;
  cihaz seçimleri (canlı sonuç yalnız kuyruk boşken, eşleşmemişken okutma kuyruğa yazılmaz, `capabilities`).
- İzinler (panel projesinde netleşecek).

## Bilinen sorunlar

- DS3231 arızalı (%3,2 hızlı): `USE_RTC=0`; saat alınmadan elektrik kesilirse okutmalar `timeUnknown`.
- Başlık fontları (`barlowsc_b_88/54/40`) yalnız bugünkü başlıkların harflerini taşır (Adım 1'de otomatikleşecek).
- WebSockets projede yamalı kopya (`lib/WebSockets/PATCHES.md`); sürüm yükseltirken yamalar yeniden uygulanır.
- PlatformIO factory'li tablodan sınırı okuyamıyor: `board_upload.maximum_size` elle (B39).
- Seri port resetinde PN532 SCL'yi tutabiliyor (B20): USB çıkar-tak.
- Barlow'da `→` yok; başlık fontlarında küçük harf yok; İ/Ş taşar, kutular satır yüksekliğine göre (88 px → 97 px).
- Agent'lar dosya yazarken string literal içindeki `\n`'yi gerçek satır sonuna çevirebiliyor: görevlere kontrol
  maddesi ekle, derlemeden önce tara.
- PN532 mesafesi 3.3V'ta birkaç cm. `pn532_test` yeni platformla derlenmiyor (dokunulmadı).
