# Personel Takip Cihazı

Mağaza girişine asılan, personel kartı veya telefondan QR ile giriş-çıkış alan dokunmatik ekranlı cihaz. İnternet kesilse de okutmaları kaybetmez.

![ESP32-S3](https://img.shields.io/badge/ESP32--S3-000000?logo=espressif&logoColor=white)
![PlatformIO](https://img.shields.io/badge/PlatformIO-F5822A?logo=platformio&logoColor=white)
![LVGL](https://img.shields.io/badge/LVGL-9.5-343839)
![NFC](https://img.shields.io/badge/NFC-PN532-blue)
![Node.js](https://img.shields.io/badge/Node.js-22-339933?logo=nodedotjs&logoColor=white)
![Lisans](https://img.shields.io/badge/Lisans-MIT-green)

![Personel takip cihazı](docs/vitrin/kapak-afis.png)

## Ne yapar

- **Kart okutunca anında sonuç:** Ekranda GİRİŞ ya da ÇIKIŞ, personelin adı ve saat görünür, hoparlörden kısa bir ses çıkar.
- **Kartı olmayan telefonla girer:** Ekrandaki, zamanla değişen QR kod telefonla okutulur.
- **İnternet kesilse de kayıp yok:** Okutmalar cihazın hafızasında bekler, bağlantı gelince sırayla web paneline gider.

<p align="center">
  <img src="docs/vitrin/tanitim-onizleme.gif" alt="Personel takip cihazı tanıtımı" width="820">
</p>

<!-- VIDEO: GitHub web düzenleyicisinden sürükle-bırak ile eklenecek -->
**Tam tanıtım videosu:** (video buraya eklenecek)

## Nasıl kullanılır

### Kart

Personel işe gelince kartını cihazın altına yaklaştırır (PN532 okuyucu). Ekranda ad, GİRİŞ/ÇIKIŞ ve saat belirir. Aynı kart 60 saniye içinde tekrar okutulursa yok sayılır; çift kayıt oluşmaz.

<p align="center">
  <img src="docs/vitrin/anim-kart.gif" alt="Cihaz duvarda, kart okutma" width="720">
</p>

### Telefonla QR

Kartı yanında olmayan personel, cihaz ekranındaki QR kodu telefonuyla okutur. QR cihaza özeldir, imzalıdır ve kısa sürede değişir. Telefonda panelin sayfası açılır (personel panele giriş yapmış olmalı) ve telefonun mağaza ağında olup olmadığı kontrol edilir. Sunucu sonucu cihaza iletir, cihaz da GİRİŞ gösterir. Cihaz çevrimdışıyken QR kapalıdır ("Telefonla giriş kapalı").

<p align="center">
  <img src="docs/vitrin/anim-qr.gif" alt="Telefonla QR ile giriş" width="720">
</p>

### İnternet yokken

Bağlantı olmasa da kart okutulur: ekran yine GİRİŞ ve adı gösterir, okutma cihazın flaş belleğindeki kalıcı kuyruğa yazılır, alt şeritte "N kayıt bekliyor" yazar. Bağlantı gelince kayıtlar en eskiden başlayarak tek tek gönderilir, sunucu onayladıkça kuyruktan silinir. Elektrik kesilse de kuyruk kaybolmaz. Aynı kayıt yeniden gönderilse bile sunucu onu iki kez saymaz.

<p align="center">
  <img src="docs/vitrin/anim-cevrimdisi.gif" alt="İnternet yokken üç okutma kuyruğa yazılır, bağlantı gelince panele gider" width="720">
</p>

<p align="center">
  <img src="docs/vitrin/ozellikler.png" alt="Kart, QR ve çevrimdışı çalışma" width="820">
</p>

## Sistem

<p align="center">
  <img src="docs/vitrin/sistem.png" alt="Cihaz, flaş kuyruğu, TLS WebSocket, web paneli" width="820">
</p>

- **Anında sonuç:** Cihaz panelden gelen personel listesini tutar. Ad ve giriş/çıkış yönü sunucu cevabı beklenmeden ekranda görünür.
- **Güvenli bağlantı:** Cihaz panele TLS üzerinden WebSocket ile bağlanır ve 8 haneli kodla eşleştirilir. Protokol [`docs/cihaz-api-sozlesmesi.md`](docs/cihaz-api-sozlesmesi.md) dosyasında.
- **Kayıt yeri:** Kayıtlar web panelindeki personel takip modülüne gider (ayrı bir proje). Bu depoda yalnız cihaz yazılımı, kasa ve deneme için sahte sunucu var.
- **Uzaktan teşhis:** Olay günlüğü (bağlantı kopması, kart okuyucu hatası, kuyruk onarımı) tutulur ve panele bildirilir.

## Gerçek cihaz

| | |
|---|---|
| ![Çalışırken önden](docs/vitrin/gercek-on.jpg) | ![Elde](docs/vitrin/gercek-elde.jpg) |
| ![İç yerleşim: ekran kartı, PN532, ses modülü](docs/vitrin/gercek-ic.jpg) | ![Arka kapak: duvar askı delikleri](docs/vitrin/gercek-arka.jpg) |

Çalışırken, elde, iç yerleşim (ekran kartı, PN532 kart okuyucu, ses modülü) ve duvara asma delikli arka kapak.

### Kasa

Kasa üç boyutlu yazıcıda basılır. Ön kasaya ekran kartı, kart okuyucu ve ses modülü vidalanır, arka kapak kapanır.

<p align="center">
  <img src="docs/vitrin/montaj.gif" alt="3D montaj animasyonu" width="820">
</p>

Baskı dosyaları (ön kasa 3MF, arka kapak ve tutucular STL), baskı ayarları ve vida listesi [`kasa/`](kasa/) klasöründe.

## Kurulum ve yönetim ekranları

Kurulum, WiFi seçimi ve panelle eşleştirme cihazın ekranından yapılır: ağ seçimi, ekran klavyesiyle şifre, sunucu adresi ve 8 haneli eşleştirme kodu. Yönetim menüsü ekrana uzun basılıp PIN ile açılır: parlaklık ve ses ayarı, WiFi değiştirme, yeniden başlatma, eşleşmeyi kaldırma. Panelden "kart ata" denince cihaz yeni kartı okutmayı bekler.

Arayüz 480×272 ekran için tasarlandı (LVGL). Aşağıdaki görüntüler tasarım dosyalarından alınmıştır. Adlar ve adresler örnektir.

| Kurulum | Yönetim |
|---|---|
| ![Kurulum akışı](docs/vitrin/akis-kurulum.gif) | ![Yönetim akışı](docs/vitrin/akis-yonetim.gif) |

<details>
<summary>Ekranlar</summary>

![Cihaz ekranları](docs/vitrin/ekranlar.jpg)

</details>

Ses: giriş, çıkış ve hata için ayrı sesler (I2S amfi ve hoparlör). Güncelleme: panelden tarayıcıyla USB üzerinden yükleme ([ESP Web Tools](https://esphome.github.io/esp-web-tools/)); sürümler GitHub Releases'ta.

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

## Geliştirme ve kurulum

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
