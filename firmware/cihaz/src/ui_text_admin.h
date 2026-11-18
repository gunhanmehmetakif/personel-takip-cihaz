// Texts for the admin PIN, menu, dialogs (ui_admin.cpp): X(name, font suffix, "text"), same rules as ui_text.h.
#pragma once

#define UI_TEXTS_ADMIN(X) \
  /* PIN page (PinGiris, PinYanlis) */ \
  X(T_ADMIN_CAPTION, b500_13, "Yönetim") \
  X(T_ADMIN_PIN_TITLE, b600_24, "PIN girin") \
  X(T_ADMIN_PIN_HINT, b400_14, "Yönetim menüsünü açmak için yönetici PIN'ini girin.") \
  X(T_ADMIN_PIN_WRONG, b600_14, "PIN yanlış, tekrar deneyin") \
  X(T_ADMIN_PIN_LOCKED_FMT, b600_14, "Kilitli, %u sn bekleyin") \
  X(T_ADMIN_CANCEL, b600_17, "İptal") \
  X(T_ADMIN_ENTER, b700_16, "Gir") \
  /* menu (YonetimMenusu) */ \
  X(T_ADMIN_MENU_TITLE, b600_18, "Yönetim") \
  X(T_ADMIN_CLOSE, b600_15, "Kapat") \
  X(T_ADMIN_K_DEVICE, b400_13, "Cihaz") \
  X(T_ADMIN_K_VERSION, b400_13, "Sürüm") \
  X(T_ADMIN_MAKER, b400_12, "Yapımcı: Mehmet Akif GÜNHAN") \
  X(T_ADMIN_K_IP, b400_13, "IP") \
  X(T_ADMIN_K_SIGNAL, b400_13, "Sinyal") \
  X(T_ADMIN_K_SERVER, b400_13, "Sunucu") \
  X(T_ADMIN_K_PENDING, b400_13, "Bekleyen") \
  X(T_ADMIN_V_NONE, b600_13, "Yok") \
  X(T_ADMIN_V_SERVER_UP, b600_13, "Bağlı") \
  X(T_ADMIN_V_SERVER_DOWN, b600_13, "Yok") \
  X(T_ADMIN_V_SIGNAL_FMT, b600_13, "%d dBm, %s") \
  X(T_ADMIN_V_SIGNAL_GOOD, b600_13, "iyi") \
  X(T_ADMIN_V_SIGNAL_MID, b600_13, "orta") \
  X(T_ADMIN_V_SIGNAL_WEAK, b600_13, "zayıf") \
  X(T_ADMIN_V_PENDING_FMT, b600_13, "%u kayıt") \
  X(T_ADMIN_BRIGHTNESS, b600_14, "Parlaklık") \
  X(T_ADMIN_VOLUME, b600_14, "Ses") \
  X(T_ADMIN_PCT_FMT, b400_13, "%%%d") \
  X(T_ADMIN_WIFI, b600_14, "WiFi değiştir") \
  X(T_ADMIN_SERVER, b600_14, "Sunucu adresi") \
  X(T_ADMIN_RESTART, b600_14, "Yeniden başlat") \
  X(T_ADMIN_DIAG, b600_14, "Teşhis") \
  X(T_ADMIN_DIAG_BACK, b600_15, "Geri") \
  X(T_ADMIN_DIAG_REINIT, b600_15, "Okuyucuyu yeniden kur") \
  X(T_ADMIN_DIAG_READER_FMT, b400_13, "Kart okuyucu: %s") \
  X(T_ADMIN_DIAG_WORKING, b400_13, "Çalışıyor") \
  X(T_ADMIN_DIAG_NOT_WORKING, b400_13, "Çalışmıyor") \
  X(T_ADMIN_DIAG_RESETS_FMT, b400_13, "Yeniden kurma: %u") \
  X(T_ADMIN_DIAG_READY_FMT, b400_13, "Hazır bildirimi: %s") \
  X(T_ADMIN_DIAG_IRQ, b400_13, "IRQ") \
  X(T_ADMIN_DIAG_POLL, b400_13, "Yoklama") \
  X(T_ADMIN_DIAG_WIRE_FMT, b400_13, "Sıfırlama teli: %s") \
  X(T_ADMIN_DIAG_YES, b400_13, "Var") \
  X(T_ADMIN_DIAG_NO, b400_13, "Yok") \
  X(T_ADMIN_DIAG_LAST_FMT, b400_13, "Son kart: %u sn önce") \
  X(T_ADMIN_DIAG_LAST_NONE, b400_13, "Son kart: -") \
  X(T_ADMIN_DIAG_BOOT_FMT, b400_13, "Açılış: %s (önceki: %s)") \
  X(T_ADMIN_DIAG_WIFI_UP, b400_13, "WiFi: Bağlı") \
  X(T_ADMIN_DIAG_WIFI_NOT_FOUND, b400_13, "Son sorun: Ağ bulunamadı") \
  X(T_ADMIN_DIAG_WIFI_AUTH, b400_13, "Son sorun: Şifre kabul edilmedi") \
  X(T_ADMIN_DIAG_WIFI_LOST, b400_13, "Son sorun: Bağlantı koptu") \
  X(T_ADMIN_DIAG_WIFI_OTHER_FMT, b400_13, "Son sorun: Diğer (kod %u)") \
  X(T_ADMIN_DIAG_EVENTS, b600_16, "Son olaylar") \
  X(T_ADMIN_DIAG_EVENT_FMT, b400_13, "%s  %s  %ld") \
  X(T_ADMIN_EV_BOOT, b400_13, "Açılış") \
  X(T_ADMIN_EV_NFC_LOST, b400_13, "Okuyucu gitti") \
  X(T_ADMIN_EV_NFC_BACK, b400_13, "Okuyucu geldi") \
  X(T_ADMIN_EV_WIFI_DOWN, b400_13, "WiFi koptu") \
  X(T_ADMIN_EV_WIFI_UP, b400_13, "WiFi geldi") \
  X(T_ADMIN_EV_WS_DOWN, b400_13, "Sunucu koptu") \
  X(T_ADMIN_EV_WS_UP, b400_13, "Sunucu geldi") \
  X(T_ADMIN_EV_TIME_SET, b400_13, "Saat alındı") \
  X(T_ADMIN_EV_QUEUE_FULL, b400_13, "Kuyruk dolu") \
  X(T_ADMIN_EV_QUEUE_WIPED, b400_13, "Kuyruk silindi") \
  X(T_ADMIN_EV_ROSTER_ERROR, b400_13, "Liste hatası") \
  X(T_ADMIN_EV_ENROLL_TIMEOUT, b400_13, "Tanımlama yanıtsız") \
  X(T_ADMIN_EV_LOW_HEAP, b400_13, "Bellek az") \
  X(T_ADMIN_UNPAIR, b600_14, "Eşleşmeyi kaldır")   X(T_ADMIN_FACTORY_RESET, b600_14, "Cihazı sıfırla") \
  /* confirm dialogs (OnayPenceresi, OnayYenidenBaslat) */ \
  X(T_ADMIN_BACK, b600_16, "Vazgeç") \
  X(T_ADMIN_RESTART_TITLE, b600_20, "Cihaz yeniden başlatılsın mı?") \
  X(T_ADMIN_RESTART_TEXT, b400_15, "Yaklaşık 15 saniye kart okunmaz. Bekleyen okutmalar silinmez.") \
  X(T_ADMIN_RESTART_YES, b700_16, "Yeniden başlat") \
  X(T_ADMIN_UNPAIR_TITLE, b600_20, "Eşleşme kaldırılsın mı?") \
  X(T_ADMIN_UNPAIR_TEXT, b400_15, "Cihaz panelden ayrılır, okutmalar kaydedilmez. Yeniden bağlamak için panelden yeni kod gerekir.") \
  X(T_ADMIN_UNPAIR_YES, b700_16, "Kaldır")   X(T_ADMIN_RESET_TITLE, b600_20, "Cihaz sıfırlansın mı?")   X(T_ADMIN_RESET_TEXT, b400_15, "WiFi, sunucu adresi, eşleşme ve ayarlar silinir. Cihaz kurulum ekranıyla açılır.")   X(T_ADMIN_RESET_PENDING_FMT, b600_15, "Gönderilmemiş %u kayıt da silinecek.")   X(T_ADMIN_RESET_YES, b700_16, "Sıfırla")
