# Sahte sunucu (C0)

Personel takip cihazı için `docs/cihaz-api-sozlesmesi.md` (v3) sözleşmesini uygulayan geliştirme sunucusu. HTTP/WS cihaz yolları `/api/device/v1/...` olarak kalır. v3 davranışı (liste, `dayState`, `today`, yerel sonuç kuralları) yalnız `hello.capabilities` içinde `localResult` bildiren cihaza uygulanır; bildirmeyen cihaz v1 akışında kalır (liste, `dayState`, `today` almaz; `timeUnknown` eski yolu çalışır). v2 `localRoster` yeteneği kaldırıldı. `events` yeteneği (§2.13) bildiren cihazdan `events` kabul edilir (`(deviceId, boot, id)` ile tekilleştirilir, cihaz başına son 500 olay, her mesaja `eventsAck`); yeteneği bildirmeyenin `events` mesajı bilinmeyen tür gibi yok sayılır.
Cihaz yazılımı bu sunucuya karşı geliştirilir; panel (`kodbox_entegre`) aynı testlerle doğrulanır.

Node.js 22, tek bağımlılık `ws`. Kalıcılık `data.json` (gitignore'da).

## Başlatma

```
cd tools/mock-server
npm install
npm start
```

`0.0.0.0:8080` dinler (`PORT` ile değişir). Veri dosyası: `DATA_FILE` (varsayılan `./data.json`).
Yönetim sayfası: `http://localhost:8080/yonetim`.

**Windows güvenlik duvarı:** cihaz PC'ye ağdan bağlanacağı için 8080 portuna izin gerekir. İlk çalıştırmada Windows
"Node.js izin ver" sorarsa **Özel ağlar**'ı işaretleyin; sormazsa yönetici PowerShell'de:
`New-NetFirewallRule -DisplayName "Kodbox mock 8080" -Direction Inbound -Protocol TCP -LocalPort 8080 -Action Allow -Profile Private`

## Gerçek cihazı eşleştirme

1. Yönetim sayfasında **Eşleştirme > Kod üret** (isteğe bağlı cihaz adı yazın).
2. Cihazın kurulum ekranında sunucu adresi olarak PC'nin yerel IP'sini ve portu girin: `192.168.1.20:8080`
   (geliştirme derlemesi `ws://` / `http://` ile özel ağa bağlanabilir, sözleşme §0). PC IP'si için `ipconfig`.
3. 8 haneli kodu girin (10 dk geçerli, tek kullanımlık).
4. Eşleşince cihaz kartında "Çevrimiçi" görünür; `welcome`, `state`, `report` mesajları günlükte akar.

Eşleşme yanıtındaki `wsUrl` ve `qrBaseUrl`, isteğin `Host` başlığından üretilir (cihaz hangi adresle geldiyse o).
Telefonla QR denemesi için telefon ve cihaz aynı Wi-Fi'de olmalı ve QR adresi telefondan PC IP'siyle açılabilmelidir.

## Yönetim sayfası (`/yonetim`)

Tek sayfa, canlı güncellenir (`/admin/ws`). Telefonda da kullanılabilir.

- **Cihaz:** çevrimiçi/çevrimdışı, deviceId, ad, uzak IP, son hello (fw, kuyruk, liste sürümü), durum
  sürümü ve mod. Düğmeler: *Yeniden başlat*, *Cihazı bul*, *Durumu yenile* (`report` komutu), *Eşleşmeyi kaldır*.
- **Cihaz durumu:** son `report`'un alanları (açılış sebebi, liste sürümü / kişi sayısı, kuyruk, ağ, saat kaynağı,
  donanım, ayar) ve §2.9 uyarıları: eski sürüm, liste farklı, 1 günden eski kuyruk, bugün 3'ten fazla
  `panic`/`watchdog`/`brownout`, NFC hatası, RSSI < -75, 20 dk rapor yok. Uyarılar sunucuda hesaplanır
  (`/state` → `device.warnings`). Ayarlar formu: görünen ad, parlaklık,
  ses, sonuç ekranı süresi, QR açık/süre, yönetici PIN (4-6 rakam; salt + SHA-256 + `length` olarak gider). *Yazılım sürümü* satırı: en son / en düşük sürüm (`state.firmware`), *Sürümleri gönder* ile cihaza itilir; başlangıç değerleri `FW_LATEST` / `FW_MIN` ortam değişkenleri (varsayılan `0.1.0`). Kaydedince durum sürümü artar
  ve tam durum cihaza itilir.
- **Eşleştirme:** *Kod üret* → 8 haneli kod + geri sayım.
- **Personeller:** bugünkü durum (içeride / çıktı / gelmedi), ekle, ad değiştir, aktif/pasif, kartları düzenle, sil, *Kart ekle / Kartı değiştir* (60 sn tanımlama modu, geri sayım, İptal). Kart geçmişi sağ altta. Kartı başka kişiye taşımak iki kişiyi tek atomik değişiklikte günceller.
- **Bugünkü hareketler:** saat, personel, GİRİŞ/ÇIKIŞ, kaynak (kart/QR/elle), kuyruktan gelip gelmediği, *Sil*.
  Personel satırında *Hareket ekle* (şu an için elle hareket). Ekleme/silme cihaza `dayState` gönderir.
  Zamansız (`timeUnknown`, yalnız eski cihaz) okutmalar ayrı listelenir.
- **Tanımsız okutmalar:** `unknownCard` dönen kuyruk okutmaları; listeden kişi seçilip *Ata ve işle*: kart kişiye atanır
  (liste delta'sı gider) ve okutma özgün zamanıyla hareket olur (`dayState` gider).
- **Mesaj günlüğü:** cihazla her mesaj (gelen/giden) ve bağlantı olayları, son 500.
- **Hata deneme:** scanResult'ı N sn geciktir (varsayılan 5), *Bağlantıyı kopar*, sonraki bağlantıları 401 ile
  reddet, bağlanınca 4426 / 4409 ile kapat, *Sunucu kapalı* (WS yükseltmeleri ve eşleştirme 503).

## Telefon sayfası (QR)

QR adresi `http://<host>/k/<deviceId>.<pencere>.<imza>`. Sahte sunucuda oturum açma yoktur: telefonda listeden
personel seçilir (seçim tarayıcıda hatırlanır) ve **Kaydet**'e basılır. Başarıda büyük GİRİŞ/ÇIKIŞ gösterilir ve
cihaza `checkin` itilir. Hata mesajları Türkçe ve nedene özeldir (imza, süre, cihaz çevrimdışı, farklı ağ, tekrar,
pasif personel).

Doğrulama: HMAC imzası; pencere ∈ {şimdiki−1, şimdiki, şimdiki+1}; cihaz bağlı olmalı; aynı ağ (IP eşit ya da ikisi de
özel adres ve aynı /24); aynı personel aynı pencereyi bir kez kullanır.

## Cihaz simülatörü

```
npm run sim -- --code 48213907 [--url http://localhost:8080] [--mac AA:BB:CC:DD:EE:01]
npm run sim                       # kayıtlı eşleşmeyle yeniden bağlanır
```

Simülatör v3 cihazı gibi davranır (`localResult`): `hello.rosterVersion` gönderir (liste eşleşmeyle birlikte
`sim-device.json`'da saklanır), liste parçalarını toplayıp tek seferde uygular (sıra dışı / 20 sn'de gelmeyen parça →
atılır, `rosterSync`), delta uygular, `dayState` / `today` ile günün sayımını düzeltir (gönderilmemiş okutması olan
kişinin sayımına dokunmaz), kart okutmayı önce kuyruğa yazıp sonucu listeden ve sayımdan anında gösterir
(`shownDirection` ile), 60 sn kuralını uygular, tanımsız kartta bağlıyken ve kuyruk boşken en çok 2 sn sunucu sonucunu
bekler. `report` v3 biçiminde hello sonrası, 15 dk'da bir ve `report` komutuyla gider. Saat `welcome`'dan öğrenilir;
saat ya da liste yokken okutma kabul edilmez. Tanımlama modunda okutma `queued:false` canlı gider.

Bildirilen sürüm `SIM_FW` ortam değişkeniyle (varsayılan `0.1.0`); sunucudaki `firmware.min` / `latest`'e göre "Güncelleme gerekli / var" yazar (okutma ve kuyruk çalışır). Bilinmeyen komut (ör. `otaUpdate`) `ack ok:false` alır.

Token ve `qrSecret` `sim-device.json` dosyasına yazılır (gitignore'da; `SIM_FILE` ile değişir). Tuşlar (Enter ile):

| Tuş | İş |
|---|---|
| `s <uid>` | Kart okut: kuyruğa yaz, sonucu yerelden göster, arkadan gönder. Tanımlama modundaysa `queued:false` canlı gider |
| `q <uid> [dk]` | Aynısı, ama `scannedAt` = dk önce (varsayılan 5) ve gönderilmeden kuyrukta bekler (çevrimdışı gibi) |
| `f` | Kuyruğu sırayla, tek tek gönder |
| `r` | `report` gönder |
| `l` | Yerel liste ve günün sayımını yazdır |
| `p` | Şu anki QR adresini cihazla aynı hesapla yazdır |
| `c` | Kart tanımlamayı iptal et (`enrollCancel`) |
| `x` | Çık |

Yeniden bağlanma 1, 2, 4, 8, 16, 30 sn (±%20), 60 sn kesintisiz bağlantıdan sonra sıfırlanır. Kapatma kodları §2.3'e
göre: 4401/401 → kurulum ekranı (yeniden denemez, eşleşme dosyası silinir), 4409 → 30 sn bekle, 4426 → 10 dk'da bir.
`4 baytlık, 0x08 ile başlayan` UID'ler sunucuya gönderilmez ("Bu kart kullanılamaz").

## Testler

```
npm test
```

Sözleşme testleri sunucuyu aynı süreçte rastgele portta, geçici veri dosyasıyla ve elle kontrol edilen saatle başlatır;
cihaz gibi gerçek HTTP/WS konuşur. Başka bir sunucuya karşı:

```
BASE_URL=http://localhost:8080 npm test
```

Bu modda saat kontrolü gerektiren testler **atlanır** (sebebi test adında yazar); admin kancaları (`/admin/api/...`)
yoksa kancaya bağlı testlerin hepsi atlanır. Gerçek panel için testler kancalar yerine bir uyarlayıcı (personel
oluştur, kart ata, eşleştirme kodu üret) isterse `admin()` yardımcısı değiştirilir.

## Yönetim HTTP uçları (`/admin/api`, yalnız geliştirme, kimlik doğrulama yok)

| Uç | İş |
|---|---|
| `GET /state` | Yönetim sayfasının anlık görüntüsü (cihaz, personel, hareketler, hata ayarları...) |
| `POST /pair-code` `{deviceName?}` | 8 haneli eşleştirme kodu üretir |
| `PUT\|POST /config` | Kısmi ayar: `displayName, brightness, volume, resultScreenSec, qr:{enabled,periodSec}, adminPin` (4-6 rakam) |
| `POST /firmware` `{latest?, min?}` | `state.firmware` ayarlar (`x.y.z`, `min <= latest`; geçersizse 400); durum sürümü artar |
| `POST /command` `{name}` | `reboot`, `identify`, `unpair`, `report` (cihaz çevrimdışıysa 409; `otaUpdate` v1'de yok, 400) |
| `POST /staff/:id/movement` `{time?}` | Elle hareket ekler (yalnız bugün, 60 sn kuralı yok, kaynak `manual`); `dayState` tetikler |
| `POST /movements/:id/delete` | Bugünkü hareketi siler, günü yeniden hesaplar; `dayState` tetikler |
| `GET /unknown-scans` | Tanımsız okutmalar (`resolved` doluysa işlenmiş) |
| `POST /unknown-scans/:id/assign` `{staffId}` | Kartı kişiye atar, okutmayı özgün zamanıyla hareket yapar; `dayState` tetikler. Kart başka aktif kişideyse ya da kişi pasifse 400 |
| `GET /mismatches` | `shownDirection` sunucunun yönüyle farklı çıkan okutmalar (günlükte `mismatch` olayı) |
| `GET /events?deviceId=` | Cihazın olay günlüğü (§2.13, son 500, yeni → eski); `deviceId` verilmezse eşleşmiş cihaz |
| `POST /unpair` `{force?}` | Komut gönderir; çevrimdışıysa ya da `force` ile token'ı hemen geçersiz kılar |
| `POST /staff` `{name, birthday?}` | Personel ekler (`birthday` isteğe bağlı `MM-DD`; geçersizse 400) |
| `GET /roster` | `{version,staff}` tam yerel liste |
| `POST /roster/change` `{upsert?,removed?}` | Tam kişi nesneleriyle atomik ad/aktiflik/kart güncelleme veya silme; geçersiz liste 400 |
| `POST /staff/:id/active` `{active}` | Aktif/pasif |
| `POST /staff/:id/enroll` | 60 sn kart tanımlama modunu açar |
| `POST /enroll/cancel` | Tanımlamayı iptal eder |
| `POST /staff/:id/assign-card` `{uid, from?}` | Cihaz olmadan kart atar (test yardımcısı; `from` ISO ile geçmişe yazılabilir). Aktif başka sahip varsa 409 |
| `POST /faults` | `{delayScanResult, delaySec, reject401, close4426, close4409, serverDown}` (4426 / 4409 kapatma kancaları) |
| `POST /faults/drop` | Cihaz soketini koparır |
| `GET /movements?staffId=&day=YYYY-MM-DD` | Hareketler (zaman sırasıyla) |
| `GET /cards` | Kart atama geçmişi |
| `GET /messages`, `/scan-results`, `/time-unknown` | Günlük, saklanan scanResult'lar, zamansız okutmalar |
| `POST /tick` | Süre dolumu kontrolünü hemen çalıştırır (testler) |
| `POST /reset` | Tüm veriyi ve hata ayarlarını sıfırlar, soketi kapatır |

Örnek atomik kart devri: `POST /admin/api/roster/change` gövdesi
`{"upsert":[{"id":"st1","name":"Ayşe Demir","active":true,"cards":[]},{"id":"st2","name":"Mehmet Kaya","active":true,"cards":["04A1B2C3D4E5F6"]}]}`.
Kişi nesnesinde isteğe bağlı `birthday` (`MM-DD`, yıl yok; boş string alanı siler, geçersiz değer 400) bulunabilir; yalnız doğum günü değişince de delta üretilir. Yönetim sayfasında personel formunda doğum günü alanı ve "Bugün" düğmesi vardır.
Sınırlar (§2.11): en çok 50 kişi; kimlik 31, ad 63 UTF-8 bayt; kişi başına 4 geçerli UID; `{version,staff}` en fazla 16384 bayt;
tam liste en çok 8 parça. Aşan değişiklik (51. kişi) atomik reddedilir (400). Yönetim uçlarının gövde sınırı 64 KB'tır.

Liste akışı (yalnız `localResult` cihaz): `welcome` → (`hello.rosterVersion` sunucununkinden farklıysa ya da `null` ise)
`rosterSnapshot` parçaları → `dayState`. Tam liste ayrıca `rosterSync` ve `report.roster.version` farkında gider.
Her parça tam zarfıyla ≤ 4096 bayttır, kişi bölünmez. Değişiklik `rosterDelta` olarak gider; delta 4096 baytı aşarsa
yerine tam liste gider. `scanResult` (`staffId` varsa) ve `checkin` `today` taşır; `dayState` bugün hareketi olan bütün
kişileri içerir ve welcome sonrası ile cihaz okutması dışındaki değişimlerde (elle ekleme/silme, tanımsız okutmayı
kişiye işleme, geç kayıtla araya girip yeniden hesap) gider; cihaz okutması ve QR girişi tetiklemez (QR `checkin` içindeki
`today` ile gider).

## Üretimden bilinçli farklar

- **Düz metin:** `http://` / `ws://`, TLS yok (§0 geliştirme istisnası). `wsUrl`/`qrBaseUrl` buna göre üretilir.
- **Oturum yok:** QR sayfasında personel listeden seçilir; üretimde kimlik oturumdan gelir, istekten alınmaz (§4).
- **Aynı ağ kuralı:** iki IP de özel adresse "aynı /24" kontrolü yapılır; üretimde yalnız dış IP eşitliği geçerlidir.
  `X-Forwarded-For` her zaman güvenilir sayılır.
- **qrSecret** `data.json`'da açık metin durur (üretimde şifreli). Token yalnız SHA-256 özetiyle saklanır.
- **Tek cihaz:** sunucu tek eşleşmiş cihaz tutar (farklı MAC eşleşirse öncekinin yerine geçer; personel/hareketler kalır).
- Yönetim uçları ve sayfa kimlik doğrulamasızdır, `0.0.0.0`'da dinler: yalnız güvenilir yerel ağda çalıştırın.
- Her mesaj günlüğü bellekte tutulur (son 500), yeniden başlatınca silinir; 30 günlük temizleme yoktur.

## Sözleşmede belirsiz olup seçilen davranışlar

Kesin kurallar v1'de sözleşmeye taşındı (`docs/cihaz-api-sozlesmesi.md` §2.2, §2.4-2.6, §4): zamansız okutma, 7 gün / 5 dk
kuralı, 60 sn çift okuma, yön yeniden hesabı, tanımlama kuralları, `helloRequired` / 1008, 4 KB çerçeve, QR imza anahtarı,
PIN karması. Burada yalnız sahte sunucuya özgü olanlar kalır:

- `localResult` cihazda `queued:false` okutma yalnız tanımlamadır; tanımlama oturumu yokken gelirse `rejected` döner (hareket yazılmaz). `timeUnknown` bu cihazda tanınmaz (`scannedAt` boşsa `rejected`).
- `today.date` her zaman sunucunun şu anki İstanbul günüdür (geçmiş güne düşen geç kayıt için bile); sayım o günün hareketleridir.
- Tanımsız okutma listesi `queued:true` olan her `unknownCard` için (v1 cihaz dahil) tutulur; tanımlama / canlı okutma listelenmez.
- Elle eklenen hareket 60 sn çift okuma kuralına tabi değildir; yalnız bugüne eklenir/silinir.
- Panik/watchdog/brownout sayımı `report.bootId` + `resetReason` çiftine göre tekilleştirilir (aynı açılışın tekrar eden raporu bir sayılır).
- `firmware` cihaz durumunun parçasıdır (cihaz başına); eşleşmede varsayılanlar `FW_LATEST` / `FW_MIN`'den gelir.
- PIN `length` = hane sayısı; varsayılan PIN `1234`.
