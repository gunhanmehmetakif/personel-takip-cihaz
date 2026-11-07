# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-06. Kararlar: `docs/PRD.md` §8. Sözleşme: `docs/cihaz-api-sozlesmesi.md` (v0). İddialar:
`docs/BULGULAR.md`. Test düzeni: `docs/test-duzeni.md`. Eski ayrıntılar: `docs/arsiv/`. Panel: ayrı proje
`C:\Users\MehmetAkif\projeler\kodbox_entegre`. Ekran tasarımları: https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Fazlar

| Faz | Durum |
|---|---|
| Planlama, donanım, kuyruk testi (30/30), C0 sahte sunucu (57 test) | Bitti |
| C1 Adım A temel (Arduino 3.3.12 + LVGL 9.5) | Bitti, kartta doğrulandı |
| C1 Adım B ağ, eşleşme, WebSocket, okutma akışı | Bitti, kartta doğrulandı; kalan: uzun süreli bellek testi |
| Flash yeri açma (C2'den önce) | Sürüyor: fontlar (−70 KB) ve bölüm tablosu bitti, kartta doğrulandı; sırada LVGL |
| Testler T1-T9 | Bitti (B36-B43); ekran dalgalanması cihazda çözüldü (B41) |
| Plan (`docs/PLAN.md`, 2026-11-07) | Onaylandı; sırada Adım 0 tasarım tamamlama |
| C2 kurulum, C3 sonuç ekranları, C4 QR, C5 yönetim + sürüm uyarısı, C6 sözleşme v1 | Başlamadı; plan testlerden sonra |

Kartta doğrulananlar (ayrıntı `docs/arsiv/DURUM-2026-11-06.md`): eşleşme, hello/welcome, kart tanımlama, GİRİŞ/ÇIKIŞ,
çevrimdışı kuyruk, telefon UID reddi, "Cihazı bul", saatsiz okutma, ilk bağlantı kopması (B15/B16), `reboot`/`unpair`
(B17), Wire1 kurtarma (B22), 401 reddi (B23/B25), TLS doğrulama (B26). Flash %40,9 (1.608 / 3.932 kB; tek kopya `factory` 3,75 MB, queue 128 KB = 32 blok, B35/B39).
Denenmeyen: uzun süreli kararlılık (B28), sertifika ad uyuşmazlığı (gerçek panelle), "eşleşme gerekli" ekranı.
Kartta yeni bölüm tablolu `dev` yazılımı yüklü, sahte sunucuyla eşleşik.

## Sıradaki adımlar (`docs/PLAN.md`)

1. **Adım 0 tasarım tamamlama** (tasarım sayfası): eksik ekranlar PLAN'da listeli; kullanıcı onayı.
2. Adım 1 ortak altyapı → 2 C3 → 3 C2 → 4 C4 → 5 C5 → 6 dayanıklılık → 7 C6.
3. Küçük işler (uygun adımda): `nfc.cpp` "kurtarilamaz" logu yalnız değişince; B24; kapatma kodları C5'te (B3);
   sertifika ad uyuşmazlığı testi gerçek panelle. Flash artık sorun değil: LVGL budama ve sertifika paketi
   küçültme gerekmiyor (OTA yok, 2026-11-06).

## Açık konular

- Sözleşme v1 öncesi netleşecekler: sahte sunucu README "belirsiz" bölümü; cihaz seçimleri (canlı sonuç yalnız kuyruk
  boşken, eşleşmemişken okutma kuyruğa yazılmaz, `capabilities` `["nfc","audio"]`).
- İzinler (panel projesinde netleşecek).

## Bilinen sorunlar

- DS3231 arızalı (%3,2 hızlı): `USE_RTC=0`; saat alınmadan elektrik kesilirse okutmalar `timeUnknown`.
- Başlık fontları (`barlowsc_b_88/54/40`) yalnız bugünkü başlıkların harflerini taşır: yeni başlıkta harfler
  `fonts/build_fonts.ps1`'e (`$resultWord`, `$titles`) eklenip fontlar yeniden üretilmeli, yoksa harf boş çıkar.
  Tasarımdaki 40/46/64/66 px başlıklar ("Kart atandı", "Güncelleniyor", "%45") C3/C5'te üretilecek.
- WebSockets projede yamalı kopya (`lib/WebSockets/PATCHES.md`); sürüm yükseltirken yamalar yeniden uygulanır.
- Seri port resetinde PN532 SCL'yi tutabiliyor (B20): USB çıkar-tak.
- Barlow'da `→` yok; başlık fontlarında küçük harf yok; İ/Ş taşar, kutular satır yüksekliğine göre (88 px → 97 px).
- PN532 mesafesi 3.3V'ta birkaç cm. `pn532_test` yeni platformla derlenmiyor (dokunulmadı).
