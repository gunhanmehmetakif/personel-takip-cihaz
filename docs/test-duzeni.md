# Test düzeni (bu bilgisayarda)

- Cihaz bilgisayarın paylaştığı WiFi'de (Windows mobil erişim noktası): cihaz `192.168.137.x`, bilgisayar
  `192.168.137.1`. Cihazdaki sunucu adresi `http://192.168.137.1:8080`. Cihaz ana ağa bağlanamıyor (kullanıcı bildirdi).
- Sahte sunucu: `tools/mock-server` içinde `npm start`, yönetim sayfası `http://localhost:8080/yonetim`.
  Eşleştirme kodu: sayfadan "Kod üret" ya da `POST /admin/api/pair-code`; cihaza seri porttan `pair <kod>`.
- Sahte sunucu verisi (cihaz bununla eşleşik):
  `C:\Users\MEHMET~2\AppData\Local\Temp\claude\63071d244973b159\87d734a1-89ed-4f1d-bf23-6f4fb23de58d\scratchpad\mock-data-cihaz.json`.
  Başlatma (PowerShell, `tools/mock-server` içinde): `$env:DATA_FILE = "<bu yol>"; npm start`. Dosya yoksa yeni
  veriyle başlat ve cihazı `pair` ile yeniden eşleştir.
- WiFi şifresi seri porttan girilir (C2'ye kadar), kullanıcı kendisi girer: gizli girişli küçük Python betiği
  (`wifi <ssid>` gönder, cihaz şifreyi sonraki satırda bekler). Diğer seri komutlar: `server <url>`, `pair`,
  `unpair`, `status`, `wsstest <wss url>`, `a` (kuyruğu tümüyle onayla).
- Seri port açılırken DTR/RTS cihazı yeniden başlatır; okuma betiklerinde `dtr=False, rts=False`. Seri port resetinde
  PN532 SCL'yi kilitleyebilir (B20): USB çıkar-tak. Uzaktan yeniden başlatma testi için sunucunun `reboot` komutu.
- Geçici betikler (repoda değil, yukarıdaki oturum klasöründe): `serlog.py` (port kopunca yeniden bağlanan log:
  `python -I serlog.py COM11 <dosya> <sn>`), `resettest.py` (N kez reset: `python -I resettest.py COM11 <dosya> <tur> <sn>`;
  RTS'den sonra DTR de yazılmalı), `sertest.py` (adım listesi JSON: seri komut / sahte sunucu API / bekleme; kod
  loga `<gizli>`: `python -I sertest.py COM11 <log> <adimlar.json>`), `steps*.json`, `flash-files.csv`,
  `rtctest.py` + `rtcan.py` (DS3231 ölçümü, `ds3231-testi` ile).
- Flash ölçümü: `~/.platformio/penv/Scripts/python.exe -m esp_idf_size --archives|--files .pio/build/dev/firmware.map`.
  `.str1.1` metin havuzu map'te ilk nesneye (Arduino_DataBus) yazılıyor (B30).
- Kütüphane debug logu (geçici): PowerShell'de `$env:PLATFORMIO_BUILD_FLAGS="-DCORE_DEBUG_LEVEL=4 -DDEBUG_ESP_PORT=Serial"`
  ile derle/yükle, sonra değişkeni sil.
- `ds3231-testi` yüklenirse sonra cihaz yazılımı yeniden yüklenir (`pio run -e dev -t upload`); bölüm tablosu aynı,
  NVS/eşleşme/kuyruk korunur.
