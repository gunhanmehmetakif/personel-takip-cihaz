# Panel devri: cihaz tarafını Kodbox paneline bağlama

Bu dosya panel projesinde (`C:\Users\MehmetAkif\projeler\kodbox_entegre`) çalışacak yapay zekâya verilir.
Cihaz yazılımı **0.6.0 (sözleşme v3 + eki, yerel öncelikli)** sahte sunucuya karşı ve kartta doğrulandı (v3: 2026-11-11;
olay günlüğü 2026-11-13; kuyruk güvenliği 2026-11-14).
Panelin görevi, sahte sunucunun yaptığını gerçek veritabanı ve kullanıcı arayüzüyle yapmak.

Not: eski `kodbox-entegre` (tireli) klasörü kullanılmaz, eski sistemden veri ya da kod alınmaz.

## v3'te değişen düşünce (önce bunu anla)

- **Cihaz sonucu kendisi gösterir.** Kart okutulunca cihaz kaydı kendi kuyruğuna yazar, adı ve GİRİŞ/ÇIKIŞ'ı kendi
  personel listesinden ve kendi "günün sayımı"ndan anında gösterir, kaydı arkadan sunucuya yollar. İnternet yokken de
  böyle çalışır. **Sunucu kaydı yazar ve son sözü söyler** (yön, 60 sn, kart sahibi); cihazın sayımını `today` /
  `dayState` ile düzeltir.
- **Cihaz, panelden personel listesi gelmeden kart kabul etmez** ("Liste bekleniyor"). Saat de gelmeden kabul etmez
  (saat modülü yok; saat NTP'den ya da `welcome`'dan). Yani panel v3 liste mesajlarını göndermezse cihaz kullanılamaz.
  Eşleştirme sıfırlanınca cihazdaki liste silinir: ilk bağlantıda tam liste mutlaka gitmeli.
- Mağaza başına **tek cihaz**, liste en çok **50 kişi**, gün **00:00'da** başlar (Europe/Istanbul; gece vardiyası yok).
- Canlı cevap beklenen tek okutmalar: tanımlama modu ve (bağlıyken) listede olmayan kart.

## Okunacak kaynaklar (cihaz reposu: `C:\Users\MehmetAkif\claude\personel-takip-sistemi`)

| Kaynak | Ne işe yarar |
|---|---|
| `docs/cihaz-api-sozlesmesi.md` (**v3**) | **Tek doğru kaynak.** Çelişkide sözleşme kazanır. Önce başındaki "v2 → v3 değişiklikleri", sonra §2.4, §2.6, §2.11, §2.12, §2.9 ve §4 |
| `tools/mock-server/src/core.js` | İş kuralları: eşleştirme, okutma → yön, 60 sn, kuyruk zaman kuralları, kart geçmişi, tanımlama, liste sürümü ve delta, `today` / `dayState`, tanımsız okutmalar ve sonradan atama, elle hareket, rapor uyarıları |
| `tools/mock-server/src/app.js` | HTTP + WebSocket uçları ve mesaj sırası: `hello` → `welcome` → `rosterSnapshot` parçaları → `dayState` → `report`; `rosterSync`, `report` kaynaklı liste gönderimi, komutlar, QR giriş sayfası |
| `tools/mock-server/src/qr.js`, `semver.js` | QR imzası (HMAC-SHA256, anahtar `qrSecret`'in base64url-çözülmüş 32 baytı); sürüm karşılaştırma |
| `tools/mock-server/test/contract.test.js` | **94 sözleşme testi** (`npm test`). **Kabul ölçütü:** panel bu senaryoların hepsini aynı sonuçla geçmeli; testleri panelin adresine karşı çalışacak şekilde uyarla |
| `tools/mock-server/web/admin.html` | Yönetim sayfası örneği: durum kartı + uyarılar, tanımsız okutmalar, yön uyuşmazlıkları, elle hareket, liste düzenleme |
| `firmware/tests/web-yukleme/` | Tarayıcıdan USB ile yazılım yükleme örneği (ESP Web Tools 10.4.0) |
| `docs/PRD.md` §6.4, §8 | Ürün kararları (tarihli) |

Sahte sunucu: `cd tools/mock-server && npm install && npm start` (yönetim `http://localhost:8080/yonetim`, simülatör
`npm run sim`).

## Panelde yapılacaklar

1. **Cihaz ekleme ve eşleştirme:** panelden 8 haneli, 10 dk geçerli, tek kullanımlık kod; `POST /api/device/v1/pair`
   token + `qrSecret` + başlangıç `state` döner (§1). Cihaz bir mağazaya bağlanır; listesi o mağazanın personelidir.
2. **WebSocket ucu:** cihaz başına tek bağlantı (yenisi eskisini `4409` ile kapatır), Bearer token, ping/pong.
   `hello`'dan `fw`, `capabilities`, `rosterVersion` okunur (§2.1-2.4). `capabilities` içinde `localResult` varsa v3
   akışı. (Sahada `localResult`'suz eski sürüm yok; v1 akışı yalnız sözleşme gereği, önceliği düşük.)
3. **Bağlanınca sıra:** `welcome` → (`hello.rosterVersion` sunucudakinden farklı ya da `null` ise) tam liste parçaları
   → `dayState` → cihaz `report` gönderir (§2.4).
4. **Personel listesi (§2.11):**
   - Liste **sürümü** panelde liste her değiştiğinde 1 artar ve **kalıcıdır** (sunucu yeniden başlasa da düşmez).
   - Tam liste `rosterSnapshot` parçalarıyla gider: her WebSocket mesajı ≤ 4096 bayt, en çok 8 parça, bir kişi tek
     parçada, parçalar sırayla. Bütün listenin JSON'u ≤ 16384 bayt.
   - Kişi: `id` (1-31 bayt), `name` (1-63 bayt), `active`, `cards` (0-4 UID, bir UID tek kişide; `08…` ile başlayan
     4 baytlık rastgele UID yasak), isteğe bağlı `birthday`.
   - Değişiklikte hemen `rosterDelta` (`baseVersion`, `version = baseVersion + 1`, `upsert` tam kişi, `removed`).
     Kart A'dan B'ye geçerse ikisi aynı deltada. Delta 4096 bayta sığmazsa tam liste gönder.
   - Cihaz `rosterSync` isterse tam liste; `report.roster.version` farklıysa tam liste (15 dk'lık kontrol).
   - Cihaz `rosterError` gönderirse panelde göster (liste uygulanmadı, cihaz eski listeyle çalışıyor).
   - **50 sınırı:** panel bir mağazaya 51. kişiyi atamayı reddeder; sınırı aşan liste hiç gönderilmez.
5. **Doğum günü:** Kodbox'taki doğum tarihinden **yılı atıp** `"MM-DD"` olarak kişi nesnesine `birthday`. Tarih yoksa,
   geçersizse ya da kişi kutlama istemiyorsa alan hiç gönderilmez. Yıl asla gönderilmez.
6. **Okutma işleme (§2.6):** `scan` → `scanResult`. Hareket zamanı = `scannedAt` (cihazın gösterdiği an); 7 günden eski /
   5 dk'dan ileri `rejected`. `(deviceId, scanId)` tekil, tekrar gelirse ilk sonuç aynen döner. Kayıt personele bağlı
   (kart geçmişi `[başlangıç, bitiş)`). 60 sn kuralı önce/sonra. Geç gelen kayıtta o gün yeniden hesaplanır, verilmiş
   sonuçlar değişmez. `staffId` olan her sonuçta **`today`** (§2.12). `shownDirection` sunucunun yönünden farklıysa
   teşhis için kaydet ve panelde "yön uyuşmazlığı" olarak göster (kayıt sunucunun yönüyle kalır).
7. **Tanımsız ve pasif okutmalar:** listede olmayan kart da kuyruğa yazılıp gelir. Kart okutma anında kimseye tanımlı değilse `unknownCard`
   döner ve okutma **"tanımsız okutmalar"** listesine düşer; yönetici kartı bir kişiye atayıp o okutmayı kendi zamanıyla
   hareket olarak işleyebilir (sonra `dayState`). Kart artık birinde ise (cihaz listesi eskimiş) normal kayıt yapılır;
   cihaz bu durumda `rosterSync` ister.
8. **Günün sayımı (§2.12):** `scanResult` ve `checkin` içinde `today = {date, count, lastAt}`; `date` her zaman
   sunucunun bugünü. `dayState` (bugün hareketi olan herkes): her bağlantıda, elle ekleme/silme/düzeltmede, tanımsız
   okutma işlenince, geç kayıt yön sırasını değiştirince; `scanResult`'tan sonra, işlem başına bir tane.
9. **Kart tanımlama:** panelde başlatılır (personel seçilir), cihaz tanımlama moduna girer; okutma `queued: false`
   ile canlı gelir. Oturum açık değilken gelen `queued: false` → `rejected`. Çakışma / pasif sahip kuralları §2.6.
   Atama sonrası `rosterDelta`.
10. **Telefonla QR giriş (§2.7, §3, §4):** imza ve zaman penceresi, aynı ağ kuralı, personel kimliği oturumdan; başarıda
    cihaza `checkin` (+ `today`). `qr` yeteneği yoksa ya da `config.qr.enabled` false ise kapalı.
11. **Durum (`state`, §2.5):** cihaz adı, mod, parlaklık, ses, sonuç süresi, QR, `config.adminPin = {salt, hash, length}`
    (karma `SHA-256(salt ‖ PIN)`), `firmware = {latest, min}`. Her değişiklikte `version` artar ve itilir.
12. **Durum raporu ve izleme (§2.9):** cihaz bağlanınca ve 15 dk'da bir `report` yollar (yazılım sürümü, liste sürümü,
    bekleyen kayıt ve en eskisinin zamanı, sinyal, saat kaynağı, NFC, bellek, yeniden başlama sebebi). Son raporu sakla,
    cihaz sayfasında göster. **Uyarılar:** `fw < firmware.latest`; liste sürümü farklı; en eski bekleyen kayıt 1 günden
    eski; bugün 3'ten fazla `panic`/`watchdog`/`brownout`; `nfcOk: false`; `rssi < -75`; 20 dk'dır rapor yok.
    "Durumu yenile" düğmesi = `report` komutu.
13. **Komutlar (§2.8):** `reboot`, `identify` ("Cihazı bul"), `unpair`, `report`. Uzaktan güncelleme komutu **yok**.
14. **Sürüm yönetimi:** `latest` / `min`; `fw < min` "Güncelleme gerekli" (okutma sürer), `fw < latest` "Güncelleme var".
15. **USB güncelleme sayfası:** `firmware/tests/web-yukleme` temel alınır.
    - Manifest'te `new_install_prompt_erase: true` **kalmalı**. `false` yapılırsa ESP Web Tools her yüklemede cihazı
      tamamen siler (eşleşme, WiFi, bekleyen kayıtlar gider; bulgu B47).
    - Sayfada uyarı: "Cihazı sil" kutusu **işaretlenmez**. Yükleme bitince seri port bırakılır (B38).
    - Yapımcı satırı "Yapımcı: Mehmet Akif GÜNHAN".
    - Dosyalar cihaz reposunda `pio run -e release` çıktısı: `bootloader.bin` 0x0, `partitions.bin` 0x8000,
      `firmware.bin` 0x10000. 0.4.0 bölüm tablosu değişti (`roster` bölümü eklendi). Bu yüzden 0.3.x'ten geçişte bölüm
      tablosu da yazılmalı; manifest üç dosyayı birlikte yazar.
16. **Unutulan PIN sıfırlama:** yalnız USB güncelleme sayfasından; yöntem bu sayfa yazılırken belirlenir (§5).

## Olay günlüğü (2026-11-13)

Sözleşme §2.13, yetenek `events` (v3'e geriye uyumlu ek; `hello.capabilities` içinde `events` varsa uygulanır).
- **Ne gelir:** cihaz arıza ve bağlantı olaylarını (`boot`, `nfcLost`, `wifiDown`, `queueWiped`, `lowHeap` ...) `events`
  mesajıyla yollar: `{id, boot, at, upMs, code, a, b}`; mesaj başına en çok 20. Kişisel veri, kart UID'si, WiFi şifresi,
  token yoktur.
- **Saklama ve tekillik:** `(deviceId, boot, id)` tekil; aynı olay tekrar gelirse yeniden yazılmaz. Cihaz başına son 500
  olay tutulur. Bilinmeyen `code` reddedilmez, olduğu gibi saklanır (panel tanımadığını ham gösterir).
- **Ack zorunlu:** her `events` mesajına, yinelenen olaylar dahil, `{"t":"eventsAck","d":{"upTo":<mesajdaki en büyük id>}}`
  dönülür. Ack gelmezse cihaz olayları silmez ve bir sonraki bağlantıda yeniden dener. `items` bozuksa `error badMessage`,
  `eventsAck` yok. Yeteneği bildirmeyen cihazdan gelen `events` yok sayılır.
- **Önerilen uyarılar:** son 24 saatte `nfcLost` >= 1; son 24 saatte `boot` olayı `a` ∈ {2 panic, 3 watchdog, 4 brownout}
  >= 3; **kayıp okutma:** `queueWiped`, `queueBadSlot` ya da `queueRebuilt` (b > 0) >= 1 (puantaj eksik olabilir, belirgin göster).
  `queueGap` ve `queueRebuilt` (b = 0) yalnız bilgi.
- **Cihaz ayrıntısı:** olay listesi (yeni → eski): zaman (`at`, yoksa alınış zamanı), kod, `a`/`b` anlamıyla birlikte.
  Kod tablosu §2.13'te. Örnek: sahte sunucuda `GET /admin/api/events?deviceId=...`.

## Kuyruk güvenliği (2026-11-14, cihaz 0.6.0)

- `scanId` sırası ardışık değildir (tanımlama okutmaları 900001'den). Sunucu sıradan anlam çıkarmaz, yalnız
  `(deviceId, scanId)` tekilliğine bakar (§2.6).
- Cihaz açılışta kuyruk bozukluğunda kayıtları artık silmez; kurtardığı kayıtları **aynı `scanId`** ile yeniden
  gönderebilir. Tekrar ayıklama bu yüzden zorunludur (zaten §2.6).
- Yeni olay kodları `queueGap`, `queueBadSlot`, `queueRebuilt` (§2.13, uyarılar yukarıda).

## Kararlar (2026-11-14, kullanıcı)

- **Yönetim PIN'i:** cihaz eklerken zorunlu; panelde yetkili kullanıcıya **her zaman okunur** gösterilir (şifreli
  saklanır, loga düz yazılmaz). Cihaza yalnız `adminPin { salt, hash, length }` gider. Unutulan PIN panelden bakılır ya
  da değiştirilir; USB sayfasında PIN sıfırlama yok (§4).
- **`firmware`:** `latest` / `min` tüm cihazlar için tek değer; "güncel olmayan cihazlar" listesi `hello.fw` ile.

## Açık nokta

- Büyük kuyruk boşaltma hızı: ~1,4 kayıt/sn ölçüldü (cihaz tarafı, araştırılıyor). Uzun kesintiden sonra yüzlerce kayıt
  birkaç dakikada gelir; panel bu sırada aynı `scanId`'nin tekrar gelmesine hazır olmalı (§2.6 tekillik).

## Kurallar

- Sözleşmeye yeni alan eklemek kırıcı değildir; alan silmek ya da anlam değiştirmek yolu değiştirir (`/api/device/v2`).
  Sözleşmede değişiklik gerekirse önce cihaz reposundaki `docs/cihaz-api-sozlesmesi.md` güncellenir, sahte sunucu ve
  testleri aynı değişikliği alır.
- Panelin alan adı, token, `qrSecret`, PIN repoya / loga yazılmaz.
- Canlı veritabanına yazmadan önce kullanıcıdan izin alınır.
