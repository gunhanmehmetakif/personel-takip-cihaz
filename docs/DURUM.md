# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-07 (oturum kapanışı). Plan: `docs/PLAN.md`. Kararlar: `docs/PRD.md` §8. Sözleşme:
`docs/cihaz-api-sozlesmesi.md` (**v1**). İddialar: `docs/BULGULAR.md`. Test düzeni: `docs/test-duzeni.md`. Panel devri:
`docs/PANEL-DEVIR.md`. Ekran tasarımları: https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Fazlar

| Faz | Durum |
|---|---|
| Planlama, donanım, kuyruk, C0, C1, testler T1-T9, Adım 0 tasarım, Adım 1 altyapı | Bitti |
| Hızlı ekran itme (canvas'sız bölge) | Bitti: kaydırma 12 → 19 kare/sn (B44); eski yol dev'de `itme tam` |
| Adım 2 günlük ekranlar, 3 kurulum, 4 QR, 5 yönetim (+ cihazı sıfırla) | Bitti. Kullanıcı kartta denedi: kart, QR, kurulum baştan, düzeltmeler (İ/Ş, saat ortalı) |
| Sözleşme v1 + sahte sunucu | Bitti, `npm test` 65/65 |
| Adım 6 dayanıklılık | Yapılmadı (kullanıcıyla) |
| Adım 7 teslim | Sözleşme v1 bitti; panel tarafı panel projesine devredildi (`docs/PANEL-DEVIR.md`) |

Sürüm 0.2.1 (yapımcı satırı: açılış, yönetim menüsü, yükleme sayfası). Flash: release ~1.97 MB (%50), dev ~2.0 MB.
Kartta 0.2.0 dev; 0.2.1 `firmware/tests/web-yukleme/bin`'de hazır. **Tarayıcıdan 0.2.1 yükleme testi sonucu
alınmadı** (kullanıcı yapacaktı: "Güncelleme var" görünmeli, yükleme sonrası kaybolmalı, eşleşme korunmalı).

Seri komutlar (dev): `mem`, `ui open|close <ekran>`, `ui demo <durum>`, `vitrin [1-3]`, `tampon <satır> <1|2>`,
`itme tam|bolge`, `admin ac|pin|menu|onay|sifirla`, `status`. Sahte sunucu kancaları: `POST /admin/api/firmware
{latest,min}`, `POST /admin/api/faults {close4409|close4426}`.

## Sıradaki adımlar

1. 0.2.1 USB yükleme testinin sonucunu kullanıcıya sor (yoksa: `node firmware/tests/web-yukleme/serve.mjs`,
   sahte sunucu `npm start`, Chrome'da localhost:8090).
2. Adım 6 dayanıklılık: 24-48 saat prizde; fiş çekme (kuyruk sağlam mı), WiFi kesme; arada `mem`.
3. Panel projesi (`kodbox_entegre`, ayrı oturum): `docs/PANEL-DEVIR.md`'ye göre. Sözleşme değişirse önce burada
   sözleşme + sahte sunucu + testler.
4. Küçük işler: PIN ekranında "Gir" tuşu işlevsiz (otomatik kontrol); klavyede Sil/Shift metin (ikon değil); kurulumda
   http/https ipucu (kullanıcıya soruldu, cevap yok); `nfc.cpp` "kurtarilamaz" logu; B24; sertifika ad testi gerçek panelle.

## Açık konular

- Sözleşme §5: PIN sıfırlama yöntemi, `adminPin` yoksa davranış (şu an PIN'siz menü), `firmware` kapsamı, kuyruk hızı.

## Bilinen sorunlar

- DS3231 arızalı (%3,2 hızlı): `USE_RTC=0`; saat alınmadan elektrik kesilirse okutmalar `timeUnknown`.
- Seri port resetinde PN532 SCL'yi tutabiliyor (B20): USB çıkar-tak.
- WebSockets projede yamalı kopya (`lib/WebSockets/PATCHES.md`, kapanış kodu yaması dahil).
- PlatformIO factory'li tablodan sınırı okuyamıyor: `board_upload.maximum_size` elle (B39).
- Agent'lar string literal içindeki `\n`'yi gerçek satır sonuna çevirebiliyor: derlemeden önce tara. PowerShell 5.1
  `Set-Content -Encoding UTF8` BOM ekler; Python düzenlemeleri Bash heredoc'ta Türkçe/ters bölüyü bozuyor (dosyaya yaz).
- Yeni metin eklenince `fonts/build_fonts.ps1` çalıştırılmalı (büyük fontlar yalnız `ui_text*.h` harflerini taşır).
