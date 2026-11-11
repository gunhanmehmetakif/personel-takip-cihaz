# Panel devri: cihaz tarafını Kodbox paneline bağlama

Bu dosya panel projesinde (`C:\Users\MehmetAkif\projeler\kodbox_entegre`) çalışacak yapay zekâya verilir.
Cihaz yazılımı bitti ve sahte sunucuya karşı doğrulandı (2026-11-07). Panelin görevi, sahte sunucunun yaptığını
gerçek veritabanı ve kullanıcı arayüzüyle yapmak.

Not: eski `kodbox-entegre` (tireli) klasörü kullanılmaz, eski sistemden veri ya da kod alınmaz.

## Okunacak kaynaklar (cihaz reposu: `C:\Users\MehmetAkif\claude\personel-takip-sistemi`)

| Kaynak | Ne işe yarar |
|---|---|
| `docs/cihaz-api-sozlesmesi.md` (v1) | **Tek doğru kaynak.** Cihaz buna göre yazıldı; çelişkide sözleşme kazanır. Başındaki "v0 → v1 değişiklikleri" ve §4 "Sunucu tarafı yükümlülükler" önce okunur |
| `tools/mock-server/src/core.js` | İş kuralları: eşleştirme kodu, okutma → giriş/çıkış yönü, 60 sn çift okutma, kuyruklu (`queued`) okutma zaman kuralları, kart tanımlama/çakışma, PIN karması, sürüm (`firmware`) |
| `tools/mock-server/src/app.js` | HTTP + WebSocket uçları: `POST /api/device/v1/pair`, `wss .../api/device/v1/ws` (Bearer token), mesaj akışı (`hello` → `welcome`, `state`, `scan` → `scanResult`, `checkin`, `command` → `ack`, `report`, `error`), kapatma kodları, telefonla QR giriş sayfası |
| `tools/mock-server/src/qr.js` | QR imzası doğrulama (HMAC-SHA256, anahtar `qrSecret`'in base64url-çözülmüş 32 baytı) |
| `tools/mock-server/src/semver.js` | Sürüm karşılaştırma (sayısal x.y.z) |
| `tools/mock-server/test/contract.test.js` | 65 sözleşme testi (`npm test`). **Kabul ölçütü:** panel bu senaryoların hepsini aynı sonuçla geçmeli; testleri panelin adresine karşı çalışacak şekilde uyarla |
| `tools/mock-server/README.md` | Seçilen davranışlar ve yönetim sayfası; sahte sunucu nasıl çalıştırılır |
| `firmware/tests/web-yukleme/` | Tarayıcıdan USB ile yazılım yükleme örneği (ESP Web Tools 10.4.0, `manifest.json`, `bin/`); panelin USB güncelleme sayfasının temeli |
| `docs/PRD.md` §8 | Ürün kararları (tarihli) |

Sahte sunucuyu çalıştırıp davranışı görmek için: `cd tools/mock-server && npm install && npm start`
(yönetim sayfası `http://localhost:8080/yonetim`; simülatör `npm run sim`).

## Panelde yapılacaklar

1. **Cihaz ekleme ve eşleştirme:** panelden 8 haneli, 10 dk geçerli, tek kullanımlık kod; `POST /api/device/v1/pair` token +
   `qrSecret` + başlangıç `state` döner (sözleşme §1).
2. **WebSocket ucu:** cihaz başına tek bağlantı (yenisi eskisini `4409` ile kapatır), Bearer token doğrulama, canlılık
   (ping/pong), `hello`'daki `fw` ve `capabilities` saklanır (§2.1-2.4).
3. **Durum (`state`) yönetimi:** cihaz adı, mod, parlaklık, ses, sonuç süresi, QR açık/kapalı ve periyot,
   `config.adminPin = { salt, hash, length }` (4-6 hane; karma `SHA-256(salt ‖ PIN)`), `firmware = { latest, min }`.
   Her değişiklikte `version` artar ve bağlı cihaza itilir (§2.5).
4. **Okutma işleme:** `scan` → `scanResult` kuralları; kayıt personele bağlı (karta değil), atama geçmişi `[başlangıç, bitiş)`;
   `timeUnknown` okutma reddedilir ve yönetim listesinde görünür; geç gelen `queued` okutmada o günün yönleri yeniden
   hesaplanır ama cihaza verilmiş sonuç değişmez (§2.6, §4).
5. **Kart tanımlama:** panelde başlatılır (personel seçilir), cihaz tanımlama moduna girer; çakışma / pasif sahip kuralları (§2.6).
6. **Telefonla QR giriş:** QR adresi açılınca imza ve zaman penceresi doğrulanır, personel girişi yazılır, cihaza `checkin`
   gönderilir; `capabilities`'te `qr` yoksa o cihaz için kapalı (§2.7, §3).
7. **Komutlar:** "Cihazı bul" (identify) vb. `command` → `ack`; bilinmeyen komut `ok:false` (§2.8). `otaUpdate` **yok**.
8. **Sürüm yönetimi:** panelde `latest` / `min` ayarlanır; `fw < min` olan cihazlar "Güncelleme gerekli" gösterir (okutma
   sürer), `fw < latest` olanlar "Güncelleme var". Protokolü desteklenmeyen cihaz `4426` ile kapatılır.
9. **USB güncelleme sayfası:** `firmware/tests/web-yukleme` örneği temel alınır. Kurallar: silme sorusu varsayılan
   **hayır** (eşleşme, WiFi ve bekleyen okutmalar korunur); yükleme bitince seri port bırakılır (cihaz bulgusu B38);
   sayfada yapımcı satırı "Yapımcı: Mehmet Akif GÜNHAN". Yazılım dosyaları (`bootloader.bin`, `partitions.bin`,
   `firmware.bin`, adresler 0x0 / 0x8000 / 0x10000) cihaz reposunda `pio run -e release` çıktısıdır.
10. **Unutulan PIN sıfırlama:** yalnız USB güncelleme sayfasından; yöntem bu sayfa yazılırken belirlenir (sözleşme §5).
11. **Doğum günü (`birthday`, sözleşme §2.11):** Kodbox'ta kayıtlı doğum tarihinden **yılı atıp** `"MM-DD"` olarak personel
    listesindeki (`rosterSnapshot` / `rosterDelta`) kişi nesnesine `birthday` alanını koy. Tarih yoksa ya da geçersizse alanı
    hiç gönderme; kutlanmasını istemeyen kişi için de alan boş bırakılır (boş string de kabul edilir ama gönderilmemesi
    tercih edilir). Yıl asla gönderilmez. Alan kişi başına ~19 bayt ekler; 32 kişi 3584/4096 bayt sınırına yaklaşır.

## Karar bekleyen açık noktalar (sözleşme §5)

- Unutulan PIN'in USB sayfasından nasıl sıfırlanacağı.
- Panel `adminPin` göndermezse: cihaz şu an menüyü PIN'siz açıyor. Öneri: cihaz eklerken PIN zorunlu olsun.
- `firmware` değeri cihaz başına mı, tüm cihazlara tek mi.
- Büyük kuyruk boşaltma hızı (ölçülmedi).

## Kurallar

- Sözleşmeye yeni alan eklemek kırıcı değildir; alan silmek ya da anlam değiştirmek yolu değiştirir (`/api/device/v2`).
  Sözleşmede değişiklik gerekirse önce cihaz reposundaki `docs/cihaz-api-sozlesmesi.md` güncellenir, sahte sunucu ve
  testleri aynı değişikliği alır.
- Panelin alan adı, token, `qrSecret`, PIN repoya / loga yazılmaz.
- Canlı veritabanına yazmadan önce kullanıcıdan izin alınır.
