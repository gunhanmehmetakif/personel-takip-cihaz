# DURUM — Personel Takip Cihazı

Son güncelleme: 2026-11-18 (sürüm 0.6.1, WiFi bağlantı yöneticisi). Sözleşme `docs/cihaz-api-sozlesmesi.md` (**v3 + eki**).
İddialar `docs/BULGULAR.md`, test düzeni `docs/test-duzeni.md`, panel devri `docs/PANEL-DEVIR.md`.
Ekran tasarımları: https://claude.ai/artifact/SizX9FgHYeu8ohgWnXJLt1

## Bitenler (tek satır)

- Adım 0-5 (tasarım, altyapı, günlük ekranlar, kurulum, QR, yönetim), sözleşme v1→v3, sahte sunucu (`npm test` 102/102).
- 0.3.0 doğum günü + sesler; 0.4.0 v3 yerel öncelikli; 0.5.0 okuyucu dayanıklılığı (RSTPDN IO7, IRQ IO6), olay günlüğü,
  Teşhis sayfası. Kullanıcı denedi (2026-11-14): Teşhis, IRQ ile okutma, "kimsin sen" sesi iyi.
- **0.6.0 kuyruk güvenliği (2026-11-14, commit yok):** gönderilmemiş kayıt otomatik silinmez; bozuk kayıt atlanır;
  yapısal bozuklukta PSRAM ile yeniden kurma; tanımlama `scanId`'si 900001'den; bekleyen sayım açılışta kuyruktan.
  Kartta dev ile doğrulandı (B51). Yeni olaylar `queueGap`, `queueBadSlot`, `queueRebuilt`. Seri: `kuyruk`,
  `kuyruk ekle N|boz|bosluk|cift` (yalnız dev). dev %68,4, release %67,5.
- **0.6.1 WiFi bağlantı yöneticisi (2026-11-18):** saha hatası: kayıtlı ağ yokken "WiFi değiştir" taraması hep
  başarısız (B53). Kütüphanenin otomatik tekrarı kapalı; `net.cpp` kendi durum makinesi (bekleme 0/5/10/20/30 sn,
  tarama her durumda öncelikli, deneme id'li, iptal/başarısızlıkta kayıtlı ağa dönüş yöneticide). Kopma nedeni
  ekranda (uyarı + alt satır, QR, deneme sonucu, Teşhis); panele gitmez (PRD 2026-11-18). dev %68,5, release %67,6.
  **Kartta denenmedi** (USB port görünmedi); kullanıcı panelden yükleyip deneyecek.
- Kararlar 2026-11-14: PIN panelde her zaman görünür, cihaz eklerken zorunlu, USB'den PIN sıfırlama yok;
  `firmware` tüm cihazlara tek değer (PRD karar kaydı, sözleşme §4).
- Temizlik: kullanılmayan `pal::SAVED_*` ve `sc700_66` fontu silindi.

## Sıradaki adımlar

0. 0.6.1 kart testi: kayıtlı ağ kapalıyken WiFi değiştir listesi gelir; bağlıyken tarama (sunucu kopmamalı); modem
   kapat/aç sonrası ≤30 sn dönüş; yanlış şifrede "Şifre kabul edilmedi"; iptal + hemen yeniden dene (eski sonuç
   karışmamalı). Seri log: `wifi: A -> B (sebep=..)`.
1. GitHub: gizli depo `gunhanmehmetakif/personel-takip-cihaz`, son release `v0.6.1` (2026-11-18). Yeni sürüm = `pio run -e release` + `gh release create vX.Y.Z` (3 dosya, "Neler değişti", SHA-256), onayla.
2. Panel tarafı (panel projesi): PT2e olay günlüğü + PIN → PT2c yerel gerçek kart (0.6.0 kuyruk denemesi burada) → PT4 GitHub'dan USB güncelleme.
3. 24 saat dayanıklılık (Adım 6, sunucu işini bekletmez): sahte sunucuya bağlı gece prizde; gün içinde 3-4 fiş
   çek/tak, bir kez modem kapat/aç; kuyruk dolu testi (`kuyruk ekle` ile); bellek ve olay günlüğü izlenir.
4. B52 kuyruk boşaltma yavaşlığı (~1,4 kayıt/sn, cihaz alış tarafı): araştırılacak (veri kaybı yok).
5. Küçük: PIN "Gir" tuşu / klavye Sil-Shift notu belirsiz; kullanıcı ekranda sorun görürse eklenir.

## Açık konular

- Açılışta ara sıra bir kez `listA hata` → kendiliğinden toparlanma (sebep bilinmiyor; 24 saat testinde izlenecek).
- `queueGap` bozuk kayıt atlandıktan sonraki açılışta da görülür (sırada delik); yalnız bilgi.

## Bilinen sorunlar

- Saat modülü yok: elektrik + internet birlikte giderse internet dönene kadar okutma alınmaz (karar A).
- WebSockets projede yamalı kopya (`lib/WebSockets/PATCHES.md`).
- PlatformIO factory'li tablodan sınırı okuyamıyor: `board_upload.maximum_size` elle (B39).
- Agent'lar string literal içindeki `\n`'yi gerçek satır sonuna çevirebiliyor; PowerShell 5.1 `Set-Content` Türkçe
  karakteri bozar (Bash `sed` ya da node betiği kullan). Yeni metin eklenince `fonts/build_fonts.ps1`.
- Seri test betiği `ser.py` (adım JSON'u: `cmd`/`wait`/`reset`/`http`) oturum scratchpad'inde; kalıcı değil.
