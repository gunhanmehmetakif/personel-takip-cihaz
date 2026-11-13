# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-11 (v3 yeniden kurgu, 0.4.0).
`docs/cihaz-api-sozlesmesi.md` (**v3**). İddialar: `docs/BULGULAR.md`. Test düzeni: `docs/test-duzeni.md`. Panel devri:
`docs/PANEL-DEVIR.md`. Ekran tasarımları: https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Fazlar

| Faz | Durum |
|---|---|
| Planlama, donanım, kuyruk, C0, C1, testler T1-T9, Adım 0 tasarım, Adım 1 altyapı | Bitti |
| Hızlı ekran itme (canvas'sız bölge) | Bitti: kaydırma 12 → 19 kare/sn (B44); eski yol dev'de `itme tam` |
| Adım 2 günlük ekranlar, 3 kurulum, 4 QR, 5 yönetim (+ cihazı sıfırla) | Bitti. Kullanıcı kartta denedi: kart, QR, kurulum baştan, düzeltmeler (İ/Ş, saat ortalı) |
| Sözleşme v1 + v2 (`localRoster`, `birthday`) + sahte sunucu | Bitti, `npm test` 75/75 |
| Doğum günü kutlaması | Bitti, kartta çalıştı (2026-11-11) |
| Adım 6 dayanıklılık | Yapılmadı (kullanıcıyla) |
| Adım 7 teslim | Sözleşme v1 bitti; panel tarafı panel projesine devredildi (`docs/PANEL-DEVIR.md`) |

Sürüm 0.2.1 (yapımcı satırı: açılış, yönetim menüsü, yükleme sayfası). Flash: release ~1.97 MB (%50), dev ~2.0 MB.
Kartta 0.2.0 dev; 0.2.1 `firmware/tests/web-yukleme/bin`'de hazır. **Tarayıcıdan 0.2.1 yükleme testi sonucu
alınmadı** (kullanıcı yapacaktı: "Güncelleme var" görünmeli, yükleme sonrası kaybolmalı, eşleşme korunmalı).

Ses (2026-11-11, kartta dev ile denendi, sesler iyi): kart okununca bip, GİRİŞ "Hoş geldin", ÇIKIŞ "Güle güle", tanımsız kart "kimsin sen"
(ekran 5 sn), diğer hatalar bip (`tone.cpp`, `tone_clips.h`; seri `i`/`o`/`t`/`e`/`k`). "kimsin sen" kartta yüklü, **kulakla denenmedi**. Denemeler `firmware/tests/ses-testi`.

Doğum günü (2026-11-11, sürüm 0.3.0, kartta dev ile sahte sunucuda çalıştı): günün ilk girişinde 13,5 sn kutlama
ekranı + şarkı (PLAN son bölüm, PRD §8). Personel listesi artık cihaza bağlı (`localRoster`). Flash dev %63,2,
release %62,4 (şarkı ~425 KB). Seri `ui demo dogumgunu`, `bday`, `bday stop`. Evre zamanları `ui.cpp` `BDAY_*`.

Seri komutlar (dev): `mem`, `ui open|close <ekran>`, `ui demo <durum>`, `vitrin [1-3]`, `tampon <satır> <1|2>`,
`itme tam|bolge`, `admin ac|pin|menu|onay|sifirla`, `status`. Sahte sunucu kancaları: `POST /admin/api/firmware
{latest,min}`, `POST /admin/api/faults {close4409|close4426}`.

## Sıradaki adımlar

**Devam eden iş (2026-11-13, commit edilmedi): kart okuyucu dayanıklılığı + olay günlüğü.** Sebep: PN532 SCL'yi
tutup kilitleniyordu (B48). Yapılan: RSTPDN → IO7 (P3-2) lehimlendi, sürücü NXP notuna uyduruldu (B49), açılışta ve
arızada donanım reseti; 30/30 + 20/20 fişsiz yeniden başlatma temiz (B50). Ekranda "Kart okuyucu çalışmıyor" uyarısı,
tanımlama beklemesi 5 sn, önceki reset sebebi, kalıcı olay günlüğü (`evlog.*`, sözleşme §2.13 `events`, sahte
sunucuya ulaştı, `npm test` 100/100), yönetimde "Teşhis" sayfası (**kartta kullanıcı denemedi**), seri `olay`, `nfc kur`.
Kartta bu sürümün dev derlemesi yüklü (sürüm numarası hâlâ 0.4.0). IRQ teli (IO6, P3-1) çalışıyor (20/20 açılış
IRQ modunda); **IRQ modunda kart okutma kullanıcıyla denenmedi**. Açık: açılışta ara sıra bir kez `listA hata` → kendiliğinden toparlanma (sebep bilinmiyor);
kuyruk bulguları planlandı: **`PLAN.md` "Kuyruk güvenliği" (D1–D4 kullanıcı onayı bekliyor, sonraki oturumda
uygulanacak)**; sürüm 0.5.0 + commit.

**Devam eden iş (2026-11-11, onaylı): v3 yeniden kurgu, sürüm 0.4.0** (PLAN "v3 yeniden kurgu", PRD §6.4/§8, sözleşme v3).
Dalga 1-2 bitti: yerel sonuç (listeden anında ad + yön), saat + liste kabul şartı, saat modülü kodu silindi,
liste ayrı `roster` bölümünde (50 kişi, parçalı), kalıcı günün sayımı (`attendance.*`), dayState/today,
durum raporu v3 (15 dk), `report` komutu. dev %64, release %63,2 derlendi; `npm test` 94/94; kartta 0.4.0 dev
yüklü (yeni bölüm tablosu yazıldı, eşleşme korundu), sahte sunucuya bağlandı, liste + dayState geldi. **Kullanıcı kart testi iyi (2026-11-11)**; commit edildi.
Sıradaki: gerçek sunucu (panel projesi) ile çalıştırma.

1. Gerçek sunucuyla deneme: panel sözleşme v3'ü (`localResult`) uygulamalı; uygulamazsa cihaz liste beklemede kalır.
2. 0.4.0'ı `web-yukleme`'ye kopyala, tarayıcıdan yükleme testi ("Cihazı sil" kutusu boş).
3. Panel devri: `PANEL-DEVIR.md`'ye v3 (liste sürümü, parçalı liste, dayState/today, report v3 uyarıları, tanımsız okutmalar).
4. Adım 6 dayanıklılık; küçük işler: PIN "Gir" tuşu, klavye Sil/Shift, `pal::SAVED_*` ve `sc700_66` kullanılmıyorsa kaldır.

## Açık konular

- Sözleşme §5: PIN sıfırlama yöntemi, `adminPin` yoksa davranış (şu an PIN'siz menü), `firmware` kapsamı, kuyruk hızı.

## Bilinen sorunlar

- Saat modülü yok: elektrik + internet birlikte giderse internet dönene kadar okutma alınmaz (karar A).
- Seri port resetinde PN532 SCL'yi tutabiliyor (B20): USB çıkar-tak.
- WebSockets projede yamalı kopya (`lib/WebSockets/PATCHES.md`, kapanış kodu yaması dahil).
- PlatformIO factory'li tablodan sınırı okuyamıyor: `board_upload.maximum_size` elle (B39).
- Agent'lar string literal içindeki `\n`'yi gerçek satır sonuna çevirebiliyor: derlemeden önce tara. PowerShell 5.1
  `Set-Content -Encoding UTF8` BOM ekler; Python düzenlemeleri Bash heredoc'ta Türkçe/ters bölüyü bozuyor (dosyaya yaz).
- Yeni metin eklenince `fonts/build_fonts.ps1` çalıştırılmalı (büyük fontlar yalnız `ui_text*.h` harflerini taşır).
