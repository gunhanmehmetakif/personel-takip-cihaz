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

- C1 Adım A bitti (2026-11-06): `firmware/cihaz` Arduino 3.3.12 + LVGL 9.5 + Arduino_GFX 1.6.9 üzerinde; ekran,
  dokunmatik (kendi GT911 sürücüsü), PN532, DS3231, MAX98357A (IDF 5 i2s_std), kuyruk, 13 Barlow fontu (Türkçe)
  kartta doğrulandı. Flash %45 (821 KB / 1.835 KB). Kuyruk yazma 0,23 ms, PN532 0 hata.
  Kartta şu an bu demo yüklü; kuyrukta güç testinden kalan ~1.600 kayıt var (gerçek kullanımdan önce silinecek).

## Sıradaki işler

1. **C1 Adım B — ağ:** `arduinoWebSockets` ile sahte sunucuya bağlanma (eşleştirme, hello/welcome, scan/scanResult,
   ping, yeniden bağlanma, kapatma kodları), WiFi bilgisi seri porttan NVS'e; wss + sertifika paketi denemesi.

## Açık sorular

- İzinler (panel): talep–onay mı, yönetici doğrudan mı; izin türleri. Panel projesinde netleşecek.
- Sözleşme v1 öncesi netleşecek (sahte sunucunun seçtikleri, README "belirsiz" bölümü): `timeUnknown` → `rejected`;
  geç gelen kuyruk okutması günün yönlerini yeniden hesaplar ama verilmiş `scanResult` değişmez; çift okutma
  60 sn önce/sonra; 7 gün / 5 dk kuralı yalnız kuyruktaki okutmaya; `enrollConflict` sonrası tanımlama açık kalır.

## Bilinen sorunlar

- Barlow'da `→` yok; tasarımdaki oklar başka biçimde çizilecek.
- Büyük Türkçe büyük harflerde İ noktası ve Ş çengeli büyük harf yüksekliğinin dışına taşar: kutular fontun
  satır yüksekliğine göre boyutlanmalı (88 px için 97 px).
- `pn532_test` sürüm sabitlenmediği için artık yeni platformla derlenmiyor (kullanıcı kararı: dokunulmadı).

- PN532'ye açılıştaki ilk komut bazen düşüyor (test tezgâhında tekrar deneniyor).
- PN532 okuma mesafesi 3.3V'ta birkaç cm.
