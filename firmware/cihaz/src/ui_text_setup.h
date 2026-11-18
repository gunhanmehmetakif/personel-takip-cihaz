// Texts for the setup flow (ui_setup.cpp): X(name, font suffix, "text"), same rules as ui_text.h.
#pragma once

#define UI_TEXTS_SETUP(X) \
  /* boot page (Acilis) */ \
  X(T_SETUP_BRAND, sc700_40, "Personel takip") \
  X(T_SETUP_BRAND_SUB, b500_16, "Personel giriş cihazı") \
  X(T_SETUP_STEP_WIFI, b600_16, "WiFi") \
  X(T_SETUP_STEP_TIME, b600_16, "Saat") \
  X(T_SETUP_STEP_SERVER, b600_16, "Sunucu") \
  X(T_SETUP_D_WAIT, b400_13, "Bekleniyor") \
  X(T_SETUP_D_CONNECTING, b400_13, "Bağlanıyor") \
  X(T_SETUP_D_CONNECTED, b400_13, "Bağlandı") \
  X(T_SETUP_D_NOT_PAIRED, b400_13, "Eşleşme gerekli") \
  X(T_SETUP_D_TIME_FMT, b400_13, "%02d:%02d") \
  X(T_SETUP_VERSION_FMT, b400_12, "Sürüm %s · Mehmet Akif GÜNHAN") \
  /* step captions */ \
  X(T_SETUP_STEP_1, b500_13, "Kurulum, adım 1 / 3") \
  X(T_SETUP_STEP_2, b500_13, "Kurulum, adım 2 / 3") \
  X(T_SETUP_STEP_3, b500_13, "Kurulum, adım 3 / 3") \
  /* WiFi list (WifiSecimi) */ \
  X(T_SETUP_WIFI_TITLE, b600_22, "WiFi ağı seçin") \
  X(T_SETUP_RESCAN, b600_15, "Yeniden tara") \
  X(T_SETUP_SCANNING, b600_17, "Ağlar taranıyor…") \
  X(T_SETUP_SCAN_FAIL, b600_17, "Tarama başarısız. Yeniden tarayın.") \
  X(T_SETUP_SCAN_EMPTY, b600_17, "Ağ bulunamadı. Yeniden tarayın.") \
  /* WiFi password (WifiSifre) and the keyboards */ \
  X(T_SETUP_PASS_LABEL_FMT, b500_12, "Kurulum, adım 2 / 3: %s şifresi") \
  X(T_SETUP_KEY_SPACE, b500_18, "boşluk") \
  X(T_SETUP_KEY_DELETE, b500_18, "Sil") \
  X(T_SETUP_KEY_CONNECT, b500_18, "Bağlan") \
  X(T_SETUP_KEY_SAVE, b500_18, "Kaydet") \
  /* connecting and failure (WifiBaglanamadi) */ \
  X(T_SETUP_CONNECTING, b600_24, "Ağa bağlanılıyor…") \
  X(T_SETUP_CANCEL, b600_16, "İptal") \
  X(T_SETUP_WIFI_FAIL_TITLE, b600_24, "Ağa bağlanılamadı") \
  X(T_SETUP_WIFI_FAIL_AUTH_TITLE, b600_24, "Şifre kabul edilmedi") \
  X(T_SETUP_WIFI_FAIL_AUTH_HINT, b400_15, "Şifreyi kontrol edip yeniden girin.") \
  X(T_SETUP_WIFI_FAIL_NOT_FOUND_TITLE, b600_24, "Ağ bulunamadı") \
  X(T_SETUP_WIFI_FAIL_NOT_FOUND_HINT, b400_15, "Ağ kapalı ya da cihaza çok uzak olabilir.") \
  X(T_SETUP_WIFI_FAIL_HINT, b400_15, "Şifre yanlış olabilir ya da cihaz ağdan çok uzakta.") \
  X(T_SETUP_WIFI_FAIL_HINT_OPEN, b400_15, "Ağ yanıt vermedi ya da cihaz ağdan çok uzakta.") \
  X(T_SETUP_OTHER_NET, b600_16, "Başka ağ seç") \
  X(T_SETUP_RETYPE, b700_16, "Şifreyi yeniden gir") \
  X(T_SETUP_RETRY, b700_16, "Yeniden dene") \
  /* pairing code (EslestirmeKodu) */ \
  X(T_SETUP_PAIR_TITLE, b600_24, "Eşleştirme kodu") \
  X(T_SETUP_PAIR_HINT, b400_14, "Panelde Personeller sayfasındaki Cihaz ekle düğmesi 8 haneli bir kod verir. Kod 10 dakika geçerli.") \
  X(T_SETUP_PAIR_BAD_CODE, b600_14, "Kod geçersiz ya da süresi dolmuş. Panelden yeni kod alın.") \
  X(T_SETUP_PAIR_UNREACHABLE, b600_14, "Sunucuya ulaşılamadı. Sunucu adresini ve interneti kontrol edin.") \
  X(T_SETUP_SERVER_CAPTION, b400_12, "Sunucu") \
  X(T_SETUP_SERVER_UNSET, b600_13, "Ayarlanmadı") \
  X(T_SETUP_CHANGE, b600_14, "Değiştir") \
  X(T_SETUP_PAIR_BTN, b700_16, "Bağla") \
  X(T_SETUP_PAIR_AGAIN, b700_16, "Tekrar") \
  X(T_SETUP_PAIR_BUSY, b700_16, "Bekle…") \
  X(T_SETUP_PAIR_WORKING, b400_14, "Sunucuya bağlanılıyor…") \
  /* server address (SunucuAdresi) */ \
  X(T_SETUP_SERVER_PROMPT, b500_12, "Sunucu adresi (panelin adresi)") \
  X(T_SETUP_SERVER_BAD, b500_12, "Adres geçersiz. Örnek: https://panel.ornek.com") \
  X(T_SETUP_SERVER_HTTPS_ONLY, b500_12, "Yalnız https:// ile başlayan adres kullanılabilir")
