# Cihaz ↔ Sunucu Sözleşmesi — v3

Personel takip cihazı (JC4827W543 + PN532) ile Kodbox sunucusu arasındaki **tek** sözleşme.
Cihaz bu belgeye göre yazılır; panel (`kodbox_entegre`) bu belgeye göre uygular.
Eşleştirme ve WebSocket yolları `/api/device/v1/...` olarak kalır. v3 mesajları yalnız `hello.capabilities` içinde
`localResult` bildiren cihaza gönderilir; bildirmeyen cihaz v1 akışıyla çalışır (liste, günlük özet yok).
Kırıcı bir protokol değişikliği olursa yol `/api/device/v2/...` olur.

Gerekçeler: `docs/PRD.md` §6 ve §8 (karar kaydı).

## v3 eki (2026-11-13)

- **Olay günlüğü:** yeni isteğe bağlı yetenek `events` (§2.13). Cihaz arıza ve bağlantı olaylarını kalıcı tutar ve
  `events` mesajıyla yollar, sunucu `eventsAck` ile onaylar. Geriye uyumludur: yeteneği bildirmeyen cihaz ya da
  tanımayan sunucu bir şey değiştirmez; sözleşme sürüm adı v3 kalır.
- **Kuyruk güvenliği (2026-11-14, cihaz 0.6.0):** `scanId` sırası ardışık olmak zorunda değildir (tanımlama okutmaları
  ayrı aralıktan, §2.6). Açılışta kuyruk bozukluğunda cihaz kayıtları artık silmez: yeni olay kodları `queueGap`,
  `queueBadSlot`, `queueRebuilt` (§2.13). Kurtarılan kayıtlar aynı `scanId` ile yeniden gönderilebilir; sunucu
  zaten `(deviceId, scanId)` ile tekrarı ayıklar. Yönetim PIN'i ve `firmware` kapsamı kararları §4'te.

## v2 → v3 değişiklikleri (karar 2026-11-11)

v2'nin `localRoster` yeteneği hiçbir sahadaki cihazda kullanılmadı; v3 onun yerini alır (`localRoster` artık anlamsız).
- **Yerel sonuç:** cihaz okutmayı kuyruğa yazar, adı ve yönü kendi listesinden ve günün sayımından anında gösterir,
  kuyruğu arkadan gönderir. Canlı cevap beklenen tek okutma: tanımlama ve (bağlıyken) tanımsız kart (§2.6).
- **Kart kabul şartı:** bu açılışta saat öğrenilmiş ve liste en az bir kez inmiş olmalı. Saatsiz kayıt yok
  (`timeUnknown` kaldırıldı); saat modülü yok.
- `hello.rosterVersion`; liste aynıysa tekrar gönderilmez. Tam liste **parçalı** (`part` / `parts`), en çok 50 kişi (§2.11).
- Yeni `dayState` mesajı, `scanResult` / `checkin` içinde `today` (§2.12). `scan` içinde `shownDirection`.
- `report` genişledi, 15 dk'da bir ve bağlanınca; yeni `report` komutu (§2.8, §2.9).
- Kaldırılanlar: `RES_SAVED` ("Kaydedildi") davranışı, 3 sn canlı bekleme, `scan.uptimeMs`, `hello.timeSynced`.

## v1 → v2 eklemeleri

- `hello.capabilities` içinde isteğe bağlı `localRoster`; destekleyen cihaza `welcome` sonrasında tam `rosterSnapshot`, değişikliklerde `rosterDelta` gönderilir (§2.11). Eski cihaza bu mesajlar gönderilmez.
- `scanResult` ve `checkin` içine `staffId` eklenir; mevcut `staffName` ve `direction` korunur.
- Yeni firmware saat öğrenmeden normal veya tanımlama okutması kabul etmez; yeni saatsiz kuyruk kaydı yazmaz. Eski `timeUnknown` kayıtlarının gönderim ve red davranışı korunur.

## v0 → v1 değişiklikleri

- **`otaUpdate` komutu kaldırıldı.** Uzaktan güncelleme yok; güncelleme panelin USB güncelleme sayfasından yapılır (§2.8, §5).
- **Sürüm bildirimi:** `state.firmware = { latest, min }` (§2.5; `welcome` içinde de gelir). `fw < min` → "Güncelleme gerekli"
  ekranı (okutma ve kuyruk çalışır); `fw < latest` → bekleme ekranında "Güncelleme var". Karşılaştırma sayısal x.y.z.
- **4426** ve **4409** davranışı kesinleşti (§2.3).
- **Yönetim PIN'i:** `state.config.adminPin` artık `{ salt, hash, length }` (`length` 4-6); cihaz kendisi doğrular, yanlış
  deneme bekleme kuralı sözleşmede (§2.5).
- **`capabilities`** kesinleşti: `["nfc","qr","audio"]`; sunucu `qr` yoksa o cihaz için QR girişini kapalı sayar (§2.4).
- **Cihaz davranışı notları** (§2.6): canlı sonuç yalnız kuyruk boşken; eşleşmemişken okutma kuyruğa yazılmaz.
- Bilinmeyen komut adı `ack` ile `ok: false` döner (§2.8).
- Sahte sunucunun "belirsiz" davranışlarından kesin olanlar sözleşmeye taşındı (§2.2, §2.6, §4).
- §5 Açık noktalar v1 için güncellendi.

## 0. Genel kurallar

- Taşıma: yalnız TLS. Cihaz sunucu sertifikasını sertifika paketiyle **doğrular**; doğrulamasız mod yasak.
  **Geliştirme istisnası (karar 2026-11-05):** yalnız geliştirme derlemesi (`DEV_ALLOW_PLAINTEXT_LAN`) özel ağ
  adreslerine (10/8, 172.16/12, 192.168/16) `http://` / `ws://` ile bağlanabilir — sahte sunucu için. Sürüm
  derlemesinde bu kod yoktur.
- JSON: UTF-8, alan adları `camelCase`. Zamanlar ISO 8601; sunucu `Z` (UTC), cihaz `+03:00` ile gönderir.
- Kart UID: büyük harf hex, ayraçsız (`04A1B2C3D4E5F6`); 4, 7 ya da 10 bayt.
- `deviceId`: sunucunun verdiği kısa kimlik, `[A-Z0-9]{4,12}` (QR'a girdiği için kısa).
- Sunucu adresi cihazda ayardır (varsayılanı derlemede verilir, panelin kendi alan adı; repoya yazılmaz). Aşağıda `<host>`.

## 1. Eşleştirme — `POST https://<host>/api/device/v1/pair`

Panelde yetkili kişi "Cihaz ekle" der → panel **8 haneli, tek kullanımlık, 10 dk geçerli** bir kod gösterir.
Kod cihazın kurulum ekranına girilir.

İstek:
```json
{
  "code": "48213907",
  "hardware": { "model": "JC4827W543", "mac": "AA:BB:CC:DD:EE:FF", "fw": "0.1.0" }
}
```

Yanıt `200`:
```json
{
  "deviceId": "K7Q2",
  "deviceName": "Mağaza Girişi",
  "token": "<opak, ≥32 bayt rastgele, base64url>",
  "qrSecret": "<32 bayt rastgele, base64url>",
  "wsUrl": "wss://<host>/api/device/v1/ws",
  "qrBaseUrl": "https://<host>/k/",
  "serverTime": "2026-11-05T06:00:00Z"
}
```

- `token` ve `qrSecret` cihazın NVS'ine yazılır; bir daha gönderilmez. Sunucu `token`'ın yalnız özetini (hash)
  saklar; `qrSecret` sunucuda şifreli durur (QR doğrulamak için gerekir).
- Aynı cihaz yeniden eşleşirse eski token geçersiz olur.
- `fw` (burada, `hello`'da ve `report`'ta) her zaman `x.y.z` biçimindedir (üç sayısal parça, ek yok); sürüm karşılaştırması §2.5'te.

Hatalar: `400` biçim hatası · `404` kod yok / süresi geçmiş / kullanılmış · `429` çok deneme (IP başına 10 dk'da 5).

## 2. WebSocket — `wss://<host>/api/device/v1/ws`

### 2.1 Bağlanma

- Başlık: `Authorization: Bearer <token>`.
- El sıkışmada `401` → token geçersiz: cihaz "Eşleşme geçersiz" gösterir, kurulum ekranına döner, **yeniden denemez**.
- Bir cihazın aynı anda **tek** bağlantısı olur; yeni bağlantı eskisini `4409` ile kapatır.
- Sunucu bağlantının gerçek dış IP'sini kaydeder (Traefik `X-Forwarded-For`). QR'daki aynı ağ kuralı bunu kullanır (§4).

### 2.2 Çerçeve ve zarf

- Metin çerçevesi, çerçeve başına tek mesaj, en fazla 4 KB. Sunucu daha büyük (ya da ikili) çerçevede `error`
  (`badMessage`) döner, bağlantıyı kesmez.
- Zarf:
  ```json
  { "t": "<tür>", "id": "<isteğe bağlı>", "d": { ... } }
  ```
- Bilinmeyen `t` iki tarafta da **yok sayılır** (ileri uyumluluk); bilinmeyen alanlar da yok sayılır.

### 2.3 Canlılık ve yeniden bağlanma

- Cihaz 15 sn'de bir WebSocket `ping` gönderir; 10 sn içinde `pong` gelmezse bağlantıyı kapatıp yeniden bağlanır.
- Sunucu: `KeepAliveInterval = 15 sn`, `KeepAliveTimeout = 15 sn` (ASP.NET Core'da zaman aşımı varsayılan kapalı,
  açıkça ayarlanmalı). Sonuç: kopan cihaz ~30–45 sn içinde "bağlı değil" görünür.
- Yeniden bağlanma: 1, 2, 4, 8, 16, 30 sn (±%20 rastgele sapma); 60 sn kesintisiz bağlı kalınca sayaç sıfırlanır.
- Kapatma kodları:

  | Kod | Anlam | Cihaz ne yapar |
  |---|---|---|
  | 1000 / 1001 / 1006 / 1011 / 1012 | Normal kapanış, sunucu yeniden başlıyor, ağ koptu | Yeniden bağlanma döngüsü |
  | 4401 | Token iptal / geçersiz | Kurulum ekranı, yeniden denemez |
  | 4409 | Aynı cihaz başka bağlantıyla bağlandı | 30 sn bekle, sonra normal döngü |
  | 4426 | Protokol sürümü desteklenmiyor | "Güncelleme gerekli" ekranı, **10 dk'da bir** dener; okutmalar kuyruğa yazılmaya devam eder |
  | 1008 | `hello` zamanında gelmedi (§2.4) | Normal yeniden bağlanma döngüsü |

  4426'da cihaz `welcome` alamadığı için sürüm bilgisi yoktur; ekran `fw < min` ile aynıdır.

### 2.4 Bağlanınca tanışma (durum eşitleme)

Cihaz bağlanır bağlanmaz **ilk mesaj olarak** `hello` gönderir:
```json
{ "t": "hello", "d": {
  "model": "JC4827W543", "fw": "0.4.0", "capabilities": ["nfc", "qr", "audio", "localResult", "events"],
  "deviceTime": "2026-11-05T09:00:03+03:00",
  "bootId": 412, "queueLength": 3, "stateVersion": 17, "rosterVersion": 12,
  "rssi": -61, "localIp": "192.168.1.40"
} }
```

`deviceTime` saat bilinmiyorsa `null`. `rosterVersion` cihazdaki listenin sürümü, liste hiç inmediyse `null`.
Bağlanma sırası (v3): `hello` → `welcome` → (gerekirse) `rosterSnapshot` parçaları → `dayState` → cihaz `report`.

`capabilities` (v1 kümesi): `"nfc"` (kart okuyucu), `"qr"` (ekranda QR gösterebilir), `"audio"` (ses). v3'te `"localResult"`, v3 ekinde (2026-11-13) `"events"` (olay günlüğü, §2.13) eklenir. Sunucu `qr` yoksa o
cihaz için QR girişini kapalı sayar (telefon `qrDisabled` alır). Bilinmeyen yetenek adları yok sayılır.

Sunucu `welcome` ile cevap verir (tam durum dahil):
```json
{ "t": "welcome", "d": {
  "serverTime": "2026-11-05T06:00:03Z",
  "deviceName": "Mağaza Girişi",
  "state": { ...§2.5... }
} }
```

`hello` gelmeden başka mesaj işlenmez (sunucu `error` `helloRequired` döner); 10 sn içinde `hello` gelmezse sunucu
bağlantıyı `1008` ile kapatır.

### 2.5 Durum (`state`) — sunucu yazar, cihaz uygular

Sunucu durum her değiştiğinde **tam** durumu gönderir; cihaz yalnız `version` kendisininkinden büyükse uygular.

```json
{ "t": "state", "d": {
  "version": 18,
  "mode": "normal",
  "enroll": null,
  "firmware": { "latest": "0.2.0", "min": "0.1.0" },
  "config": {
    "displayName": "Dağcı Doğal",
    "brightness": 80,
    "volume": 60,
    "resultScreenSec": 3,
    "qr": { "enabled": true, "periodSec": 20 },
    "adminPin": { "salt": "<base64url>", "hash": "<base64url SHA-256(salt‖pin)>", "length": 4 }
  }
} }
```

Kart tanımlama modunda:
```json
"mode": "enroll",
"enroll": { "sessionId": "en_9f3a", "staffName": "Ahmet Yılmaz", "expiresAt": "2026-11-05T06:01:03Z" }
```

- `adminPin.hash` = SHA-256( salt'ın çözülmüş baytları ‖ PIN'in ASCII rakamları ), base64url. `length` PIN'in hane sayısıdır
  (4-6; cihaz giriş ekranını buna göre çizer). PIN'i panel belirler ve değiştirir; cihaz **kendisi** doğrular, PIN'in
  kendisi hiçbir zaman gönderilmez.
- **PIN deneme kuralı (cihaz içi, kalıcı kilit yok):** 5 yanlış denemeden sonra bekleme 30 sn → 1 dk → 2 dk → en çok 5 dk
  (her yeni 5 yanlışta bir basamak yukarı; doğru PIN sayacı sıfırlar). Sayaç cihaz içindedir, sunucuya bağlı değildir.
  Cihaz hiçbir zaman kalıcı kilitlenmez. **Eşleşmemiş cihazda PIN sorulmaz.** PIN unutulursa panelin USB güncelleme
  sayfasından sıfırlanır (§5).
- `firmware.latest` / `firmware.min`: `x.y.z`, `min <= latest`. Karşılaştırma üç parçanın sayısal sırasıyladır (`0.10.0 > 0.9.0`).
  Cihaz (`fw` kendi sürümü):
  - `fw < min` → tam ekran **"Güncelleme gerekli"**; kart okutma, kuyruk ve bağlantı **çalışmaya devam eder**.
  - `min <= fw < latest` → bekleme ekranının alt çubuğunda küçük **"Güncelleme var"**; sonuç ekranlarında uyarı yok.
  - `fw >= latest` → işaret yok.

  `firmware` değişince `version` artar ve tam durum itilir. Alan yoksa cihaz son bilineni korur (ilk bağlanışta işaret yok).
- Tanımlama penceresi 60 sn. Süre dolunca, iptal edilince ya da kart atanınca sunucu `mode: "normal"` ile yeni durum gönderir.
- Tanımlama yalnız bağlıyken yapılır: bağlantı koparsa cihaz tanımlama ekranını kapatır ve normal çalışmaya döner
  (sunucu yeniden bağlanınca güncel `state`'i zaten gönderir). Tanımlama okutması kuyruğa yazılmaz.
- Cihazdaki İptal düğmesi: `{ "t": "enrollCancel", "d": { "sessionId": "en_9f3a" } }`.

### 2.6 Kart okutma — `scan` → `scanResult`

```json
{ "t": "scan", "d": {
  "scanId": "412-000127",
  "uid": "04A1B2C3D4E5F6",
  "scannedAt": "2026-11-05T09:00:05+03:00",
  "bootId": 412,
  "queued": true,
  "shownDirection": "in"
} }
```

- `scanId` cihazda tekildir (`<bootId>-<sıra>`), kuyruğa da bu kimlikle yazılır. Sıra **ardışık olmak zorunda değildir**:
  kuyruk kayıtları 1'den, tanımlama okutmaları (`queued: false`) 900001'den başlayan ayrı sayaçtan gelir. Sunucu sıradan
  anlam çıkarmaz, yalnız tekilliğe bakar.
- `scannedAt` her zaman doludur (v3'te saat bilinmeden okutma yok). `queued`: `true` = kuyruktan gelen normal okutma
  (hareket zamanı `scannedAt`), `false` = tanımlama okutması (kuyruğa yazılmaz, canlı).
- `shownDirection`: cihazın ekranda gösterdiği yön (`in` / `out`); tanımsız/pasif/tanımlama okutmasında `null`.
  Sunucu yönü kendisi hesaplar; farklıysa teşhis için günlüğe yazar.
- **Rastgele UID gönderilmez:** 4 baytlık ve ilk baytı `0x08` olan UID'ler (telefonlar, bazı kartlar her dokunuşta
  yeni UID üretir) cihazda reddedilir; `scan` mesajı oluşmaz, kuyruğa yazılmaz, ekranda "Bu kart kullanılamaz"
  görünür. Sunucu yine de böyle bir UID alırsa `rejected` döner.
- Cihaz bu açılışta NTP veya `welcome` ile saat öğrenmeden ve liste en az bir kez inmeden okutma kabul etmez, kuyruğa
  yazmaz. Saat modülü (RTC) yoktur. Eski yazılımdan kalmış saatsiz kuyruk kaydı gönderilmez, cihazda atılır (loglanır).

```json
{ "t": "scanResult", "d": {
  "scanId": "412-000127",
  "status": "recorded",
  "staffId": "st1",
  "staffName": "Ahmet Yılmaz",
  "direction": "in",
  "recordedAt": "2026-11-05T06:00:05Z",
  "today": { "date": "2026-11-05", "count": 1, "lastAt": "2026-11-05T06:00:05Z" }
} }
```
`today` (v3) `staffId` olan her sonuçta bulunur (§2.12).

`status` değerleri:

| status | Anlam | Cihaz ekranı |
|---|---|---|
| `recorded` | Hareket yazıldı (`direction`: `in` / `out`) | Yeşil GİRİŞ / turuncu ÇIKIŞ |
| `duplicate` | 60 sn içinde ikinci okutma; yeni kayıt yok, `direction` öncekiyle aynı | `recorded` ile **aynı** görünür |
| `unknownCard` | Kart kimseye tanımlı değil | Kırmızı "Tanımsız kart" |
| `inactiveStaff` | Kart pasif personelde | Kırmızı "Personel pasif" |
| `enrolled` | Tanımlama modunda kart bu kişiye atandı (`alreadyAssigned: true` olabilir) | "Kart atandı — <ad>" |
| `enrollConflict` | Kart başka aktif personelde (`otherStaffName`) | "Bu kart <ad>'a tanımlı" |
| `rejected` | Geçersiz (ör. 7 günden eski / 5 dk'dan ileri zaman), `message` ile | Kuyruktaysa silinir, ekranda gösterilmez |

Kurallar:
- **Tekrara dayanıklılık:** sunucu `(deviceId, scanId)` çiftini tekil saklar; aynı `scanId` tekrar gelirse yeni
  kayıt açmaz, **ilk sonucu** aynen döner.
- **Zaman:** `queued: true` ise hareket zamanı = `scannedAt` (cihaz gösterdiği an). `queued: false` (tanımlama)
  hareket açmaz.
- **Kart sahibi:** kart, hareket zamanında kime tanımlıysa ona yazılır (kart geçmişine göre). O anda kimseye
  tanımlı değilse `unknownCard` döner ve sunucu okutmayı "tanımsız okutmalar" listesinde yöneticiye gösterir
  (yönetici kartı sonradan birine atayıp hareketi o kişiye işleyebilir; panel işi).
- **Tanımlama modu:** yalnız `queued: false` okutma tanımlama sayılır; kuyruktan gelen okutma hiçbir zaman tanımlama değildir.
  v3 cihazdan tanımlama oturumu açık değilken (süresi dolmuş ya da kapatılmış) gelen `queued: false` okutma `rejected`
  döner, hareket açmaz.
- **Zaman kuralı (7 gün / 5 dk):** `scannedAt` sunucu saatinden 7 günden eski ya da 5 dk'dan ileriyse `rejected`.
- **`timeUnknown: true`** (yalnız v1/v2 cihazlar): `rejected` (mesajla) döner, hareket yazılmaz, yöneticiye gösterilir.
- **60 sn çift okuma:** aynı personelin zamanda **önce ya da sonra** 60 sn'den yakın hareketi varsa (geç gelen kuyruk okutması
  mevcut hareketin hemen öncesine düşebilir) `duplicate` döner ve o hareketin yönü verilir. QR için de geçerlidir.
- **Yön hesabı:** geç gelen `queued` okutma araya girerse o günün yönleri zaman sırasına göre baştan hesaplanır (tek/çift
  sırası). Daha önce cihaza verilmiş `scanResult`'lar değişmez (ilk sonuç kuralı); panel düzeltilmiş yönü gösterir.
- **Tanımlama kuralları:** `enrollConflict` sonrası tanımlama modu **açık kalır** (başka kart denenebilir);
  `alreadyAssigned` başarı sayılır ve mod kapanır. Kartın mevcut sahibi **pasifse** kart yeni kişiye geçer, aktifse
  çakışma; kişinin eski kartı kapatılır. Atama geçmişi yeniden yazılmaz; atama aralığı yarı açıktır `[başlangıç, bitiş)`.

**Cihaz davranışı v3 (sunucu bunlara güvenir):**
- **Okutma akışı:** kart → (60 sn kuralı, §2.12) → kuyruğa yaz → listeden sonuç göster → kuyruk sırayla gönderilir.
  Ekran sunucu cevabını beklemez. Kuyruğa yazılamazsa "Kayıt yeri dolu" / "Kayıt hatası", sonuç gösterilmez.
  | Listede | Ekran | Kuyruk |
  |---|---|---|
  | Aktif kişi | GİRİŞ / ÇIKIŞ + ad (günün sayımından) | yazılır, `shownDirection` dolu |
  | Pasif kişi | "Personel pasif" | yazılır (liste eski olabilir; sunucu karar verir) |
  | Yok | "Tanımsız kart" | yazılır. Bağlıyken ve kuyrukta başka bekleyen yokken cihaz en çok 2 sn `scanResult` bekler; sunucu kişiyi bulursa onun sonucunu gösterir (liste eskimişse) ve `rosterSync` ister |
- **Tanımlama modunda** okutma kuyruğa yazılmaz, `queued: false` ile canlı gider; ekran `scanResult`'a göre.
- **Eşleşmemişken okutma kuyruğa yazılmaz:** "EŞLEŞME YOK" ekranı.
- **Kuyruk boşaltma:** kayıtlar **sırayla, tek tek** (`queued: true`) gönderilir; her biri `scanResult` alınınca
  kuyruktan silinir. Sonuç ekranda gösterilmez; yalnız `today` ile günün sayımı düzeltilir.

### 2.7 Telefonla giriş bildirimi — `checkin` (sunucu → cihaz)

```json
{ "t": "checkin", "d": { "staffId": "st2", "staffName": "Ayşe Demir", "direction": "in", "at": "2026-11-05T06:02:10Z", "source": "qr",
  "today": { "date": "2026-11-05", "count": 1, "lastAt": "2026-11-05T06:02:10Z" } } }
```
Cihaz sonuç ekranını gösterir (ses, doğum günü dahil) ve günün sayımını `today` ile günceller (§2.12).
Geçici bildirimdir; cihaz o an bağlı değilse tekrar gönderilmez (QR zaten yalnız cihaz bağlıyken çalışır).

### 2.11 Personel listesi — `rosterSnapshot` / `rosterDelta` (v3, `localResult`)

Yalnız `hello.capabilities` içinde `localResult` bildiren cihaza gönderilir. Liste kimlik, ad, aktiflik, kart UID'leri
ve isteğe bağlı doğum gününü taşır. Sunucu listenin otoritesidir; `version` panelde liste her değiştiğinde 1 artan
sayıdır (sunucu yeniden başlasa da düşmez; düşerse cihaz yine kabul eder, bkz. aşağı).

**Ne zaman tam liste gider:**
- `welcome`'dan hemen sonra, `hello.rosterVersion` sunucudakinden **farklıysa** (ya da `null` ise). Eşitse gönderilmez.
- `report.roster.version` sunucudakinden farklıysa (15 dk'lık kontrol, §2.9).
- Cihaz `rosterSync` isterse.
- Sunucu bir değişikliği tek deltaya sığdıramazsa (4096 bayt) delta yerine.

**Parçalı tam liste:** her mesaj en çok 4096 bayt olduğu için liste parçalara bölünür. Tek parça da aynı biçimdedir.
```json
{ "t": "rosterSnapshot", "d": { "version": 12, "part": 1, "parts": 2, "staff": [
  { "id": "st1", "name": "Ahmet Yılmaz", "active": true, "cards": ["04A1B2C3D4E5F6"], "birthday": "03-15" }
] } }
```
- `part` 1'den `parts`'a kadar **sırayla** gelir; `parts` en çok 8. Her kişi tek parçada bulunur.
- Cihaz parçaları geçici alanda toplar; hepsi gelince bütün listeyi doğrular ve **tek seferde** uygular (kalıcı
  kopya önce yazılır, sonra kullanılır). Sıra dışı parça, `version`/`parts` değişmesi ya da son parçadan 20 sn
  içinde gelmeyen parça: toplanan atılır, `rosterSync` gönderilir, eski liste kullanılmaya devam eder.
- Tam liste sürüm ne olursa olsun kabul edilir (sunucu yeniden kurulmuş olabilir).

**Kişi nesnesi ve sınırlar:**
- `id` 1-31 UTF-8 bayt, tekil. `name` 1-63 UTF-8 bayt. `active` boolean. `cards` 0-4 UID; UID §0 biçiminde,
  4 baytlı `08…` rastgele UID yasak; bir UID listede yalnız bir kişide.
- `birthday` isteğe bağlı `"MM-DD"`; yıl yok. Ay `01-12`, gün o ayın gün sayısı içinde (Şubat `29`'a kadar).
  Boşsa alan hiç gönderilmez.
- En çok **50 kişi**. Bütün listenin (`{"version":..,"staff":[..]}`) JSON'u en çok 16384 bayt.
- Geçersiz ya da sınırı aşan liste uygulanmaz; cihaz eski listeyi korur, `rosterError` gönderir ve bekleme
  ekranında "Personel listesi hatası" gösterir. Sunucu sınırı aşan listeyi göndermez; panel 50. kişiden sonra
  cihaza atamayı reddeder.

**Değişiklik (delta):** panelde ad, aktiflik, kart ya da doğum günü değişince hemen:
```json
{ "t": "rosterDelta", "d": { "baseVersion": 12, "version": 13,
  "upsert": [{ "id": "st1", "name": "Ahmet Yılmaz", "active": false, "cards": [] }],
  "removed": ["st2"] } }
```
- `upsert` tam kişi nesnesidir. Kart A'dan B'ye geçerse ikisi aynı deltadadır (atomik).
- Cihaz yalnız `baseVersion` kendi sürümüne eşit ve `version = baseVersion + 1` ise uygular. `version` kendi
  sürümünden küçük/eşitse yok sayar. Diğer uyuşmazlıkta `{ "t": "rosterSync", "d": {} }` gönderir.
- Delta da tümüyle doğrulanır; geçersizse uygulanmaz, `rosterError` gider.

```json
{ "t": "rosterError", "d": { "code": "invalidRoster", "message": "..." } }
```

#### Doğum günü kutlaması

- Kişinin günün **ilk girişinde** (çıkışta değil), Europe/Istanbul gün/ayı `birthday` ile eşleşirse kutlama ekranı ve
  şarkı. Aynı gün tekrar girişte yok. 29 Şubat artık yıl değilse 28 Şubat'ta. Kutlamanın gösterildiği bilgisi
  günün sayımıyla birlikte saklanır (yeniden başlatmada tekrarlanmaz).
- Kutlama yalnız gösterimdir; kayıt, kuyruk ve sunucu akışını etkilemez.

### 2.12 Günün sayımı — `dayState` ve `today` (v3, `localResult`)

Cihaz GİRİŞ/ÇIKIŞ'ı kendi sayımından gösterir: kişinin bugünkü (Europe/Istanbul) hareket sayısı çiftse sıradaki
**giriş**, tekse **çıkış**. Sayım kalıcıdır (yeniden başlatmada korunur), gün değişince sıfırlanır. Mağazada tek
cihaz olduğu için sayım yalnız şunlarla sunucudan ayrılabilir: telefonla QR girişi, panelden elle düzeltme, geç
gelen kayıtla yeniden hesap. Sunucu bu yüzden kişinin günlük özetini gönderir:

```json
"today": { "date": "2026-11-11", "count": 3, "lastAt": "2026-11-11T09:12:05Z" }
```
`count` = o kişinin o günkü kayıtlı hareket sayısı (her kaynaktan), `lastAt` = son hareketin zamanı (`count` 0 ise
`null`). `date` her zaman **sunucunun** bugünüdür (Europe/Istanbul), hareketin günü değil; dünden kalan geç bir kaydın
sonucu bugünün özetini taşır, cihaz `date` kendi bugününden farklıysa özeti yok sayar.

- `scanResult` (`staffId` varsa) ve `checkin` kendi kişisinin `today`'ini taşır.
- `dayState`: `welcome`'dan sonra her bağlantıda, ve günün hareketleri cihaz okutması dışında bir sebeple değişince
  (elle ekleme/silme/düzeltme, tanımsız okutmanın sonradan kişiye işlenmesi, yeniden hesap). Geç gelen kuyruk okutması
  aynı kişinin o günkü daha sonraki bir hareketinin önüne düşerse de gönderilir (yönler yeniden hesaplandı). Aynı
  işlemde birden çok sebep olursa tek `dayState` yeter; `scanResult`'tan **sonra** gider. Bugün hareketi olan **bütün** kişileri içerir (en çok 50 × ~70 bayt).
  ```json
  { "t": "dayState", "d": { "date": "2026-11-11", "staff": [
    { "id": "st1", "count": 3, "lastAt": "2026-11-11T09:12:05Z" }
  ] } }
  ```

**Cihaz kuralı:** cihaz kişi başına "gönderilmemiş okutma" sayısını tutar (yazılınca +1, o kayıt için `scanResult`
gelince −1). Özetin `date`'i cihazın bugünüyle aynıysa ve kişinin gönderilmemiş okutması yoksa cihaz sayımını
özetle **değiştirir**; varsa kendi sayımını korur (özet o okutmaları henüz görmemiştir). `dayState`'te bulunmayan ve
gönderilmemiş okutması olmayan kişinin sayımı 0 olur.

**60 sn kuralı (cihaz):** kişinin `lastAt`'inden (yerel ya da sunucudan) 60 sn geçmeden okutma: önceki sonuç
(aynı yön) gösterilir, kuyruğa yazılmaz. Sunucu da kendi 60 sn kuralını uygular (§2.6).

### 2.13 Olay günlüğü — `events` → `eventsAck` (v3 eki, `events`)

Cihazdaki arıza ve bağlantı olaylarını kalıcı tutup panele ulaştırır (uzaktan teşhis). Okutma verisi **değildir**:
kişisel veri, kart UID'si, WiFi şifresi ve token içermez.

**Pazarlık:** cihaz `hello.capabilities` içine `"events"` ekler; sunucu bu yeteneği bildirmeyen cihazdan `events`
beklemez (gelirse bilinmeyen tür gibi yok sayılır). Sunucu `events` desteklemiyorsa mesajı tanımaz, `eventsAck`
gelmez; cihaz olayları saklamaya devam eder, aynı bağlantıda yeniden göndermez ve bir sonraki bağlantıda tekrar dener.

Cihaz → sunucu: bağlanınca `report`'tan sonra, ve gönderilmemiş olay varken en çok 30 sn'de bir; mesaj başına en çok
20 olay, en eskiden yeniye.
```json
{ "t": "events", "d": { "items": [
  { "id": 118, "boot": 302, "at": "2026-11-13T17:29:43+03:00", "upMs": 5120, "code": "nfcLost", "a": 2, "b": 0 }
] } }
```
Sunucu → cihaz:
```json
{ "t": "eventsAck", "d": { "upTo": 118 } }
```

- `id`: cihazda kalıcı, hiç geri gitmeyen sayaç (uint32); cihaz sıfırlanırsa 1'den başlar. `boot`: açılış sayacı
  (`hello.bootId` ile aynı). Sunucu tekilliği `(deviceId, boot, id)` ile sağlar: aynı olay tekrar gelirse yeniden
  kaydetmez ama yine `eventsAck` döner.
- `at`: olay anındaki cihaz saati (ISO, +03:00); saat bilinmiyorsa `null`. `upMs`: açılıştan beri ms.
- `a`, `b`: koda bağlı tam sayılar (int32); kullanılmıyorsa 0.
- `eventsAck.upTo`: o mesajdaki en büyük `id`; cihaz `id <= upTo` olanları gönderildi sayar. Sunucu her `events`
  mesajına (yinelenen olaylar dahil) `eventsAck` döner; ack gelmeyen olay silinmez, yeniden gönderilir.
- `items` bozuksa (dizi değil, boş, 20'den fazla, alan türü yanlış) sunucu `error` `badMessage` döner, hiçbirini
  saklamaz, `eventsAck` göndermez.
- Sunucu cihaz başına son 500 olayı saklar, eskiler düşer.

| code | Ne zaman | a | b |
|---|---|---|---|
| `boot` | her açılış | reset sebebi (0 power, 1 software, 2 panic, 3 watchdog, 4 brownout, 5 usb, 6 other) | fw sürümü `major*10000+minor*100+patch` |
| `nfcLost` | okuyucu kayboldu | sebep (1 I2C hatası, 2 SCL takılı, 3 alan açılamadı, 4 açılışta yok) | bu açılıştaki reset sayısı |
| `nfcBack` | okuyucu geri geldi | kayıp süresi sn | IRQ kullanımı 0/1 |
| `wifiDown` | WiFi koptu | 0 | 0 |
| `wifiUp` | WiFi bağlandı | rssi | kopuk kalınan sn |
| `wsDown` | sunucu bağlantısı koptu | kapanış kodu (yoksa 0) | 0 |
| `wsUp` | `welcome` alındı | kopuk kalınan sn | 0 |
| `timeSet` | saat ilk kez öğrenildi | 1 ntp, 2 sunucu | 0 |
| `queueFull` | kuyruk dolu, okutma reddedildi | 0 | 0 |
| `queueWiped` | kuyruk silindi (0.6.0'dan itibaren yalnız "Cihazı sıfırla"; eski sürümlerde açılışta bozukluk) | bit0 corrupt, bit1 cursor, bit2 gap | 0 |
| `queueGap` | açılışta kuyruk sırasında boşluk / düzensizlik; kayıtlar korunur | bit0 gap, bit1 cursor | 0 |
| `queueBadSlot` | bozuk (CRC tutmayan) kayıt atlandı, gönderilmedi | atlanan kayıt sayısı | 0 |
| `queueRebuilt` | açılışta kuyruk yapısı bozuktu, kayıtlar kurtarılıp yeniden yazıldı | kurtarılan kayıt | kaybedilen kayıt |
| `rosterError` | personel listesi hatası | 0 | 0 |
| `enrollTimeout` | tanımlama okutmasına 5 sn cevap gelmedi | 0 | 0 |
| `lowHeap` | boş bellek 40 KB altına indi (açılış başına bir kez) | boş bayt | 0 |

Sunucu bilinmeyen `code`'u reddetmez, olduğu gibi saklar (yeni sürümler kod ekleyebilir).

### 2.8 Komutlar — `command` → `ack`

```json
{ "t": "command", "d": { "commandId": "c_51", "name": "reboot", "args": {} } }
{ "t": "ack", "d": { "commandId": "c_51", "ok": true } }
```

| name | args | Not |
|---|---|---|
| `reboot` | — | `ack` sonra yeniden başlar |
| `identify` | — | Ekran yanıp söner + bip (hangi cihaz?) |
| `unpair` | — | NVS'teki token/qrSecret silinir, kurulum ekranı |
| `report` | — | (v3) `ack` sonra hemen `report` gönderir (panelde "durumu yenile") |

Başka komut adı yoktur: **uzaktan güncelleme komutu (`otaUpdate`) v1'de kaldırıldı**; güncelleme yalnız panelin USB güncelleme
sayfasından yapılır. Cihaz bilinmeyen `name` için `ack` ile `ok: false` döner ve bir şey yapmaz. `unpair` için sunucu
`ack` `ok: true` gelince token'ı geçersiz kılar ve bağlantıyı `4401` ile kapatır.

### 2.9 Durum raporu — `report` (cihaz → sunucu)

v3: `welcome` (ve varsa liste/`dayState`) sonrasında bir kez, sonra **15 dk'da bir**, bir de `report` komutuyla.
(v1/v2 cihazlar 60 sn'de bir kısa rapor yollar: `rssi, freeHeap, freePsram, queueLength, uptimeSec, nfcOk, fw`.)

```json
{ "t": "report", "d": {
  "fw": "0.4.0", "bootId": 412, "uptimeSec": 3600, "resetReason": "power",
  "roster": { "version": 12, "count": 18, "syncedAt": "2026-11-11T05:40:00Z" },
  "queue": { "pending": 0, "oldestAt": null, "freeSlots": 3810 },
  "today": { "scans": 23 },
  "net": { "ssid": "Magaza", "rssi": -63, "localIp": "192.168.1.40", "wsReconnects": 1 },
  "time": { "source": "ntp", "syncedAt": "2026-11-11T05:39:58Z" },
  "hw": { "nfcOk": true, "nfcResets": 0, "freeHeap": 81234, "minFreeHeap": 60211, "freePsram": 7340032 },
  "config": { "brightness": 80, "volume": 60 }
} }
```
- `resetReason`: `power` (elektrik/ilk açılış), `software` (yeniden başlat komutu, menü), `panic` (çökme),
  `watchdog`, `brownout` (voltaj düşmesi), `other`.
- `queue.oldestAt`: en eski gönderilmemiş okutmanın zamanı (yoksa `null`). `wsReconnects`, `nfcResets` bu açılıştan beri.
- `time.source`: `ntp` / `server` / `none`.
- **Sunucu:** `roster.version` kendi sürümünden farklıysa tam liste gönderir (periyodik kontrol). Son raporu saklar;
  panel uyarıları (panel işi): eski sürüm (`fw < firmware.latest`), liste farklı, `oldestAt` 1 günden eski, bugün
  3'ten fazla `panic`/`watchdog`/`brownout`, `nfcOk: false`, `rssi < -75`, 20 dk'dır rapor yok.

### 2.10 Hata — `error` (sunucu → cihaz)

```json
{ "t": "error", "d": { "code": "badMessage", "message": "..." } }
```
Cihaz kaydeder, bağlantıyı kesmez.

## 3. QR biçimi

```
<qrBaseUrl><deviceId>.<window>.<sig>
ör. https://<host>/k/K7Q2.88512345.Xb3kP0aZ19qLm2Rt
```

- `window = floor(unixSaniye / periodSec)` (varsayılan `periodSec = 20`).
- `sig = base64url( HMAC-SHA256( qrSecret, ASCII("<deviceId>.<window>") ) )` → ilk **16 karakter** (96 bit).
- HMAC anahtarı `qrSecret`'in base64url **çözülmüş** 32 baytıdır (metin hali değil).
- Cihaz bunu internetsiz, kendi saatiyle hesaplar. Saat alınmadıysa QR **gösterilmez**.

## 4. Sunucu tarafı yükümlülükler (panel uygular, cihaz bunlara güvenir)

- **QR doğrulama:** imza doğru; `window` ∈ {şimdiki − 1, şimdiki, şimdiki + 1}; aynı personel aynı `window`'u
  bir kez kullanır (aynı QR'ı farklı personeller kullanabilir).
- **Aynı ağ kuralı:** telefonun isteğindeki dış IP = cihazın **şu anki** WebSocket bağlantısının dış IP'si.
  Cihaz bağlı değilse QR girişi reddedilir. IPv6/IPv4 farkı yüzünden QR giriş isteği **yalnız A kaydı (IPv4) olan
  bir alt alan adına** gitmeli (ayrıntısı panelde). Sahte sunucu yerel ağda çalıştığı için iki IP de özel adresse
  "aynı /24 alt ağ" kontrolü yapar; panelde kural değişmez.
- **Kimlik:** telefondan gelen istekte personel kimliği oturumdan çıkarılır, istekten alınmaz.
- Başarılı QR girişi cihaza `checkin` olarak iletilir. Cihaz `hello`'da `qr` yeteneği bildirmediyse ya da `config.qr.enabled`
  `false` ise QR girişi reddedilir.
- Kayıt kuralları: hareket personele bağlı; gün = Europe/Istanbul; sıra ile giriş/çıkış; 60 sn çift okuma;
  gün sonunda tek kalan "çıkış eksik". Elle ekleme/düzeltme kimin yaptığıyla kayıt altında.
- Her cihaz isteği (reddedilenler dahil) teşhis için günlüğe yazılır, 30 günde temizlenir.
- Cihazın çevrimiçi durumu, son görülme zamanı, son `report` panelde görünür.
- **Olay günlüğü (§2.13):** `events` yeteneğini bildiren cihazdan gelen olaylar `(deviceId, boot, id)` ile tekilleştirilerek
  saklanır (cihaz başına son 500), her `events` mesajına (yinelenen olaylar dahil) `eventsAck {upTo}` dönülür; ack
  gelmezse cihaz yeniden gönderir. Bilinmeyen `code` reddedilmez. `queueBadSlot`, `queueRebuilt` (b > 0) ve `queueWiped`
  kayıp okutma demektir: panelde cihaz uyarısı olarak gösterilmeli.
- **Yönetim PIN'i (karar 2026-11-14):** PIN cihaz eklerken zorunludur (panel 4-6 hane üretebilir ya da yönetici girer) ve
  panelde yetkili kullanıcıya **her zaman okunur biçimde gösterilir** (panelde şifreli saklanır, düz metin loga yazılmaz).
  Cihaza yalnız `adminPin { salt, hash, length }` gider (§2.5). Unutulan PIN panelden bakılır ya da değiştirilir; USB
  sayfasında PIN sıfırlama yoktur. Cihaz davranışı değişmez: `adminPin` gelmemişse menü PIN'siz açılır (cihaz hiç kilitlenmez);
  panel bunu PIN zorunluluğuyla önler.
- **`firmware` kapsamı (karar 2026-11-14):** `latest` / `min` panelde **tüm cihazlar için tek değer** tutulur; panel
  "güncel olmayan cihazlar" listesini `hello.fw` ile karşılaştırarak gösterir.

## 5. Açık noktalar

v0'daki iki madde kapandı (WebSocket kütüphanesi seçildi ve yamalandı, PRD §6.5; `otaUpdate` kaldırıldı). v1'de gerçekten açık kalanlar,
hepsi **panel tarafı** ya da cihaz kararı bekleyen ayrıntıdır:

PIN sıfırlama, cihaz eklerken PIN ve `firmware` kapsamı 2026-11-14'te kapandı (§4).

- **USB güncelleme sayfası** (panel): Web Serial ile yükleme akışı (`firmware/tests/web-yukleme` örnek).
- **Kuyruk boşaltma hızı:** ölçüldü (2026-11-14, sahte sunucu): ~1,4 kayıt/sn, sebep cihaz tarafında araştırılıyor (BULGULAR
  B52). Sunucu tarafında değişiklik gerekmez; gerekirse sonradan sınırlı paralellik eklenir (kırıcı değil).
