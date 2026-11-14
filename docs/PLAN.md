# PLAN — Personel Takip Cihazı

Onay: 2026-11-07 (kullanıcı). Dayanak: T1-T9 test ölçümleri (BULGULAR B36-B43). Her adım kendi commit'iyle kapanır;
adım sonunda flash ve hız ölçülüp DURUM'a yazılır.

## Ölçülmüş temel

| Konu | Ölçüm |
|---|---|
| Flash | 1.608 / 3.932 KB (%41), tek kopya `factory`, güncelleme USB ile (OTA yok) |
| Fontlar | Tasarımın 39 boyutu, büyük başlıklar kısılmış: ~360 KB (bugünkülere göre +~250 KB) |
| İkonlar | Tasarım SVG'sinden A8 resim, ~1 KB/ikon, 12 ikon 34 ms |
| Klavye + liste + QR + uzun basma | ~30 KB |
| Tahmini son hal | ~2,0 MB (%52) |
| Hız | Ekran çizimi 32-42 ms; tuş→ekran ~106 ms; liste kaydırma 15 kare/sn; WiFi tarama 2,9 s; QR üretim+çizim ~91 ms |
| Panel | 0x65=01 + üretici gamma: dalgalanma yok (B41) |

## Roller

- Personel (günde birkaç kez): kartı yaklaştırır, sonuç < 1 sn; dokunmaz. Varsayılan ekran: bekleme.
- Yönetici (nadiren): 3 sn basılı tutma + PIN → menü. Kart tanımlama panelden başlar.
- Kurulumcu (bir kez): WiFi seç, şifre, 8 haneli kod (~2 dk). Güncelleme: cihazı bilgisayara takıp panelden.

## Adımlar

| Adım | İçerik | Kullanıcı testi |
|---|---|---|
| 0. Tasarım tamamlama | Eksikler: PIN, onay penceresi, sunucu adresi, klavye 123 katmanı, kurulum hataları (şifre yanlış, kod geçersiz/süresi dolmuş, sunucuya ulaşılamadı), PERSONEL PASİF, BU KART KULLANILAMAZ, KUYRUK DOLU, KAYIT HATASI, EŞLEŞME YOK, BEN BURADAYIM, Güncelleme gerekli, "Güncelleme var" uyarısı, çevrimdışı bulanık QR. "Güncelleniyor" kalkar, Bakım kalır. Bekleme sağ sütunu dengelenir | Tasarım sayfasında onay |
| 1. Ortak altyapı | Sabit metinler tek dosyada; büyük fontların harfleri oradan otomatik; ikon hattı (SVG→A8); palet; ekran geçişleri; çizim tamponu büyütme ölçümü (kaydırma hızı) | Ekranlara bakmak |
| 2. C3 günlük ekranlar | Bekleme (QR'sız), Giriş, Çıkış, Kaydedildi, tüm sonuç/hata ekranları, kart tanımlama/çakışma/atandı, Cihazı bul — tasarıma birebir | Kart okutma; sahte sunucudan hata durumları |
| 3. C2 kurulum | Açılış adımları, WiFi listesi + tarama, Türkçe klavye, eşleştirme tuş takımı, sunucu adresi, hata ekranları; seri kurulum yalnız geliştirmede | Ayarları silinmiş cihazı ekrandan kurmak |
| 4. C4 QR | HMAC-SHA256 QR (162 px, 20 sn), çevrimdışı sabit bulanık resim, `capabilities` + `qr`, checkin akışı | Telefonla giriş |
| 5. C5 yönetim | Uzun basma + PIN, menü (bilgi, parlaklık, ses, WiFi değiştir, sunucu adresi, yeniden başlat, eşleşmeyi kaldır + onay), sürüm + "Güncelleme var" (sözleşme alanı + sahte sunucu + testler), kapatma kodları 4409/4426 (B3), Bakım ekranı | Menüyü baştan sona kullanmak |
| 6. Dayanıklılık | 24-48 saat, elektrik kesme, WiFi kesintisi, kuyruk dolma, bellek izleme | Cihazı prizde bırakmak, fişi çekmek |
| 7. C6 teslim | Sözleşme v1 (`otaUpdate` çıkar, sürüm alanı girer); panelde USB güncelleme sayfası (yükleme bitince port bırakılır) | Panelden güncelleme |

## Adım 1 alt adımları (onay 2026-11-07)

Dayanak: tasarım envanteri (35 ekran → 39 font, 7 büyük SC font, 22 ikon / ~33 boyut, 42 renk).

| # | İş | Dosyalar |
|---|---|---|
| 1.1 | `src/ui_text.h` (X-makro: ad, font, metin); `build_fonts.ps1` 39 font, büyük SC fontların harfleri ui_text.h'den + rakamlar; ui.cpp/session.cpp metinleri ve font adları | `fonts/`, `src/fonts/`, `src/ui_text.h`, `ui.cpp`, `session.cpp`, `include/lv_conf.h` |
| 1.2 | İkon hattı: tasarımdan SVG çıkarma + Node/resvg ile A8 C dizisi; WiFi 4 katman | `icons/`, `src/icons/` |
| 1.3 | Palet `src/ui_palette.h` (tasarım hex'leri) | `ui_palette.h`, `ui.cpp` |
| 1.4 | Ekran yöneticisi: bekleme kalıcı, diğerleri kur/sil, animasyonsuz; bellek ölçümü | `ui.cpp`, `ui.h` |
| 1.5 | `dev` vitrini (ikonlar, başlıklar, kaydırma + kare/sn) + açılışta eksik harf kontrolü | yeni `ui_showcase.cpp`, `cli.cpp` |
| 1.6 | Çizim tamponu 40/68/136 satır × tek/çift ölçümü, seçilen değer | `board.cpp` |
| 1.7 | dev/release derleme, flash + hız DURUM'a | — |

## Yerel sonuç ve saat kapısı (onay 2026-11-07)

Personel kartını okuttuğunda ad ve yön sunucu beklenmeden gösterilir. Yönetici ad, aktiflik veya kart atamasını
değiştirince sunucu bağlı cihaza liste değişikliğini iter; bağlantı yeniden kurulunca tam liste gönderilir.

1. Sözleşme ve sahte sunucu: kalıcı personel listesi için tam liste, atomik değişiklik ve yeniden eşitleme mesajları;
   eski okutma protokolü korunur. Liste sınırları ve geçersiz güncelleme davranışı açıkça tanımlanır.
2. Cihaz: RTC kullanılmaz. Açılışta saat öğrenilmeden okutma kabul edilmez; WiFi/saat bekleme açıklaması gösterilir.
   Saat bilindikten sonra bağlantı kesilse de okutma sürer. Mevcut kuyruk biçimi, bölüm tablosu, gönderme, tekrar
   deneme ve onay mekanizması değişmez; eski saatsiz kayıtların gönderim uyumluluğu korunur.
3. Personel kimliği/adı/aktifliği/kartları kalıcıdır. Kişi başına günlük yön yalnız RAM'de gösterim içindir;
   kuyruk yazımı başarılı olmadan yön ilerlemez. 60 saniyelik tekrar yön değiştirmez. Günlük geçmiş sorgulaması yoktur;
   aynı gün yeniden başlatmada yerel gösterim sunucudan farklı olabilir. Sunucu cevapları nihai sonucu taşır.
4. Derleme ve sahte testler; cihazda saat bilinmeden okutma, normal/tekrar okutma, liste değişikliği, çevrimdışı
   çalışma ve yeniden açılma denemeleri. PRD, DURUM, BULGULAR ve panel devir belgesi güncellenir.

Gecikme ölçümü kullanıcı kararıyla atlandı. Donanım yüklemesi/testi ve gerçek panel değişiklikleri ayrıca yürütülür.

## Doğum günü kutlaması (onay 2026-11-11) — bitti

1. Sözleşme §2.11: isteğe bağlı `birthday` "AA-GG"; sahte sunucu (yönetimde alan + "Bugün"), testler (75/75); panel devir madde 11.
2. Cihaz: `roster` alanı okur/saklar, `roster_birthday_claim` (günde bir kez, ilk giriş, saat şartı). Personel listesi
   bağlantısı tamamlandı: `hello` `localRoster` bildirir, `rosterSnapshot`/`rosterDelta` işlenir (`rosterSync`/`rosterError`),
   açılışta `roster_load`.
3. Ekran: 4 evreli 13,5 sn kutlama (`ui.cpp` `BDAY_*` sabitleri), `img_cake_44`, `img_bird_40`; dokununca kapanır.
4. Ses: şarkının tamamı `CLIP_SARKI` (PSRAM tamponu 224.000 kare), `tone_stop()`, yeni ses çalanı keser.
5. Kartta denendi: `ui demo dogumgunu` + `bday`, sahte sunucuda gerçek kart okutması (kullanıcı: "çalıştı").

## v3 yeniden kurgu (onay 2026-11-11) — sürüm 0.4.0

Gerekçe ve kurallar: PRD §6.4 ve §8 (2026-11-11), sözleşme v3 (§2.6, §2.9, §2.11, §2.12). Agent'lar derleme yapmaz;
`pio` ve `npm test` ana oturumda.

| Dalga | İş | Dosyalar |
|---|---|---|
| 1a | Sahte sunucu v3 + testler + yönetim sayfası (durum raporu, tanımsız okutmalar, günün hareketleri) | `tools/mock-server/**` |
| 1b | Liste: ayrı `roster` bölümü (2 × 32 KB kopya), 50 kişi, parçalı tam liste, sürüm | `roster.*`, `partitions.csv`, `platformio.ini` |
| 1c | Günün sayımı (yeni): kalıcı sayım, 60 sn, gönderilmemiş sayısı, özetle eşitleme, doğum günü bayrağı | yeni `attendance.*` |
| 1d | Ekran: "Kaydedildi" kalkar, "Liste bekleniyor" sonucu, yeni bildirim metinleri | `ui.*`, `ui_text*.h`, `ui_showcase.cpp` |
| 1e | Saat modülü kodu silinir; rapor kaynakları (yeniden başlama nedeni, sayaçlar, saat kaynağı) | `rtc.*` (silinir), `nfc.*`, `timekeeper.*`, `cli.cpp`, `main.cpp` (tek satır), `net.*`, yeni `diag.*` |
| 2 | Bağlama: okutma akışı tek yol, kabul şartı, kuyruk, `dayState`/`today`, liste parçaları, rapor, komut; 0.4.0 | `session.*`, `main.cpp`, `cli.cpp`, `admin_glue.cpp`, `settings.cpp`, `version.h`, `web-yukleme` |
| 3 | Ana oturum: fontlar, dev/release derleme, `npm test`, sahte sunucuyla kart denemesi; kullanıcı kart testi | — |

Kullanıcı testi (tek seferde): normal okutma (ad anında), 60 sn tekrar, WiFi kesip okutma + geri açma, fiş çekip
takma (sayım korunur, saat gelmeden kart alınmaz), panelde ad değiştirme, tanımsız kart, QR girişi.

## Kuyruk güvenliği (plan 2026-11-13; onay 2026-11-14, kullanıcı: "onaylıyorum") — sürüm 0.6.0, uygulamada

**Neden:** ürün mağazaya satılacak. İnternet kesintisinde biriken okutmalar maaş/puantaj verisidir; bugünkü kod bazı
durumlarda bunları **sessizce siler**. Kimse fark etmez (ekranda/panelde iz yok). Hedef: gönderilmemiş kayıt hiçbir
otomatik durumda silinmez; silinmek zorunda kalırsa sayısı olay günlüğüyle panele gider.

### Bulgular (kod okuması 2026-11-12, cihazda tetiklenmedi)

| # | Sorun | Yer | Sonuç |
|---|---|---|---|
| K1 | Tanımlama okutması kuyruğa yazılmaz ama kuyruk sıra numarasını (`seq`) tüketir | `session.cpp` `enroll_scan` (`++s_seq`) | Açılışta "sırada boşluk" (`gap`) görülür |
| K2 | `gap`, `cursorBad`, `corrupt` görülünce **tüm kuyruk silinir** (yorumda "geliştirme cihazı", release'te de çalışır) | `main.cpp` `queue_setup` (`queue_erase_all`) | K1 + gönderilmemiş kayıt + yeniden başlama = hepsi gider |
| K3 | Gönderim yürüyüşü (`queue_peek`/`queue_ack`) yalnız etiketi kontrol eder, CRC'yi değil | `queue.cpp` | Bozuk bayt içeren kayıt sunucuya gidebilir |
| K4 | Kayıt "gönderildi" işaretlenip günün sayımı yazılmadan güç giderse kişinin `pending`'i 1'de kalır; kuyruk silinince de `att` temizlenmez | `session.cpp` `on_scan_result`, `attendance.cpp` | Sunucu düzeltmesi gece yarısına kadar uygulanmaz, yön ters görünebilir |
| K5 | `pending` artışı yalnız aktif kişi okutmasında, düşüşü sunucu `staffId`'sine göre; eşleşmeyince başka kişinin sayacı düşer | `attendance.cpp` `att_on_scan_result` | Kuyrukta kayıt varken sunucu sayımı yerelin üstüne yazar |
| K6 | Gece yarısına yakın dünden gelen `checkin` günü dünün tarihine sıfırlar; `att_decide` gün kontrolü yapmaz | `attendance.cpp` `att_on_checkin`, `att_decide` | Bugünün sayımı silinebilir |

### Önerilen kararlar (kullanıcı onayı gerekir)

- **D1 — Tanımlama kimliği ayrı aralıktan:** tanımlama okutmasının `scanId`'si yine `<bootId>-<sıra>` biçiminde ama sıra
  900001'den başlayan ayrı sayaçtan gelir; kuyruk sırasına dokunmaz. Sözleşme biçimi değişmez; sözleşmeye "sıra
  ardışık olmak zorunda değildir" notu (sunucu zaten yalnız tekilliğe bakıyor; sahte sunucu sırayı ayrıştırmıyor).
- **D2 — Kurtarma: gönderilmemiş kayıt otomatik silinmez.**
  - `gap` / `cursorBad`: yalnız olay (`queueGap`), kuyruk olduğu gibi kullanılır (yürüyüş zaten bunlara dayanıklı).
  - Tek bozuk kayıt (CRC/etiket): o yuva "ölü" işaretlenir (yalnız bit temizleme, blok silinmez), olay `queueBadSlot`
    (a = bozuk sayısı); diğer kayıtlar korunur.
  - Yapısal bozukluk (aynı blok sırası iki kez, okunamayan blok başlığı): **yeniden kurma** — geçerli gönderilmemiş
    kayıtlar PSRAM'e okunur (en çok ~4.000 × 32 B), bölüm silinir, kayıtlar **aynı bootId/seq ile** sırayla yeniden
    yazılır (scanId değişmez, sunucu tekrarı ayıklar). Olay `queueRebuilt` (a = kurtarılan, b = kaybedilen).
    Risk: bu ~2 sn içinde elektrik giderse kayıtlar gider (bugün her durumda gidiyor). Kabul edilirse uygulanır.
  - `queueWiped` olayı yalnız "Cihazı sıfırla"da kalır.
- **D3 — CRC'siz kayıt gönderilmez:** `queue_peek`/`queue_ack` CRC tutmayan kaydı atlar ve ölü işaretler, olay `queueBadSlot`.
- **D4 — Günün sayımı kuyruktan doğrulanır:** açılışta her kişinin `pending`'i kuyruktaki gönderilmemiş kayıtlardan
  yeniden hesaplanır (kuyruk tek doğru kaynak; K4 ve kuyruk silindikten sonraki takılma biter). Ack'te `pending` yalnız
  kaydın kendi `flags`'inde yön biti varsa (yani yazılırken artırıldıysa) ve kaydın UID'sinin kişisi için düşer (K5).
  `att_on_checkin` dünün tarihli `at` için günü sıfırlamaz, yalnız yok sayar; `att_decide` başında `ensure_day` (K6).

### Uygulama (iki geliştirici, ayrı dosyalar, paralel)

| Parça | İş | Dosyalar |
|---|---|---|
| A | D2, D3; yeni olay kodları (`queueGap`, `queueBadSlot`, `queueRebuilt`); dev test komutları: `kuyruk ekle N` (test UID'li sahte kayıt), `kuyruk boz` (son kaydın CRC'sini boz), `kuyruk bosluk` (sırada boşluk bırakan kayıt) | `queue.*`, `main.cpp`, `evlog.*`, `cli.cpp` |
| B | D1, D4 | `session.cpp`, `attendance.*` |
| C | Sözleşme notu (§2.6 sıra ardışık değil, §2.13 yeni kodlar), sahte sunucu testi (ardışık olmayan scanId), `PANEL-DEVIR.md` | `docs/`, `tools/mock-server/**` (ana oturum) |

### Doğrulama

1. Dev/release derleme, `npm test`.
2. Kartta (sahte sunucu kapalı): `kuyruk ekle 10` → `kuyruk bosluk` → yeniden başlat → 11 kayıt duruyor, `queueGap` olayı;
   sunucu açılınca 11 kayıt **bir kez** geliyor (yönetim ucundan sayılır).
3. `kuyruk ekle 5` → `kuyruk boz` → yeniden başlat → 4 kayıt gidiyor, bozuk olan gitmiyor, `queueBadSlot`.
4. Önceki tetik (K1): tanımlama modunda kart + bekleyen kayıt + yeniden başlat → `queue: BOZUK` görünmüyor.
5. Yeniden kurma: geliştirmede yapısal bozukluk elle üretilir (`kuyruk cift`, yalnız dev), kayıtlar korunuyor.
6. Sayım: WiFi kapalı 3 okutma → fiş çek/tak → `att` çıktısında `bekleyen` = kuyruktaki sayı; WiFi açılınca 0.
7. Kullanıcı: normal okutma + WiFi kesik okutma + fiş çekme senaryosu (5 dk).

Sonra sürüm 0.5.0 (bugünkü okuyucu + olay günlüğü işiyle birlikte ya da ayrı commit), `web-yukleme` paketi.
