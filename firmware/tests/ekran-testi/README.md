# ekran-testi

Bağımsız ekran testi (JC4827W543): T2 ikon yolları (A Lucide font, B A8 resim, C SVG/ThorVG), T3 39 fontun
flash maliyeti, T9 çizim süresi. WiFi, NVS, `queue` bölümü, PN532 ve ses kullanılmaz.

Ortamlar: `tam` (SVG açık) ve `svgsiz` (SVG kapalı, C sütunu boş); boyut farkı ThorVG maliyetidir.
Bölüm tablosu cihazla aynı, NVS ve kuyruk yerinde kalır.

Yükleme (PowerShell, COM11): `pio run -e tam -t upload` (ya da `-e svgsiz`), izleme `pio device monitor` (115200).

Ekranlar (dokununca sıradaki, sonuncudan başa; sol üstte "1/9 Ad"): 1 Renk ayarı (açılışta ilk; dokunma yerine "Sonraki"
düğmesi), 2 ikon karşılaştırma, 3 yalnız A, 4 yalnız B, 5 yalnız C (3 ikon x 4), 6 Giriş (ikon B), 7 Kaydedildi (boş daire),
8 Bekleme (QR yerine gri kare), 9 Kart tanımlama.

Renk ayarı ekranı (panel renklerini cihazda ayarlamak için):
- Üst: "Renk eğrisi" K/Ü düğmeleri ve karışım kaydırıcısı (0 = K, 100 = Ü gamma tablosu), kaydırıcı bırakılınca yazılır. Açılışta %100 ve B41 düzeltmesi (0x65=01) yazılır.
- Orta: 10 renk kutusu (cihaz değeriyle boyalı); dokununca seçilir (kalın beyaz çerçeve). Alt: tasarım/cihaz değeri, R/G/B kaydırıcıları, büyük önizleme (canlı).
- "Değerleri yazdır": seriye tek satır `renk: gamma=NN; Zemin=#...;...`. "Sıfırla": palet = tasarım, gamma = 100.
- 6-9. ekranlar renkleri `src/palette.cpp` tablosundan okur (her gösterilişte yeniden kurulur); değerler NVS'ye yazılmaz, açılışta tasarım değerine döner.
- Seri komut `gamma NN` aynı karışımı uygular.

Ölçüm satırları (seri):
    ekran 5/8 Giris: ilk cizim 41.2 ms (render 30 flush 11), tekrar 38.0 ms
    gecis 4->5: heap 123456 (en buyuk 98304) psram 7000000
- İlk çizim `lv_refr_now` süresi (µs); render/flush `board_take_stats()` (ms); tekrar 3 tam çizim ortalaması.
- Açılışta: bellek, font özeti, ekran 2-4 ilk çizimleri. Her geçişte heap/PSRAM (sızıntı için).
- `lv_mem` yok: LVGL `LV_STDLIB_CLIB` (cihazla aynı), `lv_mem_monitor` boş döner; heap_caps kullanılır.
- Flash maliyeti: iki ortamın derleme boyutları; tüm fontlar `fonttable.cpp` ile bağlanır.

Cihaz yazılımına dönüş: `cd ..\..\cihaz` sonra `pio run -e dev -t upload` (aynı bölüm tablosu, NVS korunur).

Titreşim denemesi: QSPI hızı `PLATFORMIO_BUILD_FLAGS="-DEKRAN_QSPI_HZ=20000000" pio run -e svgsiz -t upload` (varsayılan 32 MHz).
Seri komutlar (115200, satır sonu ile): `reg AA VV` (hex; 0xFF kilidi otomatik), `porch VBP VFP` (hex, 0x44/0x45,
varsayılan 15 15), `bl HZ` (arka ışık PWM frekansı), `bl dc` (düz açık), `?` (liste + son yazılan). Her komut ekranı yeniden çizer.

Not: `src/fonts/*.c` repoda yok (4,9 MB, üretilir): derlemeden önce `powershell -File assets/build_fonts.ps1` çalıştırın. `fonts.h` repoda.
