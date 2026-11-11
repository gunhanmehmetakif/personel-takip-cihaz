# Personel Takip Cihazı

Mağaza girişindeki dokunmatik ekranlı kart okuyucu (Guition JC4827W543 + PN532). Personel kart okutur ya da QR'ı
telefonla tarar; giriş/çıkış Kodbox paneline WebSocket ile gider. Bu repo **cihaz yazılımını**, cihaz ↔ sunucu
**sözleşmesini** ve geliştirme için **sahte sunucuyu** içerir. Panel ayrı proje: `C:\Users\MehmetAkif\projeler\kodbox_entegre`
(`kodbox-entegre` tireli olan eskidir, kullanılmaz; eski sistemden veri/kod alınmaz).

Oturum başında oku: `docs/DURUM.md` (güncel durum, sıradaki işler, bilinen sorunlar), `docs/PLAN.md` (onaylı adımlar), `docs/PRD.md` (kararlar),
`docs/cihaz-api-sozlesmesi.md` (sözleşme; cihaz da sahte sunucu da buna uyar, çelişkide sözleşme kazanır),
`docs/BULGULAR.md` (iddialar ve doğrulama durumu; "doğrulanmadı" olana dayanarak karar verilmez).

## Klasörler

| Yol | İçerik |
|---|---|
| `docs/` | PRD, DURUM, sözleşme v3, `PANEL-DEVIR.md` (panel projesine devir) |
| `firmware/cihaz/` | Gerçek cihaz yazılımı (PlatformIO, ortamlar `dev` / `release`); `icons/` tasarım SVG → A8 (`node extract_icons.mjs`, `make_icons.mjs`), `fonts/build_fonts.ps1` |
| `firmware/cihaz/assets/` | Doğum günü şarkısı MP3 (telifli, `.gitignore`'da, repoya girmez); `tone_clips.h` `CLIP_SARKI` buradan üretilir (`README.txt`) |
| `firmware/tests/kuyruk-guc-testi/` | Kuyruk güç kesintisi testi (eski platform, `espressif32@7.1.0`) |
| `firmware/tests/ds3231-testi/` | Bağımsız DS3231 hız testi (tarihî; saat modülü 0.4.0 ile tasarımdan çıktı) |
| `firmware/tests/ses-testi/` | Ses dinleme testi (MAX98357A; seri tuşlarla bip ve konuşma kayıtları, `v N` ses seviyesi); cihazdaki kayıtlar `firmware/cihaz/src/tone_clips.h` |
| `firmware/tests/web-yukleme/` | Tarayıcıdan USB yükleme testi (ESP Web Tools 10.4.0; `kopyala.ps1`, `node serve.mjs`, localhost:8090) |
| `firmware/tests/ekran-testi/` | Ekran testleri (fontlar, ikon yolları, klavye, QR, panel register'ı seri komutla; `src/fonts/*.c` üretilir: `assets/build_fonts.ps1`) |
| `tools/mock-server/` | Sahte sunucu (Node.js 22 + `ws`): `npm start`, `npm run sim`, `npm test` |

## Mimari (özet)

- **Donanım:** ESP32-S3 N4R8 (4 MB flash, 8 MB PSRAM), NV3041A 480×272 QSPI, GT911 dokunmatik (Wire: IO8/IO4).
  `Wire1` (IO17/IO18, 100 kHz): PN532 `0x24` (saat modülü yok, kodu silindi; karar 2026-11-11). Saat yalnız NTP /
  sunucu `welcome`'dan; saat öğrenilmeden ve personel listesi en az bir kez inmeden kart kabul edilmez (saatsiz kayıt yok). Ses MAX98357A
  (IO9/IO14/IO16, P1 5V); kart üstü NS4168 pinleri IO2/41/42 açılışta OUTPUT LOW. Ayrıntı: PRD §4,
  `C:\Users\MehmetAkif\claude\JC4827W543\CLAUDE.md`.
- **Ekran kodu:** `ui.cpp` (bekleme, sonuç, tanımlama, bilgi), `ui_setup.cpp` (kurulum), `ui_admin.cpp` + `admin_glue.cpp`
  (uzun basma, PIN, menü), `qr.cpp`, `ui_screens` (bekleme kalıcı, diğerleri kur/sil; enum sırası = z sırası), metinler
  `ui_text*.h` (X-makro; yeni metinden sonra `build_fonts.ps1`), renkler `ui_palette.h`, `dev` vitrini `ui_showcase.cpp`.
  Panele itme canvas'sız bölge (LVGL swap + `writeBytes`, B44).
- **Panel düzeltmesi:** `board.cpp` Arduino_GFX init'inden sonra NV3041A 0x65=0x01 + üretici gamma yazar (dalgalanma, B41).
- **Platform:** pioarduino `55.03.312-1` (Arduino-ESP32 3.3.12 / IDF 5.5.5), LVGL 9.5.0, Arduino_GFX 1.6.9,
  `links2004/WebSockets` 2.7.3 projede yamalı kopya (`firmware/cihaz/lib/WebSockets`, yamalar `PATCHES.md`). Fontlar: Barlow / Barlow Semi Condensed (OFL), `fonts/build_fonts.ps1` ile
  `lv_font_conv@1.5.3` → `src/fonts/` (Montserrat'ta Türkçe yok).
- **Görevler:** LVGL yalnız çekirdek 1 / ana döngü. `nfc` görevi (çekirdek 0) `Wire1`'in tek sahibi. `net` görevi (çekirdek 0) WiFi / SNTP / eşleşme / WebSocket.
- **Kuyruk:** ham flash halkası (`queue` bölümü, 32 × 4 KB, 32 B kayıt, CRC16, "gönderildi" baytı 0xFF→0x00).
  Önce yaz, sonra gönder; silme yalnız boşta (`queue_maintain`). Bölüm tablosu `partitions.csv`: tek kopya `factory` 3,6875 MB (OTA yok) + `roster` 64 KB (personel listesi, iki kopya); sınır `platformio.ini` `board_upload.maximum_size`'ta elle (PlatformIO factory'den okuyamıyor).
- **v3 akışı (yerel öncelikli):** okutmada ad ve GİRİŞ/ÇIKIŞ listeden ve kalıcı günün sayımından (`attendance.cpp`,
  NVS `att`) anında gösterilir, kayıt kuyruğa yazılır, arkadan gönderilir; sunucu son sözü söyler (`today`/`dayState`).
  Durum raporu (`report`) bağlanınca ve 15 dk'da bir. Ayrıntı: sözleşme §2.6, §2.9, §2.11, §2.12.
- **Bağlantı:** tek kalıcı WebSocket (443, Bearer token); eşleştirme HTTPS. Uzaktan güncelleme yok: panelden USB ile tarayıcıdan yükleme (`firmware/tests/web-yukleme`). TLS her zaman sertifika
  paketiyle doğrulanır (paket `NULL` verilirse kütüphane sessizce doğrulamayı kapatır — paketi hep açıkça ver).
  Şifresiz `http`/`ws` yalnız `dev` derlemesinde ve yalnız özel IPv4 adreslerine.
- **Kurallar:** cihaz iş kararı vermez; kayıt personele bağlı (karta değil); rastgele UID (4 bayt, ilk bayt 0x08)
  cihazda reddedilir; kart verisinden yalnız UID okunur (PAN / son kullanma / ad asla okunmaz, gösterilmez, loglanmaz).

## Geliştirme kuralları

- **`pio` yalnız PowerShell'den çalıştırılır** (Git Bash'te Espressif kurulum aracı "MSys/Mingw is not supported"
  der, araç zinciri kurulmaz). Aynı anda iki `pio` süreci çalıştırma (`~/.platformio/penv` bozulur). İnternet yavaş
  ve kesintili olabilir; büyük indirmeleri agent'a verme.
- Derleme: `pio run -e dev` / `pio run -e release`; yükleme `-t upload` (COM11). Seri port 115200; açarken DTR/RTS
  cihazı sıfırlar.
- Sahte sunucu testleri her sözleşme değişikliğinde çalıştırılır (`npm test`).
- WiFi şifresi, token, `qrSecret` koda, loga, dokümana yazılmaz; WiFi şifresini kullanıcı kendisi girer. Panelin alan
  adı da repoya yazılmaz (varsayılan derlemede verilir).
- Kod ve yorumlar İngilizce (yorum seyrek); ekran metinleri Türkçe. Kutular fontun satır yüksekliğine göre
  boyutlanır (Türkçe İ noktası / Ş çengeli taşar). Barlow'da `→` yok.
- Genel çalışma kuralları (plan → onay → uygulama, commit yalnız onayla, gizli bilgi taraması, agent'lar commit
  atmaz, kodlama `gelistirici` agent'ına) kullanıcının global `CLAUDE.md`'sindedir.
