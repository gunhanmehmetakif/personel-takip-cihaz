# Cihaz ↔ Sunucu Sözleşmesi — v2

Personel takip cihazı (JC4827W543 + PN532) ile Kodbox sunucusu arasındaki **tek** sözleşme.
Cihaz bu belgeye göre yazılır; panel (`kodbox_entegre`) bu belgeye göre uygular.
v2 belgesi, `localRoster` yeteneğiyle görüşülen ek mesajları ve `staffId` alanını tanımlar. Mevcut eşleştirme ve WebSocket yolları `/api/device/v1/...` olarak kalır: yeni mesajlar yalnız yeteneği bildiren cihaza gönderilir, ek alanlar kırıcı değildir. Eski cihazlar v1 akışını kullanmaya devam eder. Kırıcı bir protokol değişikliği olursa yol `/api/device/v2/...` olur.

Gerekçeler: `docs/PRD.md` §6 ve §8 (karar kaydı).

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
  "model": "JC4827W543", "fw": "0.1.0", "capabilities": ["nfc", "qr", "audio"],
  "deviceTime": "2026-11-05T09:00:03+03:00", "timeSynced": true,
  "bootId": 412, "queueLength": 3, "stateVersion": 17,
  "rssi": -61, "localIp": "192.168.1.40"
} }
```

`capabilities` (v1 kümesi): `"nfc"` (kart okuyucu), `"qr"` (ekranda QR gösterebilir), `"audio"` (ses). v2'de isteğe bağlı `"localRoster"` eklenir. Sunucu `qr` yoksa o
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
- Cihazdaki İptal düğmesi: `{ "t": "enrollCancel", "d": { "sessionId": "en_9f3a" } }`.

### 2.6 Kart okutma — `scan` → `scanResult`

```json
{ "t": "scan", "d": {
  "scanId": "412-000127",
  "uid": "04A1B2C3D4E5F6",
  "scannedAt": "2026-11-05T09:00:05+03:00",
  "bootId": 412, "uptimeMs": 183220,
  "queued": false
} }
```

- `scanId` cihazda tekildir (`<bootId>-<sıra>`), kuyruğa da bu kimlikle yazılır.
- **Rastgele UID gönderilmez:** 4 baytlık ve ilk baytı `0x08` olan UID'ler (telefonlar, bazı kartlar her dokunuşta
  yeni UID üretir) cihazda reddedilir; `scan` mesajı oluşmaz, kuyruğa yazılmaz, ekranda "Bu kart kullanılamaz"
  görünür. Sunucu yine de böyle bir UID alırsa `rejected` döner.
- Yeni firmware NTP veya `welcome` ile saat öğrenmeden normal ya da tanımlama okutmasını kabul etmez ve kuyruğa yeni saatsiz kayıt yazmaz. RTC kullanılmaz. Önceki firmware'in kuyruğunda bulunan saatsiz okutmaların `bootId`/`uptimeMs` ile aynı açılışta zamanının hesaplanması ve yeniden başlatma sonrası `scannedAt: null, timeUnknown: true` olarak gönderilmesi değişmez; sunucu bunları hareket olarak yazmaz, yöneticiye gösterir. Kuyruktaki diğer eski kayıtlar da aynen gönderilir.

```json
{ "t": "scanResult", "d": {
  "scanId": "412-000127",
  "status": "recorded",
  "staffId": "st1",
  "staffName": "Ahmet Yılmaz",
  "direction": "in",
  "recordedAt": "2026-11-05T06:00:05Z"
} }
```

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
- **Zaman:** `queued: false` ise hareket zamanı = sunucunun alış zamanı (cihaz saati ayrıca saklanır).
  `queued: true` ise hareket zamanı = `scannedAt`.
- **Kart sahibi:** kart, hareket zamanında kime tanımlıysa ona yazılır (kart geçmişine göre).
- **Tanımlama modu:** yalnız `queued: false` okutma tanımlama sayılır; kuyruktan gelen okutma hiçbir zaman tanımlama değildir.
- **Zaman aşımı:** cihaz 3 sn içinde `scanResult` alamazsa "Kaydedildi" gösterir, okutmayı kuyruğa alır (aynı `scanId`).
- **Yerel sonuç:** Cihaz yerel listeyle ad ve yön gösterecekse, sonucu ancak okutma kuyruk flash'ına başarıyla yazıldıktan sonra gösterir. Liste yoksa saat mevcutken eski sunucu bekleme ekranı akışı kullanılabilir; saat yoksa hiçbir normal/tanımlama okutması kabul edilmez.
- **Zaman kuralı (7 gün / 5 dk):** yalnız `queued: true` okutmaya uygulanır (`queued: false`'ta hareket zamanı sunucu saatidir).
- **`timeUnknown: true`:** `rejected` (mesajla) döner, hareket yazılmaz, yöneticiye gösterilir.
- **60 sn çift okuma:** aynı personelin zamanda **önce ya da sonra** 60 sn'den yakın hareketi varsa (geç gelen kuyruk okutması
  mevcut hareketin hemen öncesine düşebilir) `duplicate` döner ve o hareketin yönü verilir. QR için de geçerlidir.
- **Yön hesabı:** geç gelen `queued` okutma araya girerse o günün yönleri zaman sırasına göre baştan hesaplanır (tek/çift
  sırası). Daha önce cihaza verilmiş `scanResult`'lar değişmez (ilk sonuç kuralı); panel düzeltilmiş yönü gösterir.
- **Tanımlama kuralları:** `enrollConflict` sonrası tanımlama modu **açık kalır** (başka kart denenebilir);
  `alreadyAssigned` başarı sayılır ve mod kapanır. Kartın mevcut sahibi **pasifse** kart yeni kişiye geçer, aktifse
  çakışma; kişinin eski kartı kapatılır. Atama geçmişi yeniden yazılmaz; atama aralığı yarı açıktır `[başlangıç, bitiş)`.

**Cihaz davranışı (sunucu bunlara güvenir):**
- **Canlı sonuç yalnız kuyruk boşken:** kuyrukta kayıt varsa yeni okutma da sıraya eklenir (`queued: true`), ekranda
  "Kaydedildi" gösterilir; canlı `scan` (`queued: false`) yalnız kuyruk boşken gönderilir. Böylece sıra bozulmaz.
- **Eşleşmemişken okutma kuyruğa yazılmaz:** token yoksa cihaz "EŞLEŞME YOK" ekranı gösterir; `scan` oluşmaz, kuyruğa yazılmaz.
  (Eşleşmiş ama çevrimdışı cihaz kuyruğa yazar.)
- **Kuyruk boşaltma:** bağlantı gelince kayıtlar **sırayla, tek tek** (`queued: true`) gönderilir; her biri
  `scanResult` alınınca kuyruktan silinir. Sonuçlar ekranda gösterilmez.

### 2.7 Telefonla giriş bildirimi — `checkin` (sunucu → cihaz)

```json
{ "t": "checkin", "d": { "staffId": "st2", "staffName": "Ayşe Demir", "direction": "in", "at": "2026-11-05T06:02:10Z", "source": "qr" } }
```
Cihaz sonuç ekranını gösterir. Geçici bildirimdir; cihaz o an bağlı değilse tekrar gönderilmez.
v2'de `d.staffId` de bulunur (ör. `"st2"`); `staffName` ve `direction` korunur. `scanResult` için de aynı kimlik alanı geçerlidir. Cihaz RAM'deki yerel yön gösterimini bu sunucu sonuçlarıyla düzeltebilir; `scanResult` her zaman son sözdür.

### 2.11 Yerel personel listesi — `localRoster`

Yalnız `hello.capabilities` içinde `localRoster` bildiren cihaza `welcome` hemen ardından tam liste gönderilir. Liste yalnız kimlik, ad, aktiflik ve kart UID'lerini içerir; günlük hareket alanı içermez. Sunucu her bağlantıda güncel tam listeyi otorite sayar. Yeniden başlatılan sunucunun daha düşük sürümlü tam listesi de kabul edilir; bundan sonra eski delta uygulanmaz.

```json
{ "t": "rosterSnapshot", "d": { "version": 4, "staff": [
  { "id": "st1", "name": "Ahmet Yılmaz", "active": true, "cards": ["04A1B2C3D4E5F6"] }
] } }
```

Kişi nesnesinde isteğe bağlı `"birthday": "MM-DD"` (ör. `"03-15"`) alanı bulunabilir. Yalnız gün/ay taşınır, **yıl yoktur** (veri azaltma). Alan yoksa ya da boş string ise kutlama yoktur; sunucu boş alanı hiç göndermez (`rosterSnapshot`, `rosterDelta.upsert`). Alan kırıcı değildir: eski cihaz bilmediği alanı yok sayar. Geçerlilik: ay `01-12`, gün o ayın gün sayısı içinde (Şubat için `29`'a kadar geçerli); `3-5`, `13-01`, `02-30`, `abc` geçersizdir. Geçersiz değeri sunucu doğrulamada reddeder (atomik), cihaz da snapshot/deltayı geçersiz sayar (önceki geçerli cache korunur). Doğum günü yalnız değişirse de o kişi için delta üretilir. Alan kişi başına ~19 bayt ekler; tipik kayıt (kısa kimlik, ~20 karakterlik ad, 1 kart, doğum günü) ~105 bayttır, 32 kişi 3584/4096 sınırına sığar ama sınıra yaklaşır.

Boş `staff: []` geçerlidir. `id` en fazla 31, `name` en fazla 63 UTF-8 bayttır; en fazla 32 kişi ve kişi başına 4 UID bulunur. UID 4/7/10 baytlık büyük harf hex biçimindedir; 4 baytlı `08` ile başlayan rastgele UID yasaktır. Kimlikler tekildir, UID yalnız tek kişiye aittir. `{version,staff}` JSON temsili UTF-8 olarak en fazla 3584 bayt, her WebSocket mesajı en fazla 4096 bayttır. Bu sınırlar 150 kişi kapasitesi iddiası değildir. Tüm liste geçerli olmadan cihaz değişikliği uygulamaz; geçersiz veya kapasiteyi aşan mesaj sessizce kesilmez. Cihaz liste sorunu gösterir ve önceki geçerli cache'i korur. Sunucu da snapshot depolama sınırını aşan veriyi göndermek yerine `rosterError` yollar.

Yönetim panelinde ad, aktiflik veya kart değişince sunucu ardışık sürümlü delta yollar:

```json
{ "t": "rosterDelta", "d": { "baseVersion": 4, "version": 5,
  "upsert": [{ "id": "st1", "name": "Ahmet Yılmaz", "active": false, "cards": [] }],
  "removed": ["st2"] } }
```

`upsert` tam kişi nesneleridir. Kart A kişisinden B kişisine geçerse ikisi tek atomik deltada yer alır. Personel silme `removed` ile desteklenir. Cihaz yalnız `baseVersion` kendi sürümüne eşitse ve `version = baseVersion + 1` ise deltanın tamamını doğrulayıp uygular; eski/tekrar delta yok sayılır. Sürüm uyuşmazlığında `{ "t": "rosterSync", "d": {} }` gönderir; sunucu tam `rosterSnapshot` döndürür. Değişiklik yoksa kalıcı cache yeniden yazılmaz. Liste/çerçeve hatasında `{ "t": "rosterError", "d": { "code": "invalidRoster", "message": "..." } }` gönderilir ve cihaz sorunu gösterir. Sunucu 4096 baytı aşan roster mesajı göndermez; sahte yönetim geçersiz değişikliği atomik reddeder.

Yerel yön yalnız RAM gösterimidir: Europe/Istanbul gününde kişi başına ilk okutma `in`, sonraki `out`; 60 saniye içindeki tekrar yönü değiştirmez. Açılışta ve gün değişince sıfırlanır. Günlük geçmiş çekme veya senkronizasyon mesajı yoktur. Bu nedenle aynı gün reset sonrasında ilk yerel yön sunucudaki yönden farklı olabilir; sonraki `scanResult` ve QR `checkin` içindeki `staffId`/`direction` RAM gösterimini düzeltebilir. Gecikme ölçümü yapılmaz.

#### Doğum günü kutlaması

- Europe/Istanbul gününün gün/ayı kişinin `birthday` değeriyle eşleşirse, kişi başına o günün **ilk girişinde** (çıkışta değil) kutlama ekranı ve ses gösterilir. Aynı gün tekrar girişte kutlama tekrarlanmaz (yalnız RAM; açılışta ve gün değişince sıfırlanır).
- Saat bilinmiyorsa kutlama yapılmaz.
- 29 Şubat doğum günü artık yıl değilse 28 Şubat'ta kutlanır.
- Kutlama iş kararı değildir; kayıt, kuyruk ve sunucu akışını etkilemez.
- Cihaz kişiyi `staffId` ile listeden bulur; bu yüzden kutlama için v2 `staffId` içeren `scanResult` / `checkin` gerekir. `staffId` yoksa kutlama yapılmaz.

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

Başka komut adı yoktur: **uzaktan güncelleme komutu (`otaUpdate`) v1'de kaldırıldı**; güncelleme yalnız panelin USB güncelleme
sayfasından yapılır. Cihaz bilinmeyen `name` için `ack` ile `ok: false` döner ve bir şey yapmaz. `unpair` için sunucu
`ack` `ok: true` gelince token'ı geçersiz kılar ve bağlantıyı `4401` ile kapatır.

### 2.9 Durum raporu — `report` (cihaz → sunucu, 60 sn'de bir)

```json
{ "t": "report", "d": { "rssi": -63, "freeHeap": 81234, "freePsram": 7340032, "queueLength": 0, "uptimeSec": 3600, "nfcOk": true, "fw": "0.1.0" } }
```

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

## 5. Açık noktalar

v0'daki iki madde kapandı (WebSocket kütüphanesi seçildi ve yamalandı, PRD §6.5; `otaUpdate` kaldırıldı). v1'de gerçekten açık kalanlar,
hepsi **panel tarafı** ya da cihaz kararı bekleyen ayrıntıdır:

- **USB güncelleme sayfası** (panel): Web Serial ile yükleme akışı ve **yönetim PIN'i sıfırlama** adımı (unutulan PIN
  yalnız buradan sıfırlanır). Sıfırlamanın cihazda nasıl uygulanacağı (NVS'teki PIN verisinin silinmesi mi, panelden yeni
  `adminPin` mi) bu sayfa yazılırken belirlenir.
- **Cihaz eklerken PIN:** PRD önerisi PIN'in cihaz eklerken zorunlu olması. Sözleşmede `adminPin` her zaman gönderilen alan
  sayılır; `adminPin` yoksa cihazın yönetim menüsünü açıp açmayacağı kararlaştırılmadı.
- **`firmware` kapsamı:** `latest` / `min` panelde cihaz başına mı, tüm cihazlar için tek mi tutulur (sözleşme yalnız
  cihaza giden değeri tanımlar); "güncel olmayan cihazlar" listesi panel arayüzüdür.
- **Kuyruk boşaltma hızı:** tek tek gönderim büyük kuyruklarda (yüzlerce kayıt) ölçülmedi; gerekirse v1.x'te sınırlı paralellik
  eklenir (kırıcı değil).
