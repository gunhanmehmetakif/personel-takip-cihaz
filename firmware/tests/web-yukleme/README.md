# Tarayıcıdan USB yükleme testi (T1)

Amaç: panelden USB ile yazılım güncelleme yolunun (ESP Web Tools 10.4.0, Web Serial) bu kartta çalıştığını kanıtlamak.

## Çalıştırma
1. `powershell -File kopyala.ps1` (dev derlemesinin üç .bin dosyasını `bin\` altına kopyalar, boyut ve SHA256 yazar)
2. `node serve.mjs` (yalnız `127.0.0.1:8090`)
3. Chrome ya da Edge'de `http://localhost:8090` açın, "Cihaza yükle" düğmesine basıp portu seçin.

Silme sorulursa İŞARETLEMEYİN: eşleşme, WiFi ve bekleyen okutmalar silinir.

## Neden birleşik imaj (`firmware.factory.bin`) yok
Birleşik imaj 0x9000'deki NVS bölgesini 0xFF ile ezer. Bu yüzden yalnız üç parça yazılır: bootloader (0x0),
bölüm tablosu (0x8000), uygulama (0x10000). NVS'ye dokunulmaz.

## Başarı ölçütleri
- Yükleme hatasız biter.
- Cihaz kendiliğinden yeniden başlar ve açılır.
- Eşleşme ve WiFi bilgisi korunur (yeniden eşleştirme gerekmez).
- Kuyruktaki kayıtlar bağlantı kurulunca sunucuya gider.
