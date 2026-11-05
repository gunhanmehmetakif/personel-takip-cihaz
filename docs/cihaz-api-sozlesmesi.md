# Cihaz ↔ Sunucu Sözleşmesi — v0 (taslak)

Personel takip cihazı (JC4827W543 + PN532) ile Kodbox sunucusu arasındaki **tek** sözleşme.
Cihaz bu belgeye göre yazılır; panel (`kodbox_entegre`) bu belgeye göre uygular.
v0 taslaktır: cihaz sahte sunucuya karşı çalıştıktan sonra **v1** olarak kesinleşir ve panel projesine kopyalanır.
Kırıcı değişiklik yolu değiştirir (`/api/device/v2/...`).

Gerekçeler: `docs/PRD.md` §6.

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

Hatalar: `400` biçim hatası · `404` kod yok / süresi geçmiş / kullanılmış · `429` çok deneme (IP başına 10 dk'da 5).

## 2. WebSocket — `wss://<host>/api/device/v1/ws`

### 2.1 Bağlanma

- Başlık: `Authorization: Bearer <token>`.
- El sıkışmada `401` → token geçersiz: cihaz "Eşleşme geçersiz" gösterir, kurulum ekranına döner, **yeniden denemez**.
- Bir cihazın aynı anda **tek** bağlantısı olur; yeni bağlantı eskisini `4409` ile kapatır.
- Sunucu bağlantının gerçek dış IP'sini kaydeder (Traefik `X-Forwarded-For`). QR'daki aynı ağ kuralı bunu kullanır (§4).

### 2.2 Çerçeve ve zarf

- Metin çerçevesi, çerçeve başına tek mesaj, en fazla 4 KB.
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
  | 4426 | Protokol sürümü desteklenmiyor | "Güncelleme gerekli" ekranı, 10 dk'da bir dener |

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

Sunucu `welcome` ile cevap verir (tam durum dahil):
```json
{ "t": "welcome", "d": {
  "serverTime": "2026-11-05T06:00:03Z",
  "deviceName": "Mağaza Girişi",
  "state": { ...§2.5... }
} }
```

`hello` gelmeden başka mesaj işlenmez; 10 sn içinde `hello` gelmezse sunucu bağlantıyı kapatır.

### 2.5 Durum (`state`) — sunucu yazar, cihaz uygular

Sunucu durum her değiştiğinde **tam** durumu gönderir; cihaz yalnız `version` kendisininkinden büyükse uygular.

```json
{ "t": "state", "d": {
  "version": 18,
  "mode": "normal",
  "enroll": null,
  "config": {
    "displayName": "Dağcı Doğal",
    "brightness": 80,
    "volume": 60,
    "resultScreenSec": 3,
    "qr": { "enabled": true, "periodSec": 20 },
    "adminPin": { "salt": "<base64url>", "hash": "<base64url SHA-256(salt‖pin)>" }
  }
} }
```

Kart tanımlama modunda:
```json
"mode": "enroll",
"enroll": { "sessionId": "en_9f3a", "staffName": "Ahmet Yılmaz", "expiresAt": "2026-11-05T06:01:03Z" }
```

- `adminPin.hash` = SHA-256( salt'ın çözülmüş baytları ‖ PIN'in ASCII rakamları ), base64url.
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
- Saat alınamadıysa `scannedAt: null` gönderilmez; okutma kuyrukta bekler, saat alınınca
  `scannedAt = senkronZamanı − (senkronUptime − uptimeMs)` ile doldurulur. Saat alınmadan cihaz yeniden başladıysa
  okutma `scannedAt: null, timeUnknown: true` ile gönderilir (sunucu kaydı hareket olarak yazmaz, yöneticiye gösterir).

```json
{ "t": "scanResult", "d": {
  "scanId": "412-000127",
  "status": "recorded",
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
- **Kuyruk boşaltma:** bağlantı gelince kayıtlar **sırayla, tek tek** (`queued: true`) gönderilir; her biri
  `scanResult` alınınca kuyruktan silinir. Sonuçlar ekranda gösterilmez.

### 2.7 Telefonla giriş bildirimi — `checkin` (sunucu → cihaz)

```json
{ "t": "checkin", "d": { "staffName": "Ayşe Demir", "direction": "in", "at": "2026-11-05T06:02:10Z", "source": "qr" } }
```
Cihaz sonuç ekranını gösterir. Geçici bildirimdir; cihaz o an bağlı değilse tekrar gönderilmez.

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
| `otaUpdate` | `{ version, url, sha256, size }` | **Taslak (C5).** İmzalı yazılım, HTTPS indirme, açılış testi geçmezse eski sürüme dönüş |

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
- Başarılı QR girişi cihaza `checkin` olarak iletilir.
- Kayıt kuralları: hareket personele bağlı; gün = Europe/Istanbul; sıra ile giriş/çıkış; 60 sn çift okuma;
  gün sonunda tek kalan "çıkış eksik". Elle ekleme/düzeltme kimin yaptığıyla kayıt altında.
- Her cihaz isteği (reddedilenler dahil) teşhis için günlüğe yazılır, 30 günde temizlenir.
- Cihazın çevrimiçi durumu, son görülme zamanı, son `report` panelde görünür.

## 5. Açık noktalar

- WebSocket istemci kütüphanesi C1'de doğrulanacak (bkz. PRD §6.5). Sözleşmeyi etkilemez.
- `otaUpdate` ayrıntıları (imza anahtarı yönetimi, indirme ucu) C5'te yazılacak.
