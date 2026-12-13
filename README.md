# Personel Takip Cihazı

Mağaza girişine asılan, personel kartı veya QR ile giriş-çıkış alan dokunmatik ekranlı cihaz. İnternet kesilse de okutmaları kaybetmez.

![ESP32-S3](https://img.shields.io/badge/ESP32--S3-000000?logo=espressif&logoColor=white)
![PlatformIO](https://img.shields.io/badge/PlatformIO-F5822A?logo=platformio&logoColor=white)
![LVGL](https://img.shields.io/badge/LVGL-9.5-343839)
![NFC](https://img.shields.io/badge/NFC-PN532-blue)
![Node.js](https://img.shields.io/badge/Node.js-22-339933?logo=nodedotjs&logoColor=white)
![Lisans](https://img.shields.io/badge/Lisans-MIT-green)

![Personel takip cihazı](docs/vitrin/kapak.jpg)

## Ne işe yarar

Personel işe gelince kartını cihazın altına yaklaştırır. Ekranda adı, "Giriş" ya da "Çıkış" yazısı ve saati belirir, hoparlörden kısa bir ses çıkar. Kartı yanında olmayan personel ekrandaki QR kodu telefonuyla tarar. Kayıtlar web panelindeki personel takip modülüne gider. Bağlantı yoksa cihaz okutmaları kendi hafızasında saklar, internet gelince sırayla gönderir. Kurulum, WiFi seçimi ve panelle eşleştirme cihazın ekranından yapılır.

<p align="center">
  <img src="docs/vitrin/magaza.jpg" alt="Mağaza girişinde kart okutma" width="820">
</p>

## Nasıl birleşiyor

Kasa üç boyutlu yazıcıda basılır. Ön kasaya ekran kartı, kart okuyucu ve ses modülü vidalanır, arka kapak kapanır.

<p align="center">
  <img src="docs/vitrin/montaj.gif" alt="3D montaj animasyonu" width="820">
</p>

Baskı dosyaları (ön kasa 3MF, arka kapak ve tutucular STL), baskı ayarları ve vida listesi [`kasa/`](kasa/) klasöründe.

## Gerçek cihaz

<p align="center">
  <img src="docs/vitrin/gercek-on.jpg" alt="Çalışırken önden" width="400">
  <img src="docs/vitrin/gercek-elde.jpg" alt="Elde" width="400">
  <br>
  <img src="docs/vitrin/gercek-ic.jpg" alt="İç yerleşim: ekran kartı, PN532, ses modülü" width="400">
  <img src="docs/vitrin/gercek-arka.jpg" alt="Arka kapak: duvar askı delikleri" width="400">
  <br>
  <sub>Çalışırken, elde, iç yerleşim (ekran kartı, PN532 kart okuyucu, ses modülü) ve duvara asma delikli arka kapak.</sub>
</p>

## Özellikler

- **Kart ve QR:** PN532 ile NFC/RFID kart okuma; kartı olmayan personel için ekranda cihaza özel QR kodu.
- **Anında sonuç:** Cihaz panelden gelen personel listesini tutar. Ad ve giriş/çıkış yönü sunucu cevabı beklenmeden ekranda görünür.
- **Çevrimdışı çalışma:** Okutmalar flaş bellekte kalıcı bir kuyruğa yazılır. Elektrik kesilse de kaybolmaz, bağlantı gelince gönderilir. Sunucu aynı okutmayı iki kez saymaz.
- **Panel bağlantısı:** TLS üzerinden WebSocket. Cihaz panele 8 haneli kodla eşleştirilir. Protokol [`docs/cihaz-api-sozlesmesi.md`](docs/cihaz-api-sozlesmesi.md) dosyasında.
- **Dokunmatik kurulum:** WiFi ağı seçimi, ekran klavyesiyle şifre, sunucu adresi ve eşleştirme kodu.
- **Yönetim menüsü:** Ekrana uzun basılıp PIN ile açılır. Parlaklık ve ses ayarı, WiFi değiştirme, yeniden başlatma, eşleşmeyi kaldırma.
- **Kart tanımlama:** Panelden "kart ata" denince cihaz yeni kartı okutmayı bekler.
- **Teşhis:** Olay günlüğü (bağlantı kopması, kart okuyucu hatası, kuyruk onarımı) tutulur ve panele bildirilir. Bağlantı ve sinyal durumu ekranda görünür.
- **Ses:** Giriş, çıkış ve hata için ayrı sesler (I2S amfi ve hoparlör).
- **Güncelleme:** Panelden tarayıcıyla USB üzerinden yükleme ([ESP Web Tools](https://esphome.github.io/esp-web-tools/)). Sürümler GitHub Releases'ta.

## Arayüz

Arayüz 480×272 ekran için tasarlandı (LVGL). Aşağıdaki görüntüler tasarım dosyalarından alınmıştır. Adlar ve adresler örnektir.

| Kart okutma | Çevrimdışı |
|---|---|
| ![Kart okutma akışı](docs/vitrin/akis-kart-okutma.gif) | ![Çevrimdışı akışı](docs/vitrin/akis-cevrimdisi.gif) |
| **Kurulum** | **Yönetim** |
| ![Kurulum akışı](docs/vitrin/akis-kurulum.gif) | ![Yönetim akışı](docs/vitrin/akis-yonetim.gif) |

<details>
<summary>Ekranlar</summary>

![Cihaz ekranları](docs/vitrin/ekranlar.jpg)

</details>

## Donanım

| Parça | Görev |
|---|---|
| Guition JC4827W543 | ESP32-S3 (4 MB flaş, 8 MB PSRAM), 4,3" 480×272 NV3041A ekran, GT911 dokunmatik |
| PN532 NFC modülü (I2C) | Kart okuma; anten ön kasanın arkasında |
| I2S amfi + hoparlör | Sesli geri bildirim |
| 3D baskı kasa | 130 × 138 × 33 mm, beyaz PLA, duvara asılır |

Saat NTP ve sunucudan alınır, saat modülü yoktur. Saat öğrenilmeden kart kabul edilmez.

## Teknolojiler

- Arduino-ESP32 3.3.12 (ESP-IDF 5.5), PlatformIO / pioarduino
- LVGL 9.5, Arduino_GFX 1.6.9
- arduinoWebSockets 2.7.3 (yamalı kopyası `firmware/cihaz/lib/WebSockets`, değişiklikler `PATCHES.md`'de)
- Sahte sunucu: Node.js 22, `ws`

## Kurulum

Gereksinimler: [PlatformIO](https://platformio.org/) (VS Code eklentisi ya da `pio` komutu), Node.js 22.

```bash
cd firmware/cihaz
pio run -e dev              # geliştirme: yerel ağdaki sahte sunucuya ws:// ile bağlanabilir
pio run -e dev -t upload    # USB ile yükle (platformio.ini içindeki portu kendinize göre değiştirin)
pio run -e release          # yalnız TLS (wss://)
```

### Sahte sunucuyla deneme

Gerçek panel olmadan cihazı denemek için:

```bash
cd tools/mock-server
npm install
npm start          # 0.0.0.0:8080, yönetim sayfası http://localhost:8080/yonetim
npm run sim        # cihaz olmadan sanal cihaz
npm test           # sözleşme testleri
```

Yönetim sayfasında eşleştirme kodu üretin. Cihazın kurulum ekranında sunucu adresi olarak bilgisayarınızın yerel IP'sini ve `8080` portunu, ardından kodu girin. Ayrıntılar: [`tools/mock-server/README.md`](tools/mock-server/README.md).

## Proje yapısı

```
firmware/cihaz/       Cihaz yazılımı (src/, LVGL ayarı, font ve ikon üreticileri)
firmware/tests/       Donanım denemeleri: ekran, ses, kuyruk/güç kesintisi, saat, tarayıcıdan USB yükleme
tools/mock-server/    Sözleşmeyi uygulayan sahte sunucu, simülatör ve testler
kasa/                 3D baskı dosyaları (ön kasa 3MF, arka kapak ve tutucular STL)
docs/                 Cihaz-sunucu sözleşmesi, vitrin görselleri
```

## Lisans

[MIT](LICENSE). Üçüncü taraf parçalar kendi lisanslarıyla gelir:
- Barlow fontu, SIL Open Font License (`firmware/cihaz/fonts/ttf/OFL.txt`)
- Arayüz ikonları Lucide tabanlı, ISC lisansı
- arduinoWebSockets, LGPL-2.1 (`firmware/cihaz/lib/WebSockets/LICENSE`)
