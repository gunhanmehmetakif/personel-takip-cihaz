# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-06

Kararlar ve gerekçeleri: `docs/PRD.md` (§8 karar kaydı). Cihaz ↔ sunucu sözleşmesi: `docs/cihaz-api-sozlesmesi.md` (v0).
İddialar ve doğrulama durumu: `docs/BULGULAR.md` (aşağıdaki tahminler orada "doğrulanmadı" olarak kayıtlı).
Çalışma düzeni (2026-11-06 kullanıcı kararı): `proje-yonetimi` skill'i. Araştırma ve iş Sonnet agent'larında, her agent
tek konuya bakar; dış bilgiye dayanan kararlardan önce web araştırması yapılır.
Panel tarafı ayrı proje: `C:\Users\MehmetAkif\projeler\kodbox_entegre` (genel PRD: `docs/personel-takip-prd.md`,
ayrıntılı planı orada yapılacak). Ekran tasarımları (18 ekran): https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Fazlar

| Faz | Durum |
|---|---|
| Planlama, PRD, sözleşme v0, ekran tasarımları | Bitti |
| Donanım kurulumu (`C:\Users\MehmetAkif\claude\pn532_test` ile) | Bitti — kablolama PRD §4 |
| Çevrimdışı kuyruk: ham flash halkası + güç kesintisi testi (30/30) | Bitti — `firmware/tests/kuyruk-guc-testi` |
| C0 sahte sunucu `tools/mock-server` (57 sözleşme testi) | Bitti |
| C1 Adım A: yeni temel (Arduino 3.3.12 + LVGL 9.5), sürücüler, Türkçe fontlar | Bitti, kartta doğrulandı |
| C1 Adım B: ağ, eşleşme, WebSocket oturumu, okutma akışı | Büyük ölçüde bitti, commit'li (`6a213db`); kalanlar aşağıda |
| C2 kurulum sihirbazı (ekrandan WiFi + eşleştirme) | Başlamadı |
| C3 sonuç ekranlarının tasarıma göre son hali | Başlamadı (Adım B'de basit sürümü var) |
| C4 QR, C5 yönetim menüsü + uzaktan güncelleme, C6 sözleşme v1 → panel | Başlamadı |

Commit'ler: `930e53f` (plan + kuyruk testi), `abf8c54` (C0), `d57fe1b` (C1 Adım A), `6a213db` (C1 Adım B + DS3231
kapatma).

## Yarım kalan iş: C1 Adım B kalanları (`firmware/cihaz`)

Kod: `net` (çekirdek 0'da WiFi/SNTP/eşleşme/WebSocket görevi), `session` (protokol, önce-yaz okutma akışı, kuyruk
boşaltma, komutlar, report), `ui` (durum çubuğu, saat, sonuç ekranları, tanımlama ekranı), `cli` (seri komutlar),
`settings` (NVS `cfg`), `timekeeper` (NTP / sunucu saati; DS3231 `USE_RTC=0` ile kapalı), `url` (düz metin kuralı),
`version.h` (0.2.0). Ayrıca `firmware/tests/ds3231-testi` (bağımsız RTC hız testi, RTClib 2.1.4).
`platformio.ini`: `dev` (yerel ağda şifresiz izinli, `DEV_ALLOW_PLAINTEXT_LAN`) ve `release` (yalnız TLS) ortamları.
Kütüphane: `links2004/WebSockets@2.7.3`. Flash %91,4 (1.677 KB / 1.835 KB), statik RAM 78 KB.

**Kartta sahte sunucuyla doğrulanan (2026-11-06, kullanıcı test etti):** eşleşme, bağlanma + hello/welcome, NTP ve
DS3231'e yazma, kart tanımlama (atandı / başkasının kartı çakışması / tanımsız kart), GİRİŞ / ÇIKIŞ, çevrimdışıyken
"KAYDEDİLDİ" + bağlanınca kuyruğun sırayla boşalması, telefon (rastgele UID) reddi, "Cihazı bul" ekranı.

**2026-11-06 (ikinci oturum), kartta doğrulanan:** "Cihazı bul" 5 bip (ses sorunu hoparlör bağlantısıydı); DS3231
kapatıldı (`USE_RTC=0`, modül %3,2 hızlı, BULGULAR B11/B12; bağımsız test `firmware/tests/ds3231-testi`); saatsiz
okutma açılış süresinden doğru hesaplanıyor, saat bilinirken çevrimdışı okutma doğru, saat alınmadan yeniden açılışta
`timeUnknown` → `rejected` (B14).

**2026-11-06 (üçüncü oturum):** açılışta ilk bağlantının kopması (B15) giderildi: sebep kütüphanenin heartbeat
başlangıç hatası (B16), `net.cpp` `Wsc::heartbeatArm` bağlantı kurulunca zamanlayıcıyı baştan başlatıyor. Kartta 5
yeniden başlatmada bağlantı hep ilk denemede kaldı (10-15 sn aralığı dahil). Kapatma kodları (B3) C5'e ertelendi (PRD §8).

**2026-11-06 (üçüncü oturum, devam):** kartta denendi: sunucu `reboot` ve `unpair` komutları + seri `pair` ile yeniden
eşleşme çalışıyor (B17). Yeniden başlatmada ara sıra kilitlenen `Wire1` için `nfc.cpp`'ye açılışta / PN532 kaybolunca
9 darbe + STOP kurtarması eklendi; uzaktan yeniden başlatma 15/15 başarılı, 2'sinde kurtarma devreye girdi (B22).
Seri port (RTS/EN) resetinde PN532 SCL'yi kalıcı tutabiliyor, yalnız güç kesintisi kurtarıyor (B20; geliştirmede
olur, sahada yalnız RST düğmesi). **401 reddi hâlâ tanınmıyor** (B18/B21): sebep kütüphane, düzeltme bekliyor.

**Henüz denenmeyen:** `wsstest` ile wss + sertifika paketi (ve kötü sertifikada temiz hata), "Eşleşmeyi kaldır",
"Yeniden başlat", 401 ile reddetme, uzun süreli kararlılık (bellek sızıntısı).

**Test düzeni (bu bilgisayarda):**
- Cihaz bilgisayarın paylaştığı WiFi'de (Windows mobil erişim noktası): cihaz `192.168.137.x`, bilgisayar
  `192.168.137.1`. Cihazdaki sunucu adresi `http://192.168.137.1:8080`. Cihaz ana ağa bağlanamıyor (kullanıcı bildirdi).
- Sahte sunucu: `tools/mock-server` içinde `npm start`, yönetim sayfası `http://localhost:8080/yonetim`.
  Eşleştirme kodu: sayfadan "Kod üret" ya da `POST /admin/api/pair-code`; cihaza seri porttan `pair <kod>`.
- WiFi şifresi seri porttan girilir (C2'ye kadar). Şifreyi kullanıcı kendisi girer; gizli girişli küçük Python
  betiği kullanıldı (oturum geçici klasöründeydi, gerekirse yeniden yazılır: `wifi <ssid>` gönder, cihaz şifreyi
  sonraki satırda bekler). Diğer seri komutlar: `server <url>`, `pair`, `unpair`, `status`, `wsstest <wss url>`,
  `a` (kuyruğu tümüyle onayla).
- Seri port açılırken DTR/RTS cihazı yeniden başlatır; okuma betiklerinde `dtr=False, rts=False` kullan.
- Sahte sunucu verisi (cihaz bununla eşleşik): `C:\Users\MEHMET~2\AppData\Local\Temp\claude\63071d244973b159\dfe96c8e-93a1-41cf-a06f-dea8d17c6f7e\scratchpad\mock-data-cihaz.json`.
  Başlatma (PowerShell, `tools/mock-server` içinde): `$env:DATA_FILE = "<bu yol>"; npm start`. Dosya yoksa yeni
  veriyle başlat ve cihazı `pair` ile yeniden eşleştir.
- Bu oturumun klasöründe (`...\87d734a1-89ed-4f1d-bf23-6f4fb23de58d\scratchpad`): `mock-data-cihaz.json` (önceki
  dosyanın kopyası, cihaz bununla eşleşik), `serlog.py`, `resettest.py` (kartı seri porttan N kez yeniden başlatıp
  log toplar: `python -I resettest.py COM11 <dosya> <tur> <sn>`; RTS'den sonra DTR de yazılmalı, yoksa reset olmaz).
- Önceki oturum klasöründe yardımcı betikler (geçici, repoda değil): `serlog.py` (port kopunca yeniden bağlanan seri log:
  `python -I serlog.py COM11 <dosya> <sn>`), `rtctest.py` + `rtcan.py` (DS3231 hız ölçümü, `ds3231-testi` ile).
- Kartta şu an cihaz yazılımı (`dev`, `USE_RTC=0`) yüklü. `ds3231-testi` yüklenirse sonra cihaz yazılımı yeniden
  yüklenmeli (`pio run -e dev -t upload`); bölüm tablosu aynı olduğu için NVS/eşleşme/kuyruk korunuyor.

## Sıradaki adımlar (sırayla)

1. **Adım B kalanı:** B1, B2, B15 kapandı. B15 düzeltmesi + doküman commit'i kullanıcı onayı bekliyor olabilir
   (`git status`). Sonra: **401 düzeltmesi** (B21: kütüphaneyi `lib/` altına al,
   `clientIsConnected`'da `available()==0` şartı; DISCONNECTED'da fazladan bağlantıyı önle; aynı adımda B3 close kodu
   da düşünülebilir) → kartta 401 testi. Ardından `wsstest` (internete çıkış izni gerekli) ve uzun süreli bellek testi.
   Küçük iş: `nfc.cpp` "kurtarilamaz" logu yalnız değişince basılsın.
2. **Flash yeri (%91,4 dolu, 157 KB boş) — C2'den önce çözülmeli:** önce `esp-idf-size` ile neyin yer kapladığını
   ölç; sonra sertifika paketini yalnız Let's Encrypt köklerine (ISRG Root X1/X2) indir, fontları sıkıştır
   (`LV_USE_FONT_COMPRESSED`), gerekirse bölüm tablosunu yeniden dengele. Plan kullanıcıya sunulup onaylanacak.
3. **Kapatma kodları (C5'e ertelendi, karar 2026-11-06):** `arduinoWebSockets` gelen close kodunu uygulamaya iletmiyor → 4409/4426 ayırt edilemiyor
   (şimdilik "10 sn'den kısa oturumdan sonra 30 sn bekle"). Doğru çözüm: kütüphaneyi `lib/` altına alıp `WSop_close`
   dalında kodu iletecek küçük yama. Onay gerekli.
4. C2 kurulum sihirbazı (tasarımdaki WiFi seçimi, şifre klavyesi, eşleştirme kodu ekranları).
5. C3 sonuç ekranlarını tasarıma birebir getir; C4 QR; C5 yönetim menüsü, bakım/güncelleme ekranı, OTA; C6 sözleşme v1.

## Önemli kararlar (ayrıntı PRD §8)

- WebSocket tek kalıcı bağlantı; MQTT ölçek büyürse. QR'da telefon cihazla aynı ağda olmalı (dış IP eşitliği).
- Kayıt personele bağlı, karta değil; giriş/çıkış sırayla otomatik; cihaz iş kararı vermez.
- micro SD yok; ayar NVS'te, kuyruk ham flash halkasında (LittleFS yavaş kaldı). DS3231 + CR2032, şarj direnci sökülü.
- Platform Arduino-ESP32 3.3.12 + LVGL 9 (2.0.x bakımda değil). WebSocket `arduinoWebSockets` (`esp_websocket_client`
  Arduino 3.3.12'de yok).
- Geliştirmede yalnız `dev` derlemesi özel IPv4'e şifresiz bağlanabilir; `release` yalnız TLS.
- Kurulum ekrandan; uzun işlerde (OTA, kuyruk silme) "Güncelleniyor / Bakım" ekranı, kart okunmaz.

## Sözleşme v1 öncesi netleşecekler

Sahte sunucunun seçtikleri (README "belirsiz" bölümü): `timeUnknown` → `rejected` + yöneticiye ayrı liste; geç gelen
kuyruk okutması günün yönlerini yeniden hesaplar ama verilmiş `scanResult` değişmez; çift okutma kuralı 60 sn
önce/sonra; 7 gün / 5 dk kuralı yalnız kuyruktaki okutmaya; `enrollConflict` sonrası tanımlama modu açık kalır.
Cihazın seçtikleri: canlı sonuç yalnız kuyrukta başka kayıt yokken beklenir (sırayla onay korunsun diye);
eşleşmemiş cihazda okutma kuyruğa yazılmaz; `hello.capabilities` şimdilik `["nfc","audio"]` (QR gelince eklenecek).

## Açık sorular

- İzinler (panel): talep–onay mı, yönetici doğrudan mı; izin türleri. Panel projesinde netleşecek.

## Bilinen sorunlar

- **DS3231 modülü arızalı** (%3,2 hızlı, kararsız): saat kaynağı olarak kapalı (`USE_RTC=0`). Saat alınmadan
  elektrik kesilirse o açılışın okutmaları `timeUnknown` gider. Sağlam modül alınırsa yeniden açılabilir (PRD §8).
- Flash %91,4 dolu (yukarıda).
- **401 reddi tanınmıyor** (B21): cihaz token geçersiz olunca eşleşmeyi kaldırmıyor, geri çekilmeyle denemeye devam
  ediyor. Her kopmada sunucuya hemen kapanan fazladan bir bağlantı gidiyor.
- Seri port resetinde (pio upload, test betikleri) PN532 bazen SCL'yi kalıcı tutuyor: USB çıkar-tak gerekir (B20).
- Barlow'da `→` yok; tasarımdaki oklar başka biçimde çizilecek.
- Büyük Türkçe büyük harflerde İ noktası ve Ş çengeli büyük harf yüksekliğinin dışına taşar: kutular fontun satır
  yüksekliğine göre boyutlanmalı (88 px font için 97 px).
- Başlık fontlarında (Semi Condensed Bold) küçük harf yok; başlıklar büyük harfle yazılır.
- PN532 okuma mesafesi 3.3V'ta birkaç cm.
- `pn532_test` sürüm sabitlenmediği için artık yeni platformla derlenmiyor (kullanıcı kararı: dokunulmadı; çözüm
  `platform = espressif32@7.1.0`).
- Kartta şu an Adım B `dev` yazılımı (`USE_RTC=0`) yüklü ve sahte sunucuyla eşleşmiş; sahte sunucu verisi oturumun
  geçici klasöründe (`mock-data-cihaz.json`, `DATA_FILE` ile verilir; önceki oturumun dosyası kopyalanarak sürdürüldü)
  — yeni oturumda sunucu yeni veriyle başlarsa cihaz `pair` ile yeniden eşleşir.
