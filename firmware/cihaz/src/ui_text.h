// All fixed on-screen texts: X(name, font suffix, "text"). The font suffix is the font the text is drawn with
// (lv_font_<suffix>). Large fonts (sc600_92, sc700_*) are generated with only the letters used here, so after
// adding or changing a text run fonts/build_fonts.ps1 again; a missing letter renders blank on screen.
#pragma once

#define UI_TEXTS(X) \
  /* status bar */ \
  X(T_WIFI_NONE, b600_16, "WiFi yok") \
  X(T_WIFI_WEAK, b600_16, "Zayıf") \
  X(T_WIFI_MEDIUM, b600_16, "Orta") \
  X(T_WIFI_STRONG, b600_16, "Güçlü") \
  X(T_SERVER_UP, b600_16, "Sunucu bağlı") \
  X(T_SERVER_DOWN, b600_16, "Sunucu yok") \
  X(T_PENDING_FMT, b600_16, "Bekleyen %u") \
  /* clock and date */ \
  X(T_CLOCK_UNSET, sc600_92, "--:--") \
  X(T_DATE_UNSET, b600_20, "Saat ayarlı değil") \
  X(T_DATE_FMT, b600_20, "%d %s %d · %s") \
  X(T_DAY_SUN, b600_20, "Pazar") \
  X(T_DAY_MON, b600_20, "Pazartesi") \
  X(T_DAY_TUE, b600_20, "Salı") \
  X(T_DAY_WED, b600_20, "Çarşamba") \
  X(T_DAY_THU, b600_20, "Perşembe") \
  X(T_DAY_FRI, b600_20, "Cuma") \
  X(T_DAY_SAT, b600_20, "Cumartesi") \
  X(T_MONTH_JAN, b600_20, "Ocak") \
  X(T_MONTH_FEB, b600_20, "Şubat") \
  X(T_MONTH_MAR, b600_20, "Mart") \
  X(T_MONTH_APR, b600_20, "Nisan") \
  X(T_MONTH_MAY, b600_20, "Mayıs") \
  X(T_MONTH_JUN, b600_20, "Haziran") \
  X(T_MONTH_JUL, b600_20, "Temmuz") \
  X(T_MONTH_AUG, b600_20, "Ağustos") \
  X(T_MONTH_SEP, b600_20, "Eylül") \
  X(T_MONTH_OCT, b600_20, "Ekim") \
  X(T_MONTH_NOV, b600_20, "Kasım") \
  X(T_MONTH_DEC, b600_20, "Aralık") \
  /* notice line */ \
  X(T_NOTICE_IDLE, b600_36, "Kartınızı okutun") \
  X(T_NOTICE_REVOKED, b600_36, "Eşleşme geçersiz") \
  X(T_NOTICE_NO_WIFI, b600_36, "WiFi ayarı gerekli") \
  X(T_NOTICE_PAIRING, b600_36, "Eşleşiyor…") \
  X(T_NOTICE_UNPAIRED, b600_36, "Eşleşme gerekli") \
  /* enrolment panel */ \
  X(T_ENROLL_TITLE, b600_24, "Kart tanımlama") \
  X(T_ENROLL_HINT, b600_20, "saniye kaldı · kartı okuyucuya yaklaştırın") \
  X(T_ENROLL_CANCEL, b600_24, "İptal") \
  /* result titles (drawn at 54 px; long ones drop to 40 px, which carries the same letters) */ \
  X(T_RESULT_IN, sc700_88, "GİRİŞ") \
  X(T_RESULT_OUT, sc700_88, "ÇIKIŞ") \
  X(T_RESULT_UNKNOWN, sc700_54, "TANIMSIZ KART") \
  X(T_RESULT_INACTIVE, sc700_54, "PERSONEL PASİF") \
  X(T_RESULT_ENROLLED, sc700_54, "KART ATANDI") \
  X(T_RESULT_CONFLICT, sc700_54, "TANIMLANAMADI") \
  X(T_RESULT_SAVED, sc700_54, "KAYDEDİLDİ") \
  X(T_RESULT_RANDOM, sc700_54, "BU KART KULLANILAMAZ") \
  X(T_RESULT_QUEUE_FULL, sc700_54, "KUYRUK DOLU") \
  X(T_RESULT_QUEUE_ERROR, sc700_54, "KAYIT HATASI") \
  X(T_RESULT_UNPAIRED, sc700_54, "EŞLEŞME YOK") \
  X(T_IDENTIFY, sc700_54, "BEN BURADAYIM") \
  /* result sub lines */ \
  X(T_RESULT_CONFLICT_FMT, b600_36, "Bu kart %s tanımlı") \
  X(T_RESULT_SAVED_SUB, b600_24, "Bağlantı gelince gönderilecek") \
  X(T_RESULT_RANDOM_SUB, b600_24, "Kart her okutmada farklı kimlik veriyor") \
  X(T_RESULT_QUEUE_FULL_SUB, b600_24, "Yöneticiye haber verin") \
  X(T_RESULT_UNPAIRED_SUB, b600_24, "Cihaz henüz eşleşmedi") \
  /* design headings not used yet */ \
  X(T_DESIGN_SAVED_66, sc700_66, "KAYDEDİLDİ") \
  X(T_DESIGN_PERCENT, sc700_64, "%") \
  X(T_DESIGN_QUEUE_FULL, sc700_54, "KAYIT YERİ DOLU") \
  X(T_DESIGN_MAINTENANCE, sc700_46, "Bakım yapılıyor") \
  X(T_DESIGN_UPDATE_NEEDED, sc700_46, "Güncelleme gerekli") \
  X(T_DESIGN_NAME_SAMPLE, sc700_40, "Dağcı Doğal") \
  X(T_DESIGN_ENROLLED_40, sc700_40, "Kart atandı")

#define UI_TEXT_DECL(n, f, s) inline constexpr char n[] = s;
UI_TEXTS(UI_TEXT_DECL)
#undef UI_TEXT_DECL
