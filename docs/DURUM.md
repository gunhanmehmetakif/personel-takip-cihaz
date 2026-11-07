# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-07. Plan: `docs/PLAN.md`. Kararlar: `docs/PRD.md` §8. Sözleşme: `docs/cihaz-api-sozlesmesi.md`
(v0). İddialar: `docs/BULGULAR.md` (kapananlar `docs/arsiv/`). Test düzeni: `docs/test-duzeni.md`. Panel: ayrı proje
`C:\Users\MehmetAkif\projeler\kodbox_entegre`. Ekran tasarımları (35 ekran): https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Fazlar

| Faz | Durum |
|---|---|
| Planlama, donanım, kuyruk, C0 sahte sunucu, C1, testler T1-T9, Adım 0 tasarım, Adım 1 altyapı | Bitti |
| Hızlandırma (canvas'sız bölge itme) | Bitti: kaydırma 12 → 19 kare/sn, itme 41 → 19 ms (B44). Eski yol `itme tam` (dev) |
| Adım 2 günlük ekranlar, 3 kurulum, 4 QR, 5 yönetim + bağlantılar | Kodlandı, derlendi, kartta açılış/sürüm/4409/4426 seri testle doğrulandı (2026-11-07). **Kullanıcının ekran testi bekliyor** |
| Sözleşme v1 + sahte sunucu | Bitti, `npm test` 65/65 |
| Adım 6 dayanıklılık | Kullanıcıyla yapılacak (24-48 saat, fiş çekme, WiFi kesme) |
| Adım 7 teslim | Sözleşme v1 bitti; panelde USB güncelleme sayfası panel projesinde (`kodbox_entegre`) |

Flash: release 1.970 KB (%50,1), dev 1.998 KB. Kartta `dev`, sahte sunucuyla eşleşik.

## Sıradaki adımlar

1. Kullanıcı ekran testi (son mesajdaki liste): bekleme, kart okutma, kurulum baştan, QR + telefon, uzun basma + PIN + menü, sürüm uyarıları. Bulunan sorunlar düzeltilir.
2. Adım 6 dayanıklılık: 24-48 saat prizde; fiş çekme (kuyruk), WiFi kesme; `mem` ile bellek izleme.
3. Panel projesi: USB güncelleme sayfası (yükleme bitince port bırak, B38), PIN sıfırlama, `firmware {latest,min}` ve `adminPin.length` alanları.
4. Küçük işler: PIN ekranındaki "Gir" tuşu işlevsiz (otomatik kontrol); klavyede Sil/Shift metin (ikon değil); `nfc.cpp` "kurtarilamaz" logu; B24; sertifika ad uyuşmazlığı testi gerçek panelle.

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
