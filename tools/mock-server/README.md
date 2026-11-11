# Sahte sunucu (C0)

Personel takip cihazı için `docs/cihaz-api-sozlesmesi.md` (v2) sözleşmesini uygulayan geliştirme sunucusu. HTTP/WS cihaz yolları `/api/device/v1/...` olarak kalır; roster yalnız `localRoster` bildiren cihaza gider.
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

- **Cihaz:** çevrimiçi/çevrimdışı, deviceId, ad, uzak IP, son hello/rapor (RSSI, kuyruk, fw, çalışma süresi), durum
  sürümü ve mod. Düğmeler: *Yeniden başlat*, *Cihazı bul*, *Eşleşmeyi kaldır*. Ayarlar formu: görünen ad, parlaklık,
  ses, sonuç ekranı süresi, QR açık/süre, yönetici PIN (4-6 rakam; salt + SHA-256 + `length` olarak gider). *Yazılım sürümü* satırı: en son / en düşük sürüm (`state.firmware`), *Sürümleri gönder* ile cihaza itilir; başlangıç değerleri `FW_LATEST` / `FW_MIN` ortam değişkenleri (varsayılan `0.1.0`). Kaydedince durum sürümü artar
  ve tam durum cihaza itilir.
- **Eşleştirme:** *Kod üret* → 8 haneli kod + geri sayım.
- **Personeller:** bugünkü durum (içeride / çıktı / gelmedi), ekle, ad değiştir, aktif/pasif, kartları düzenle, sil, *Kart ekle / Kartı değiştir* (60 sn tanımlama modu, geri sayım, İptal). Kart geçmişi sağ altta. Kartı başka kişiye taşımak iki kişiyi tek atomik değişiklikte günceller.
- **Bugünkü hareketler:** saat, personel, GİRİŞ/ÇIKIŞ, kaynak (kart/QR), kuyruktan gelip gelmediği. Zamansız
  (`timeUnknown`) okutmalar ayrı listelenir.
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

Bildirilen sürüm `SIM_FW` ortam değişkeniyle (varsayılan `0.1.0`); sunucudaki `firmware.min` / `latest`'e göre "Güncelleme gerekli / var" yazar (okutma ve kuyruk çalışır). Bilinmeyen komut (ör. `otaUpdate`) `ack ok:false` alır.

Token ve `qrSecret` `sim-device.json` dosyasına yazılır (gitignore'da; `SIM_FILE` ile değişir). Tuşlar (Enter ile):

| Tuş | İş |
|---|---|
| `s <uid>` | Kart okut (`queued:false`). 3 sn içinde sonuç gelmezse "Kaydedildi" deyip kuyruğa alır |
| `q <uid> [dk]` | Çevrimdışı gibi kuyruğa ekle (`queued:true`, `scannedAt` = dk önce, varsayılan 5) |
| `f` | Kuyruğu sırayla, tek tek gönder |
| `r` | `report` gönder |
| `p` | Şu anki QR adresini cihazla aynı hesapla yazdır |
| `c` | Kart tanımlamayı iptal et (`enrollCancel`) |
| `t <uid>` | Saatsiz okutma (`timeUnknown`) |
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
| `POST /command` `{name}` | `reboot`, `identify`, `unpair` (cihaz çevrimdışıysa 409; `otaUpdate` v1'de yok, 400) |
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
Sınırlar: 32 kişi; kimlik 31, ad 63 UTF-8 bayt; kişi başına 4 geçerli UID; `{version,staff}` en fazla 3584 bayt. Liste değişimi ardışık `rosterDelta` olarak iletilir; bağlantı ve `rosterSync` tam snapshot üretir. `scanResult` ve `checkin` `staffId` içerir. Simülatörün eski `timeUnknown` denemesi uyumluluk testi içindir; yeni firmware saatsiz okutma oluşturmaz.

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

- `firmware` cihaz durumunun parçasıdır (cihaz başına); eşleşmede varsayılanlar `FW_LATEST` / `FW_MIN`'den gelir.
- PIN `length` = hane sayısı; varsayılan PIN `1234`.
