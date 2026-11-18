# Personel Takip Cihazı — PRD

Mağaza girişindeki dokunmatik ekranlı kart okuyucu. Personel kartını okutur ya da ekrandaki QR'ı
telefonuyla tarar; giriş/çıkış Kodbox paneline kaydedilir. Bu repo **cihaz yazılımını** ve
cihaz ↔ sunucu **sözleşmesini** içerir. Panel tarafı ayrı projedir: `C:\Users\MehmetAkif\projeler\kodbox_entegre`
(genel PRD: `kodbox_entegre/docs/personel-takip-prd.md`).

## 1. Amaç

- Personelin giriş/çıkışını tek dokunuşla, hatasız ve kayıpsız toplamak.
- Kart taşımayan personelin telefonla (QR) giriş yapabilmesi.
- Panelden yönetilebilir olmak: kart tanımlama, ayar, uzaktan yeniden başlatma, yazılım güncelleme.
- Bakım istememek: zaman ayarlı prizle her gün açılıp kapanır, internet kesilse bile kayıt kaybetmez.

## 2. Kapsam dışı

- Cihaz hiçbir iş kararı vermez (kim, giriş mi çıkış mı, geçerli mi). Hepsi sunucunun.
- Cihazda personel listesi tutulmaz.
- Telefonla NFC (telefonu PN532'ye tutmak) yok — gerekçe §6.
- Mesai/vardiya kuralları, izinler, raporlar panelin işi.

## 3. Kullanıcılar ve akışlar

| Kim | Ne yapar | Kaç dokunuş |
|---|---|---|
| Personel (kartlı) | Kartı okuyucuya tutar, ekranda **GİRİŞ / ÇIKIŞ + adı + saat** görür, ses duyar | 1 |
| Personel (telefonlu) | PWA'da "Giriş/Çıkış" → kamerayla cihazdaki QR'ı okutur; sonuç telefonda ve cihaz ekranında | 2 |
| Yetkili | Panelde personel detayında "Kart ekle / Kartı değiştir" → cihaz tanımlama moduna geçer → kart okutulur | 2 + okutma |
| Kurulumu yapan | İlk açılışta cihaz ekranından WiFi seçer, şifre girer, sunucu adresini onaylar, panelin verdiği 8 haneli eşleştirme kodunu girer | ~1 dk |

## 4. Donanım

- **Ekran kartı:** Guition JC4827W543 — ESP32-S3 (N4R8: 4 MB flash, 8 MB PSRAM), 4.3" 480×272 IPS
  (NV3041A, QSPI), GT911 kapasitif dokunmatik, NS4168 I2S amfi + hoparlör.
  Doğrulanmış pin haritası ve tuzaklar: `C:\Users\MehmetAkif\claude\JC4827W543\CLAUDE.md`.
- **Okuyucu:** PN532, 13.56 MHz (MIFARE kartlar). **I2C** modunda (DIP: 1 ON, 2 OFF).
- **Saat:** DS3231 + 24C32 EEPROM modülü (ZS-042). Şarj devresi sökülü (200 Ω direnç), CR2032 takılı —
  şarj edilemeyen pil şişmesin diye (karar 2026-11-05).
- **Ses:** MAX98357A I2S amfi + hoparlör (kartın kendi hoparlör soketi arızalı). Kart üstündeki NS4168'in
  pinleri (IO2/IO41/IO42) çıkış LOW tutulur, yoksa cızırdar.
- **Gerçek bağlantı (2026-11-05, `C:\Users\MehmetAkif\claude\pn532_test` ile doğrulandı):** P5'in soket tipi farklı,
  her şey P4 üzerinden.

  | Uç | Bağlantı |
  |---|---|
  | P4: GND / 3.3V / IO17 / IO18 | DS3231 4'lü sıra (lehimli): GND / VCC / SDA / SCL |
  | DS3231 6'lı sıra | PN532: GND / VCC / SDA / SCL (SQW, 32K boş) |
  | MAX98357A VIN / GND | P1 pin 1 (5V) / P1 pin 4 |
  | MAX98357A BCLK / LRC / DIN | IO9 (P2-2) / IO14 (P2-3) / IO16 (P3-4); GAIN, SD boş |

  I2C hattı `Wire1` (IO17 SDA, IO18 SCL, 100 kHz): PN532 `0x24`, DS3231 `0x68`, EEPROM `0x57`.
  Hattı tek bir görev kullanır (diğerleri ona istek bırakır). **IO5 kullanılmaz** (pil ölçümü),
  **IO46 kullanılmaz** (strapping).
- **Güç:** sürekli prizde, zaman ayarlı priz ile mesai saatlerinde açık. Kartta pil yok; USB'ye güç gelince kart
  kendiliğinden açılır (SW1 yalnız pille açmak için; kullanıcı doğruladı 2026-11-05). Saat: açılışta DS3231'den,
  bağlanınca NTP / `welcome` saatiyle düzeltilir ve DS3231'e yazılır.
- **Saklama:** ayarlar NVS'te, çevrimdışı kuyruk dahili flash'ta (ham flash halkası, §6.4) — ikisi de elektrik kesintisine
  dayanıklı. **micro SD kullanılmaz** (zaman ayarlı prizin ani kesintisinde FAT bozuluyor, önceden yaşandı).
  EEPROM (24C32) kullanılmaz.

## 5. Ekranlar (480×272, yatay)

1. **Açılış:** logo + adım göstergesi (WiFi ✓ · Saat ✓ · Sunucu ✓).
2. **Kurulum sihirbazı** (eşleşme yoksa): WiFi tarama listesi → şifre (ekran klavyesi) → sunucu adresi
   (varsayılanı dolu, değiştirilebilir) → 8 haneli eşleştirme kodu (rakam tuş takımı) → bağlantı testi → "Hazır".
3. **Bekleme:** solda QR (180 px), sağda büyük saat, tarih, "Kartınızı okutun ya da QR'ı tarayın".
   Altta durum çubuğu: iki ayrı simge — **WiFi** (sinyal gücü kademeli: Güçlü / Orta / Zayıf, yoksa çarpı)
   ve **sunucu** (yeşil / kırmızı nokta) — ve bağlantı yokken bekleyen kayıt sayısı.
   Bağlantı yokken (WiFi ya da sunucu) QR **bulanıklaşır**, üstünde "WiFi bağlantısı yok" / "Sunucuya
   ulaşılamıyor" yazar; kartla giriş çalışmaya devam eder (karar 2026-11-05).
4. **Sonuç (3 sn, tam ekran renk + ses):** yeşil GİRİŞ / turuncu ÇIKIŞ + ad + saat; mavi-gri "Kaydedildi"
   (çevrimdışı); kırmızı "Tanımsız kart" / "Personel pasif". Ses: kart okununca kısa bip, cevap gelince
   GİRİŞ'te "Hoş geldin", ÇIKIŞ'ta "Güle güle" (konuşma), tanımsız kartta "kimsin sen" kaydı (ekran 5 sn), diğer hatalarda alçak bip; çevrimdışıyken yalnız kısa bip (karar 2026-11-11).
5. **Kart tanımlama:** "Kart tanımlama — <ad>, kartı okutun", geri sayım, İptal. Sonuç: atandı / "Bu kart <ad>'a tanımlı".
6. **Yönetim menüsü:** köşeye 3 sn basılı tut + PIN → WiFi değiştir, sunucu/eşleşme, parlaklık, ses,
   cihaz bilgisi (sürüm, IP, sinyal, kuyruk), yeniden başlat, eşleşmeyi kaldır.

Tasarım: sade, uzaktan okunur, büyük tipografi, Türkçe karakterli font (LVGL için üretilecek).
Ekran taslakları: https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1 (16 ekran).

## 6. Mimari kararlar

### 6.1 Bağlantı: tek kalıcı WebSocket (karar 2026-11-05)

Cihaz sunucuya **kendisi** bağlanır: `wss://<sunucu>/api/device/v1/ws` (443, cihaz anahtarı ile).
Yalnız ilk eşleştirme ve yazılım indirme HTTPS isteğidir. Sözleşme: `docs/cihaz-api-sozlesmesi.md`.

Karşılaştırılan seçenekler ve gerekçe:

| Seçenek | Neden seçilmedi / seçildi |
|---|---|
| HTTPS ile 2 sn'de bir sorma | ESP32'de yeni TLS kurulumu ~1–2 sn; Traefik boştaki bağlantıyı 180 sn'de kapatır → okutma gecikir, QR girişi 2 sn geç görünür, günde ~43 bin istek |
| SSE + HTTP POST | İki ayrı bağlantı, ESP32'de olgun SSE istemcisi az |
| **WebSocket** | **Seçildi.** Anlık iki yönlü, okutma ~100–300 ms, tek TLS oturumu, 443'ten Coolify/Traefik'e ek ayar/port gerekmeden geçer, .NET'te yerleşik |
| MQTT (broker) | IoT standardı ama ek servis (Mosquitto/EMQX), Coolify'da TCP portu açma, ayrı yetki yönetimi, istek-cevap akışı dolambaçlı. Bu ölçekte yükü faydasından fazla |
| SignalR | ESP32 için sağlam istemci yok |

**Büyüme değerlendirmesi:** Kodbox firmaya özel (tek kiracılı) çalışıyor; bir firmada makul büyüme birkaç şube ×
birkaç cihaz (onlarca bağlantı). Tek API sürecinde WebSocket bunu rahat taşır. MQTT'ye geçiş ancak yüzlerce
cihaz ya da cihazlara başka sistemlerin de abone olması gerekirse anlamlı olur. Mesaj zarfı taşımadan bağımsız
tasarlandı; o gün yalnız taşıma katmanı değişir.

İleriye dönük olarak baştan:
- **Çok cihaz / çok şube:** cihaz sunucuda bir konuma bağlıdır; personel herhangi bir cihazdan giriş yapabilir.
  Cihaz yazılımı tek cihaz varsaymaz.
- **Sunucu adresi cihazda ayardır** (varsayılanı dolu). Başka bir Kodbox kurulumuna bağlamak için yazılım değişmez.
- **`hello` mesajı model ve yetenek (`capabilities`) bildirir;** ileride başka tip cihaz aynı kanala bağlanabilir.

### 6.2 Telefonla giriş: dönen QR + aynı ağ kuralı (karar 2026-11-05)

- Cihaz 20 sn'de bir değişen, HMAC ile imzalı bir QR üretir (TOTP mantığı, internetsiz hesaplanır).
- Personel PWA içinden okutur; kimlik oturumdan gelir. Sunucu imzayı, zamanı ve tekrar kullanımı kontrol eder.
- **Telefon cihazla aynı ağda olmak zorunda** (ayar değil, kural): telefonun dış IP'si cihazın WebSocket
  bağlantısının dış IP'siyle aynı olmalı. Cihaz çevrimdışıyken QR girişi kabul edilmez.
- iPhone'da ana ekran PWA'sı ile Safari'nin oturumu ayrı olduğu için asıl yol PWA içindeki tarayıcı; QR yine de
  bir URL'dir (Android'de telefonun kendi kamerasıyla da çalışır).

**Telefonla NFC neden yok:** Android telefon her dokunuşta rastgele UID gösterir; telefonun kart gibi davranması
(HCE) native uygulama ister, PWA yapamaz. iPhone'da pratikte mümkün değil.

### 6.3 Kayıt kuralları (sunucu tarafı, cihazı ilgilendiren kısmı)

- Kayıt **personele** bağlıdır, karta değil. Kart zaman içinde farklı kişilere geçebilir; okutma, okutulduğu
  anda kartın kime tanımlı olduğuna göre yazılır. Kart değişimi geçmişi etkilemez (karar 2026-11-05).
- Giriş/çıkış ayrımı otomatik ve gün bazlı: günün hareketleri saat sırasına göre giriş, çıkış, giriş…
  60 sn içinde aynı kişinin ikinci okutması yeni kayıt açmaz. Gün sonunda tek kalan "çıkış eksik" işaretlenir.
- Cihaz sonucu kendi listesinden ve günün sayımından **anında** gösterir (v3, karar 2026-11-11); hareketi sunucu
  yazar ve yönün son sözü sunucudadır. Mağazada tek cihaz vardır; cihaz sunucunun günlük özetiyle eşitlenir.

### 6.4 Çevrimdışı çalışma

**v3 çalışma düzeni (karar 2026-11-11, ayrıntı sözleşme §2.6 / §2.11 / §2.12):**

- **Kart kabul şartı:** bu açılışta saat öğrenilmiş (NTP ya da `welcome`) **ve** personel listesi en az bir kez inmiş
  olmalı. Yoksa okutma kabul edilmez, kuyruğa yazılmaz; ekranda "Saat bekleniyor" / "Personel listesi bekleniyor".
  Saat modülü yoktur (DS3231 tasarımdan çıktı); saatsiz kayıt yoktur. Saat öğrenildikten sonra bağlantı kopması
  okutmayı durdurmaz (sistem saati kristalden yürür, günde < ~1 sn kayar, B46).
- **Önce yaz, sonra göster, arkadan gönder:** okutma kuyruğa yazılır, ekranda listeden ad + GİRİŞ/ÇIKIŞ anında
  görünür, kuyruk bağlantı oldukça sırayla gönderilir. Genel "Kaydedildi" ekranı yoktur.
  - Tanımsız ve pasif kartlar da kuyruğa yazılır (sunucu kart geçmişine göre çözer); ekranda "Tanımsız kart" /
    "Personel pasif".
  - 60 sn içinde aynı kişi: önceki sonuç gösterilir, kayıt açılmaz.
  - Kart tanımlama yalnız bağlıyken; tanımlama okutması kuyruğa girmez, sunucu cevabı beklenir.
- **Günün sayımı kalıcı:** kişi başına bugünkü hareket sayısı ve son hareket zamanı NVS'te; yeniden başlatmada
  korunur, 00:00'da (İstanbul) sıfırlanır. Sunucu `scanResult` / `checkin` / `dayState` ile günlük özeti gönderir;
  o kişinin gönderilmemiş okutması yoksa cihaz sunucuya uyar.
- **Liste:** en çok 50 kişi, ayrı flash bölümünde (`roster`, 64 KB, iki kopya); bağlanınca sürüm karşılaştırılır,
  farklıysa parça parça tam liste, değişiklikte anında delta, 15 dk'da bir durum raporuyla sürüm kontrolü.
- **Uyarı:** en eski gönderilmemiş kayıt 3 günü geçince bekleme ekranında uyarı (sunucu 7 günden eskiyi reddeder).
- Bağlantı gelince kuyruk sırayla gönderilir; sunucu `(cihaz, scanId)` ile tekrarı ayıklar → kayıpsız ve tekrarsız.
- **Kuyruk biçimi: ham flash halkası (karar 2026-11-05, test geçti):** dosya sistemi yok; `queue` bölümü
  (128 KB = 32 × 4 KB blok; 2026-11-06'ya kadar 384 KB) doğrudan kullanılır. Kod: `firmware/tests/kuyruk-guc-testi/src/queue.*`.
  - Blok = 32 B başlık (imza, sıra no, CRC32) + 127 × 32 B kayıt. Kayıt CRC16'lı; önceden silinmiş boş yere tek
    yazmayla eklenir.
  - "Gönderildi" işareti: kaydın ilk baytı 0xFF → 0x00 (silmeden yazılabilir). Ayrı imleç dosyası yok.
  - Silme yalnız boşta: tümü gönderilmiş en eski blok önce başlığı sıfırlanıp sonra silinir; hep en az 2 boş blok
    hazır tutulur. Okutma anında silme beklenmez. Gönderilmemiş kayıt hiçbir zaman silinmez; halka dolarsa yeni
    okutma reddedilir ve yönetim ekranında uyarı çıkar.
  - Açılışta yarım kalmış son kayıt "ölü" işaretlenip atlanır (ekranda onaylanmamıştı), diğerlerine dokunulmaz.
  - Kapasite ~3.800 okutma (30 blok × 127); günde 50 okutmayla ~76 gün, her blok ~80 günde bir silinir.
  - Silme anı: blok silme (en kötü ~9 ms) yalnız cihaz boştayken yapılır: sonuç ekranı açık değilken, okuyucuda
    kart yokken, sunucu cevabı beklenmiyorken. Bu kadar kısa süre için "bakımda" ekranı gösterilmez; bekleyen
    kart hemen ardından okunur. Uzun işlerde (ilk açılışta kuyruk bölümünü silme) tam ekran
    "Güncelleniyor / Bakım" ekranı gösterilir: ilerleme yüzdesi ve kalan süre; bu sırada kart okunmaz (kullanıcı
    önerisi, 2026-11-05).
- **Güç kesintisi testi sonucu (2026-11-05):** önce LittleFS denendi: 8/8 kesinti sorunsuz ama yazma kuyruk
  büyüdükçe yavaşladı (ortalama 54 ms, en kötü 419 ms, toplu silme 500 ms; flash yazarken iki çekirdek de bekler →
  ekran donar). Bırakıldı. Ham halka: **30/30 USB kesintisi OK** (bozulma, boşluk, kayıp yok); yazma ortalama
  0,27 ms, en kötü 0,55 ms; tek kayıt işaretleme en kötü 2,1 ms; blok silme en kötü 8,7 ms; dolu halkada açılış
  kontrolü 186 ms. Not: kesintiler tesadüfen hiç yazmanın ortasına denk gelmedi (yarım kayıt yolu sahada denenmedi,
  kodda var).
- **Flash bölümleri (4 MB):** nvs 20 KB, `factory` program 3,6875 MB (tek kopya; OTA yok; 2026-11-11'de 64 KB
  `roster`'a verildi), roster 64 KB (0x3C0000, alt tip 0x41), queue 128 KB (tip data, alt tip 0x40), coredump 64 KB.
  nvs/queue/coredump adresleri değişmez.

### 6.4.1 Rastgele kimlikli kartlar

Telefonlar ve bazı kartlar her dokunuşta rastgele UID gösterir (4 baytlık UID, ilk bayt `0x08`). Cihaz bunları
sunucuya **göndermez**, kuyruğa yazmaz; ekranda "Bu kart kullanılamaz" gösterir. Yoksa panelde sürekli yeni
"tanımsız kart" birikir (karar 2026-11-05).

### 6.5 Yazılım altyapısı

- PlatformIO, Arduino_GFX (NV3041A QSPI), GT911 dokunmatik, I2S ses, NVS (ayar, anahtar), ham flash halkası (kuyruk),
  mbedTLS + sertifika paketi (doğrulamasız TLS yasak).
- Temel: `pn532_test` modülleri (`board`, `touch`, `pn532` — kendi I2C sürücüsü, `nfc` — `Wire1`'in tek sahibi
  çekirdek 0 görevi, `rtc`, `tone`) yeni temele taşınır. Yazılım `firmware/cihaz/`.
- **Platform (karar 2026-11-05):** Arduino-ESP32 **3.3.12** (ESP-IDF 5.5.5), PlatformIO'da pioarduino
  `55.03.312-1` sürümüne sabit + **LVGL 9**. Gerekçe: 2.0.x bakımda değil (WiFi/TLS güvenlik düzeltmesi gelmez),
  cihaz yıllarca internete bağlı çalışacak; geçiş arayüz yazılmadan önce en ucuz. Ekran/ses yeni temelde
  çalışmazsa durulur, yeniden değerlendirilir.
- **WebSocket (karar 2026-11-06):** Links2004 `arduinoWebSockets` (yeniden bağlanma, ping/pong, sertifika paketiyle
  TLS). İlk tercih Espressif `esp_websocket_client` idi; Arduino 3.3.12 ile gelmiyor, eklemek bütün IDF
  kütüphanelerini her derlemede yeniden derlemeyi gerektiriyor — bırakıldı.
- **Derleme ortamı:** pioarduino `pio` komutu PowerShell'den çalıştırılır (Git Bash'te Espressif kurulum aracı
  çalışmıyor).
- **Font:** LVGL'nin Montserrat'ında Türkçe harf yok; tasarımdaki Barlow / Barlow Semi Condensed (OFL), Türkçe
  harfleriyle `lv_font_conv` ile üretilir; büyük boyutlarda yalnız gereken harfler.
- Görevler: ekran (LVGL) bir çekirdekte; ağ ve NFC diğerinde. Bekçi zamanlayıcı (watchdog) açık.
- Güncelleme: uzaktan güncelleme yok (2026-11-06); panelden USB ile tarayıcıdan yükleme (§8).

## 7. Aşamalar

| | İçerik |
|---|---|
| C0 | Sözleşme v0 + sahte sunucu (`tools/mock-server`) — **bitti** (57 test) |
| C1 | Donanım bring-up: ekran, dokunmatik, PN532, RTC, ses (**büyük ölçüde bitti**, `pn532_test`) + kuyruk güç kesintisi testi + WebSocket istemci denemesi |
| C2 | Kurulum sihirbazı + kalıcı ayarlar |
| C3 | Kart okutma, sonuç ekranları, çevrimdışı kuyruk |
| C4 | QR, sunucudan gelen durum, kart tanımlama modu |
| C5 | Yönetim menüsü, sağlamlık, sürüm uyarısı (uzaktan güncelleme yok, 2026-11-06) |
| C6 | Sözleşme v1 → panel projesine teslim |

**Sözleşme sırası (karar 2026-11-05):** önce sözleşme v0, cihaz sahte sunucuya karşı geliştirilir, cihaz
çalışınca sözleşme v1 kesinleşir ve panel projesine verilir. Sahte sunucu ve örnek mesajlar panel için kabul
testi olur.

## 8. Karar kaydı

| Tarih | Karar |
|---|---|
| 2026-11-05 | Eski sistem (Electron + RC522 cihazı) tamamen bırakıldı; ondan veri/kod alınmaz |
| 2026-11-05 | Tek mağaza, tek cihaz ile başlanır; yapı çok cihaz / çok şubeye hazır |
| 2026-11-05 | Kartlar 13.56 MHz MIFARE; telefonla giriş QR ile |
| 2026-11-05 | QR girişinde telefon cihazla aynı ağda olmak zorunda |
| 2026-11-05 | Kayıt personele bağlı, karta değil; kart farklı zamanlarda farklı kişide olabilir |
| 2026-11-05 | Giriş/çıkış otomatik sırayla; cihaz yalnız GİRİŞ / ÇIKIŞ gösterir |
| 2026-11-05 | Kart tanımlama: panelde "Kart ekle / değiştir" → cihaz tanımlama moduna geçer |
| 2026-11-05 | İlk kurulum cihazın dokunmatik ekranından (WiFi + eşleştirme) |
| 2026-11-05 | Bağlantı: tek kalıcı WebSocket (443); eşleştirme ve güncelleme indirme HTTPS |
| 2026-11-05 | İki proje ayrı; aralarındaki tek bağ bu repodaki sözleşme |
| 2026-11-05 | Ses MAX98357A ile (P1 5V, IO9/IO14/IO16); kart hoparlör soketi arızalı |
| 2026-11-05 | DS3231 + CR2032 kullanılır, modülün şarj direnci sökülür (2026-11-06: saat kaynağı olarak kapatıldı, aşağıya bakın) |
| 2026-11-05 | Her şey P4 üzerinden (P5 soketi farklı); I2C zinciri P4 → DS3231 → PN532 |
| 2026-11-05 | micro SD kullanılmaz; ayar NVS, kuyruk ham flash halkası (LittleFS yavaş kaldı; 30/30 kesinti testi geçti) |
| 2026-11-05 | Rastgele UID'li kartlar (ilk bayt 0x08) cihazda reddedilir, sunucuya gitmez |
| 2026-11-06 | Çalışma düzeni: kullanıcı + ana oturum üst akıl; araştırma ve iş Sonnet agent'larında (arastirmaci, web-arastirmaci, gelistirici), her agent tek konu. Doküman/agent bilgisi iddia sayılır, dış bilgiye dayanan karardan önce web araştırması; kayıt docs/BULGULAR.md |
| 2026-11-06 | DS3231 saat kaynağı olarak kullanılmaz (`USE_RTC=0`, sürücü kodda kalır): eldeki modül %3,2 hızlı ve kararsız (BULGULAR B11/B12, bağımsız testle). Saat NTP ya da sunucudan (`welcome`); saat bilinmeden yapılan okutma açılış no + açılıştan beri geçen süreyle saklanır, saat aynı açılışta gelince hesaplanır. Saat alınmadan elektrik kesilirse o kayıtlar `timeUnknown` gider, yönetici düzeltir. Sağlam modül bulunursa yalnız bu senaryo için yeniden açılabilir |
| 2026-11-06 | Açılıştaki ilk bağlantı kopması (BULGULAR B16, kütüphanenin heartbeat başlangıç hatası) cihaz tarafında düzeltilir: bağlantı kurulunca heartbeat zamanlayıcısı `Wsc` sınıfında baştan başlatılır, kütüphane değiştirilmez |
| 2026-11-06 | Kapatma kodlarının (4409/4426) cihaza iletilmesi (B3) C5 uzaktan güncelleme aşamasına ertelendi; o zamana kadar "kısa oturumdan sonra 30 sn bekle" kuralı geçerli. Çözüm adayı: kütüphaneyi `lib/` altına alıp küçük yama |
| 2026-11-06 | Yeniden başlatmadan sonra kilitlenen `Wire1` (B19) yazılımla kurtarılır: `Wire1.begin` öncesi ve PN532 kaybolunca 9 SCL darbesi + STOP, ardından `end`/`begin`; tarama yalnız bilinen adreslere. PN532 RSTPDN'nin bir GPIO'ya bağlanması (lehim) yedek seçenek, yazılım yetmezse |
| 2026-11-06 | 401 testi (B18): sahte sunucu ret yanıtını düzgün kapatır (`socket.end`), cihaz kopma sebebi metnini loglar |
| 2026-11-06 | `links2004/WebSockets` 2.7.3 projeye alınır (`firmware/cihaz/lib/WebSockets`, yamalar `PATCHES.md`'de): soket kapansa da tampondaki veri okunur (401 yanıtı, B21). Kopmadan sonra kütüphanenin aynı turda yeniden bağlanması kapatılır. Kapatma kodu yaması (B3) C5'te aynı kopyaya yapılır |
| 2026-11-06 | Başlık fontları (`barlowsc_b_88/54/40`) yalnız ekranda kullanılan harfleri taşır (kullanıcı kararı: "ekrandaki harfler dışındakileri çıkaralım, yeni bir şey eklenince onlar da eklenir"). Ad ve serbest metin gösteren fontlar tam Türkçe kalır. Kazanç ~70 KB |
| 2026-11-06 | Bölüm tablosu: `queue` 384 KB → 128 KB (32 blok, ~3.800 okutma; 2 blok hep boş), app0/app1 1,75 → 1,875 MB. Gerekçe (kullanıcı): günde en çok 50 okutma, 1 ay bağlantısızlık ~1.500 okutma. USB ile yazılır, uzaktan güncellemeyle değiştirilemez |
| 2026-11-06 | **Uzaktan güncelleme (OTA) yok** (kullanıcı kararı). Cihaz bilgisayara USB ile takılır, panelin güncelleme sayfasından tarayıcıyla (Web Serial, ESP Web Tools / esptool-js) yüklenir; yalnız bootloader + bölüm tablosu + program yazılır, tam silme yapılmaz, NVS ve kuyruk korunur (T1 kartta geçti, BULGULAR B38). C5'ten OTA, imza, eski sürüme dönüş ve "Güncelleniyor" ekranı çıkar; "Bakım" ekranı kalır. Sözleşmedeki `otaUpdate` komutu v1'de kaldırılır |
| 2026-11-06 | Bölüm tablosu tek program kopyası olur (`factory` ~3,75 MB); NVS (0x9000), queue (0x3D0000) ve coredump yerinde kalır |
| 2026-11-06 | Sürüm gösterimi: yönetim menüsü ve açılış ekranında; panelde her cihazın sürümü. Sunucu en son sürümü bildirir (sözleşmeye yeni alan); cihaz eskiyse bekleme ekranı alt çubuğunda küçük "Güncelleme var", menüde açıklama ("Yeni sürüm X var. Cihazı bilgisayara takıp panelden güncelleyin."), panelde "güncel olmayan cihazlar" listesi. Sonuç ekranlarında uyarı yok. Zorunlu güncellemede (4426) tam ekran "Güncelleme gerekli", okutmalar kuyruğa yazılmaya devam eder |
| 2026-11-06 | Çalışma sırası (kullanıcı kararı): plandan önce testler (T1 USB yükleme, T2 ikonlar, T3 yazı tipleri, T4 klavye/liste, T5 WiFi tarama, T6 QR, T7 bulanık katman, T8 uzun basma, T9 ekran hızı), plan ölçülmüş sonuçlarla yazılır, tahminle ilerlenmez |
| 2026-11-07 | Ekran paneli: Arduino_GFX init'inden sonra cihaz `board.cpp`'de NV3041A 0x65 (chopper) = 0x01 (dalgalanma/bant giderildi, B41) ve üreticinin gamma değerleri (kullanıcı: "üreticinin değerleriyle yapalım, tam renk zaten çıkmaz"). Güç ve gate register'ları kütüphanedeki gibi (üreticininkiler dalgalanmayı geri getirdi). Renk ince ayarı yapılmaz |
| 2026-11-07 | Ekran testleri sonucu (B42): ikonlar tasarımdaki SVG'lerden A8 resim (renklendirilebilir); SVG çizici (ThorVG) ve Lucide fontu kullanılmaz. Büyük başlık/saat fontları yalnız kullanılan harflerle, ad/metin fontları tam Türkçe |
| 2026-11-07 | Plan onaylandı (`docs/PLAN.md`): 0 tasarım tamamlama → 1 ortak altyapı → 2 C3 → 3 C2 → 4 C4 → 5 C5 → 6 dayanıklılık → 7 C6. Çevrimdışıyken QR yerine sabit bulanık resim (kullanıcı) |
| 2026-11-07 | Adım 0 tasarım: 18 yeni ekran eklendi (35 ekran), kullanıcı "genel olarak güzel". "KUYRUK DOLU" yerine "KAYIT YERİ DOLU"; personel kaynaklı sonuçlar kırmızı, cihaz kaynaklılar koyu turuncu (#6B4A1F); "Güncelleniyor" kaldırıldı |
| 2026-11-07 | Yönetim PIN'i (kullanıcı): panelden belirlenir ve değiştirilir, cihaz panelden aldığı bilgiyle kendisi doğrular, cihaz hiçbir zaman kilitlenmez. Öneri (onay bekliyor): cihaz eklerken PIN zorunlu; 4-6 hane; 5 yanlıştan sonra 30 sn → 1 dk → en çok 5 dk bekleme, kalıcı kilit yok; eşleşmemiş cihazda PIN sorulmaz; unutulursa panelin USB güncelleme sayfasından sıfırlama. Sözleşmeye PIN uzunluğu + USB sıfırlama C5'te |
| 2026-11-07 | Adım 1 planı onaylandı (kullanıcı): sabit metinler `src/ui_text.h`'de, büyük SC fontların harfleri oradan otomatik (+ rakamlar); tasarımın 39 fontu; ikonlar tasarım SVG'lerinden Node ile A8 (Python yok), WiFi ikonu 4 katman; palet `src/ui_palette.h` (tasarım hex'leri sabit); bekleme ekranı kalıcı, diğer ekranlar gerektiğinde kurulup silinir, geçiş animasyonsuz; `dev`'de vitrin (ikonlar, başlıklar, kaydırma hızı) + açılışta eksik harf kontrolü; çizim tamponu vitrinde ölçülerek seçilir |
| 2026-11-07 | Kullanıcı: "her şeyi aynı plana al, bitir, bitince haber ver". Uygulanan seçimler: PIN önerisi (4-6 hane, 5 yanlış → 30 sn…5 dk, kalıcı kilit yok) sözleşme v1'e girdi; panelden PIN gelmemişse menü PIN'siz açılır (§5 açık nokta); ekran itme canvas'sız bölge yolu (eski yol dev'de `itme tam`); "Güncelleme gerekli" iken kart okutma sürer ve yönetim menüsü açılabilir; Cihazı bul ekranı sabit, dokununca kapanır |
| 2026-11-07 | Kullanıcı: yönetim menüsüne "Cihazı sıfırla" (WiFi, sunucu, eşleşme, ayarlar ve kuyruk silinir; onay penceresi, gönderilmemiş kayıt uyarısı; menü üst çubuğunda). Bekleme ekranında saat ve tarih sütunda ortalı. Yapımcı satırı "Mehmet Akif GÜNHAN" açılış, yönetim menüsü ve USB yükleme sayfasında. Sürüm 0.2.1 ile tarayıcıdan USB güncelleme provası. Panel tarafı panel projesine devredildi (`docs/PANEL-DEVIR.md`) |
| 2026-11-11 | Ses: giriş ve çıkış ayrı duyulur (kullanıcı kararı, kulakla seçildi). Kart okununca 50 ms bip (`TONE_READ`), sunucu cevabı gelince GİRİŞ "Hoş geldin", ÇIKIŞ "Güle güle" (kısa konuşma kaydı, `tone_clips.h`, ~42 KB, 16 kHz); hata alçak bip. Kayıtlar Microsoft edge-tts tr-TR-EmelNeural ile bir kez üretilip koda gömülür (çalışırken ağ yok); kelime değişirse yeniden üretilir. Denemeler `firmware/tests/ses-testi` (seri tuşlarla dinleme) |
| 2026-11-11 | Doğum günü kutlaması (kullanıcı kararları): personel listesinde isteğe bağlı `birthday` "AA-GG" (yıl yok; Kodbox'taki tarihten panel üretir, boşsa kutlama yok). Yalnız günün **ilk girişinde**, çıkışta değil; günde bir kez (RAM), saat bilinmiyorsa yok; 29 Şubat artık yıl dışında 28 Şubat. Ekran + ses birlikte (B + C). Ses kullanıcının verdiği şarkının tamamı (13,3 sn; melodi ve TTS denenip bırakıldı); ekran şarkıyla 4 evreli, 13,5 sn: pasta/mumlar → "İYİ Kİ DOĞDUN" + ad → boncuk dalgası + kuş gelir → kuş konar, "Giriş SS:DD". Dokunma ya da yeni kart kutlamayı ve şarkıyı keser. Şarkı MP3'ü telifli: `firmware/cihaz/assets/` altında, repoya girmez; yalnız üretilmiş `tone_clips.h` repoda |
| 2026-11-11 | **v3 yeniden kurgu (kullanıcı: "yama yapmayalım, doğru mimari"):** cihaz sonucu listeden anında gösterir, sunucu kaydeder ve son sözü söyler (§6.4). Her mağazada tek cihaz; liste en çok 50 kişi; gün 00:00'da başlar (gece vardiyası yok); çevrimdışı tanımsız kart kaydedilir, sunucu çözer |
| 2026-11-11 | Saat (kullanıcı, seçenek A): saat modülü tasarımdan çıkar, kodu silinir; saat öğrenilmeden ve liste inmeden kart kabul edilmez; saatsiz kayıt ve genel "Kaydedildi" ekranı kaldırılır. Elektrik + internet birlikte giderse internet dönene kadar okutma alınmaz (bilinen sınır) |
| 2026-11-11 | Durum raporu (kullanıcı): cihaz bağlanınca ve 15 dk'da bir sürüm, liste sürümü, bekleyen kayıt ve en eskisinin yaşı, bugünkü okutma, WiFi, saat kaynağı, yeniden başlama nedeni, kart okuyucu, bellek ve ayarları bildirir; panel bunlardan uyarı üretir. Panel "durumu yenile" komutu gönderebilir |
| 2026-11-11 | Bölüm tablosu: `factory` 3,75 → 3,6875 MB, yeni `roster` 64 KB (0x3C0000). Bir kez tarayıcıdan yükleme gerekir; "Cihazı sil" kutusu **boş bırakılır** (işaretlenirse ayarlar ve bekleyen kayıtlar silinir). ESP Web Tools'ta soru kapatılırsa cihaz her seferinde tamamen silinir (B47), bu yüzden `new_install_prompt_erase: true` kalır |
| 2026-11-11 | Tanımsız kartta kullanıcının verdiği "kimsin sen" kaydı çalar (`TONE_UNKNOWN`, `CLIP_KIMSIN`, 4,87 sn, ~156 KB); ekran bu yüzden en az 5 sn açık kalır (ayar 5 sn'den büyükse ayar geçerli). Pasif personel, rastgele UID, çakışma alçak bipte kalır. MP3 `firmware/cihaz/assets/`, repoya girmez |
| 2026-11-13 | Kart okuyucu bağlantısı (kullanıcı: "doğru sistem mimarisi"): I2C kalır, iki tel eklenir: PN532 **IRQ → P3-1 (IO6)**, **RSTPDN → P3-2 (IO7)**; modül 3,3 V'ta kalır (RSTPD_N > PVDD yasak, AN10449). Modülde RSTPDN–VCC ~7 kΩ ölçüldü (çekme direnci var, pin open-drain sürülür). Sürücü NXP notuna uyar: yoklama < 100 Hz ya da IRQ, otomatik RATS kapalı. Teller yoksa eski yöntemle çalışır. Okuyucu kilidinde ESP'yi yeniden başlatmak çözüm değil (B20: kilidi tetikliyor) |
| 2026-11-14 | Yönetim PIN'i (kullanıcı: "pin her zaman panelde görünmeli, bilinmeli"): cihaz eklerken zorunlu, panelde yetkili kullanıcıya her zaman okunur gösterilir (şifreli saklanır). Unutulan PIN panelden bakılır; USB'den PIN sıfırlama yok. Cihaz değişmez (PIN gelmezse menü açık, kilit yok). `firmware` `latest`/`min` tüm cihazlara tek değer. Sözleşme §4 |
| 2026-11-14 | Kuyruk güvenliği D1–D4 onaylandı (kullanıcı): gönderilmemiş kayıt otomatik silinmez; tanımlama `scanId`'si 900001'den ayrı sayaç; bozuk kayıt atlanır ve olaylanır; yapısal bozuklukta PSRAM üzerinden yeniden kurma (~2 sn risk kabul); günün bekleyen sayımı açılışta kuyruktan. Sürüm 0.6.0. PLAN "Kuyruk güvenliği" |
| 2026-11-14 | Yazılım dağıtımı (kullanıcı: "cihaz verisini GitHub'a atsam, panel oradan çekse"): derlenmiş yazılım R2'ye değil, gizli GitHub deposu `personel-takip-cihaz`'ın Release'lerine konur (`vX.Y.Z`, `bootloader.bin` / `partitions.bin` / `firmware.bin` + "Neler değişti"). Panel release'leri salt okuma token'ıyla okur, `latest` = son release, `min` panelde; dosyaları kendi adresinden USB sayfasına verir. Güncelleme ve PIN görme yetkisi panelde "Personelleri yönet" |
| 2026-11-18 | WiFi bağlantı yöneticisi (kullanıcı: "yama değil, doğru yapı"): yeniden bağlanmayı kütüphane değil cihazın kendi yöneticisi yapar (bekleme 0/5/10/20/30 sn, en çok 30 sn); tarama her durumda önceliklidir; kopma nedeni (ağ bulunamadı / şifre / koptu / diğer) ekranda, deneme sonucunda ve Teşhis sayfasında gösterilir. Neden panele gönderilmez, sözleşme değişmez (kullanıcı: "şimdilik yalnız cihaz"). Sürüm 0.6.1. B53, B54 |
