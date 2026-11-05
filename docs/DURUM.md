# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-05

## Şu an

Planlama tamam. Kararlar `docs/PRD.md` §8, sözleşme taslağı `docs/cihaz-api-sozlesmesi.md` (v0).
Panel tarafı için genel PRD: `C:\Users\MehmetAkif\projeler\kodbox_entegre\docs\personel-takip-prd.md`
(panel ayrıntılı planı o projede yapılacak).

- Ekran taslakları hazır (16 ekran): https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1
- Donanım kuruldu ve `C:\Users\MehmetAkif\claude\pn532_test` ile doğrulandı: kart okuma, EEPROM, RTC, ses.
  Bağlantı şeması PRD §4. Kart USB'ye güç gelince kendiliğinden açılıyor.
- Çevrimdışı kuyruk kararı verildi: ham flash halkası, 30/30 USB kesintisi testini geçti (PRD §6.4).
  Test yazılımı `firmware/tests/kuyruk-guc-testi` (kartta şu an bu yüklü; `pn532_test` yeniden yüklenebilir).

- C0 bitti: sahte sunucu `tools/mock-server` (Node.js 22 + `ws`). `npm start` → `http://<PC-IP>:8080/yonetim`;
  `npm run sim` sahte cihaz; `npm test` 57 sözleşme testi geçiyor. Kullanım: `tools/mock-server/README.md`.

## Sıradaki işler

1. **C1 kalanı:** WebSocket istemci denemesi (TLS + ping + yeniden bağlanma), Arduino/LVGL sürüm kararı,
   Barlow fontlarının Türkçe harfleriyle LVGL'ye çevrilmesi.

## Açık sorular

- İzinler (panel): talep–onay mı, yönetici doğrudan mı; izin türleri. Panel projesinde netleşecek.
- Sözleşme v1 öncesi netleşecek (sahte sunucunun seçtikleri, README "belirsiz" bölümü): `timeUnknown` → `rejected`;
  geç gelen kuyruk okutması günün yönlerini yeniden hesaplar ama verilmiş `scanResult` değişmez; çift okutma
  60 sn önce/sonra; 7 gün / 5 dk kuralı yalnız kuyruktaki okutmaya; `enrollConflict` sonrası tanımlama açık kalır.
- WebSocket istemci kütüphanesi: Arduino içinde `esp_websocket_client` / ESP-IDF / `arduinoWebSockets`.
- Arduino-ESP32 2.0.17 + LVGL 8.4'te kalmak mı, 3.x + LVGL 9'a geçmek mi.

## Bilinen sorunlar

- PN532'ye açılıştaki ilk komut bazen düşüyor (test tezgâhında tekrar deneniyor).
- PN532 okuma mesafesi 3.3V'ta birkaç cm.
