// All fixed on-screen texts: X(name, font suffix, "text"). The font suffix is the font the text is drawn with
// (lv_font_<suffix>). Large fonts (sc600_92, sc700_*) are generated with only the letters used here, so after
// adding or changing a text run fonts/build_fonts.ps1 again; a missing letter renders blank on screen.
#pragma once
#include "ui_text_setup.h"
#include "ui_text_qr.h"
#include "ui_text_admin.h"

#define UI_TEXTS_CORE(X) \
  /* bottom bar */ \
  X(T_WIFI_NONE, b400_13, "WiFi yok") \
  X(T_WIFI_WEAK, b400_13, "Zayıf") \
  X(T_WIFI_MEDIUM, b400_13, "Orta") \
  X(T_WIFI_STRONG, b400_13, "Güçlü") \
  X(T_SERVER_UP, b400_13, "Sunucu bağlı") \
  X(T_SERVER_DOWN, b400_13, "Sunucu yok") \
  X(T_PENDING_FMT, b600_13, "%u kayıt bekliyor") \
  X(T_UPDATE_AVAILABLE, b600_13, "Güncelleme var") \
  /* clock and date */ \
  X(T_CLOCK_UNSET, sc600_92, "--:--") \
  X(T_DATE_UNSET, b500_20, "Saat ayarlı değil") \
  X(T_DATE_FMT, b500_20, "%d %s %s") \
  X(T_DAY_SUN, b500_20, "Pazar") \
  X(T_DAY_MON, b500_20, "Pazartesi") \
  X(T_DAY_TUE, b500_20, "Salı") \
  X(T_DAY_WED, b500_20, "Çarşamba") \
  X(T_DAY_THU, b500_20, "Perşembe") \
  X(T_DAY_FRI, b500_20, "Cuma") \
  X(T_DAY_SAT, b500_20, "Cumartesi") \
  X(T_MONTH_JAN, b500_20, "Ocak") \
  X(T_MONTH_FEB, b500_20, "Şubat") \
  X(T_MONTH_MAR, b500_20, "Mart") \
  X(T_MONTH_APR, b500_20, "Nisan") \
  X(T_MONTH_MAY, b500_20, "Mayıs") \
  X(T_MONTH_JUN, b500_20, "Haziran") \
  X(T_MONTH_JUL, b500_20, "Temmuz") \
  X(T_MONTH_AUG, b500_20, "Ağustos") \
  X(T_MONTH_SEP, b500_20, "Eylül") \
  X(T_MONTH_OCT, b500_20, "Ekim") \
  X(T_MONTH_NOV, b500_20, "Kasım") \
  X(T_MONTH_DEC, b500_20, "Aralık") \
  /* idle notice and sub lines */ \
  X(T_NOTICE_IDLE, b600_23, "Kartınızı okutun") \
  X(T_NOTICE_REVOKED, b600_23, "Eşleşme geçersiz") \
  X(T_NOTICE_NO_WIFI, b600_23, "WiFi ayarı gerekli") \
  X(T_NOTICE_WIFI_NOT_FOUND, b600_23, "WiFi bulunamadı") \
  X(T_NOTICE_WIFI_AUTH, b600_23, "WiFi şifresi yanlış") \
  X(T_NOTICE_WIFI_CHANGE, b400_15, "Yönetimden WiFi değiştirin") \
  X(T_NOTICE_PAIRING, b600_23, "Eşleşiyor…") \
  X(T_NOTICE_UNPAIRED, b600_23, "Eşleşme gerekli") \
  X(T_NOTICE_TIME, b600_23, "Saat bekleniyor") \
  X(T_NOTICE_ROSTER, b600_23, "Personel listesi hatası") \
  X(T_NOTICE_ROSTER_WAIT, b600_23, "Personel listesi bekleniyor") \
  X(T_NOTICE_NFC, b600_23, "Kart okuyucu çalışmıyor") \
  X(T_NOTICE_QUEUE_OLD_FMT, b600_23, "Kayıtlar %u gündür gönderilemedi") \
  X(T_IDLE_SUB_ONLINE, b400_15, "ya da QR'ı telefonla tarayın") \
  X(T_IDLE_SUB_OFFLINE, b400_15, "Kartla giriş çalışıyor, kayıt saklanır") \
  /* idle QR area */ \
  X(T_QR_CAPTION_ON, b500_13, "Telefonla okutun") \
  X(T_QR_CAPTION_OFF, b500_13, "Telefonla giriş kapalı") \
  X(T_QR_OVERLAY_NO_WIFI, b700_15, "WiFi bağlantısı yok") \
  X(T_QR_OVERLAY_WIFI_NOT_FOUND, b700_15, "Kayıtlı WiFi bulunamadı") \
  X(T_QR_OVERLAY_WIFI_AUTH, b700_15, "WiFi şifresi kabul edilmedi") \
  X(T_QR_OVERLAY_NO_SERVER, b700_15, "Sunucuya ulaşılamıyor") \
  X(T_QR_OVERLAY_SUB, b400_12, "QR şu an çalışmıyor") \
  /* long press (admin menu) card */ \
  X(T_HOLD_TITLE, b600_17, "Yönetim menüsü") \
  X(T_HOLD_SUB, b400_14, "Açılması için basılı tutun") \
  /* enrolment */ \
  X(T_ENROLL_TITLE, b600_16, "Kart tanımlama") \
  X(T_ENROLL_SECS_FMT, b600_15, "%d sn") \
  X(T_ENROLL_SUB, b500_19, "için yeni kartı okuyucuya tutun") \
  X(T_ENROLL_NOTE, b400_14, "Bu sırada giriş ve çıkış alınmaz.") \
  X(T_ENROLL_CANCEL, b600_17, "İptal") \
  X(T_ENROLLED_TITLE, sc700_40, "Kart atandı") \
  X(T_ENROLLED_NOTE, b400_15, "Bu kartla artık giriş ve çıkış yapabilir. Eski kartı geçersiz oldu.") \
  X(T_ENROLLED_FOOT, b400_13, "Birkaç saniye içinde ana ekrana dönülecek") \
  X(T_CONFLICT_TITLE, b600_24, "Bu kart başka birine tanımlı") \
  X(T_CONFLICT_NOTE_FMT, b400_15, "Başka bir kart okutun ya da önce bu kartı %s panelden kaldırın.") \
  X(T_CONFLICT_SOMEONE_ABL, b400_15, "başka bir personelden") \
  /* result titles (drawn at 54 px; long ones drop to 40 px, which carries the same letters) */ \
  X(T_RESULT_IN, sc700_88, "GİRİŞ") \
  X(T_RESULT_OUT, sc700_88, "ÇIKIŞ") \
  X(T_RESULT_UNKNOWN, sc700_54, "TANIMSIZ KART") \
  X(T_RESULT_INACTIVE, sc700_54, "PERSONEL PASİF") \
  X(T_RESULT_RANDOM, sc700_40, "BU KART KULLANILAMAZ") \
  X(T_RESULT_QUEUE_FULL, sc700_54, "KAYIT YERİ DOLU") \
  X(T_RESULT_QUEUE_ERROR, sc700_54, "KAYIT HATASI") \
  X(T_RESULT_UNPAIRED, sc700_54, "EŞLEŞME YOK") \
  X(T_RESULT_NO_TIME, sc700_40, "SAAT BEKLENİYOR") \
  X(T_RESULT_NO_ROSTER, sc700_40, "LİSTE BEKLENİYOR") \
  X(T_RESULT_BIRTHDAY, sc700_54, "İYİ Kİ DOĞDUN") \
  /* result lines */ \
  X(T_RESULT_IN_SUB_FMT, b500_21, "Saat %s, iyi çalışmalar") \
  X(T_RESULT_OUT_SUB_FMT, b500_21, "Saat %s, iyi akşamlar") \
  X(T_RESULT_BIRTHDAY_SUB_FMT, b500_21, "Giriş %s") \
  X(T_RESULT_UNKNOWN_HEAD, b600_24, "Bu kart kimseye tanımlı değil") \
  X(T_RESULT_UNKNOWN_NOTE, b500_18, "Giriş kaydedilmedi. Kartınızı yöneticinize panelden tanımlatın.") \
  X(T_RESULT_INACTIVE_NOTE, b500_18, "Kaydınız pasif durumda. Giriş kaydedilmedi, yöneticinize başvurun.") \
  X(T_RESULT_RANDOM_HEAD, b600_24, "Telefon ve banka kartı kullanılamaz") \
  X(T_RESULT_RANDOM_NOTE, b500_18, "Bu kart her okutmada farklı kimlik veriyor. Size verilen personel kartını okutun.") \
  X(T_RESULT_QUEUE_HEAD, b600_24, "Okutmanız kaydedilemedi") \
  X(T_RESULT_QUEUE_FULL_NOTE, b500_18, "Cihaz uzun süredir internete bağlanamıyor ve yeri doldu. Yöneticiye haber verin.") \
  X(T_RESULT_QUEUE_ERROR_NOTE, b500_18, "Kartı yeniden okutun. Sorun sürerse yöneticiye haber verin.") \
  X(T_RESULT_UNPAIRED_HEAD, b600_24, "Cihaz panele bağlı değil") \
  X(T_RESULT_UNPAIRED_NOTE, b500_18, "Okutma kaydedilmedi. Yönetici cihazı panelden eşleştirmeli.") \
  X(T_RESULT_NO_TIME_HEAD, b600_24, "Saat bekleniyor") \
  X(T_RESULT_NO_TIME_NOTE, b500_18, "Saat öğrenilince kartınızı yeniden okutun.") \
  X(T_RESULT_NO_TIME_WIFI_HEAD, b600_24, "WiFi bağlantısı yok") \
  X(T_RESULT_NO_TIME_WIFI_NOTE, b500_18, "Saat bekleniyor. Bağlantı gelince kartınızı yeniden okutun.") \
  X(T_RESULT_NO_ROSTER_HEAD, b600_24, "Personel listesi bekleniyor") \
  X(T_RESULT_NO_ROSTER_NOTE, b500_18, "Liste sunucudan inince kartınızı yeniden okutun.") \
  /* identify */ \
  X(T_IDENTIFY, sc700_54, "BEN BURADAYIM") \
  X(T_IDENTIFY_SUB, b400_15, "Panelden bu cihaz arandı. Ekrana dokununca kapanır.") \
  /* info screens: maintenance, update required */ \
  X(T_MAINT_TITLE, sc700_46, "Bakım yapılıyor") \
  X(T_MAINT_SUB, b600_20, "Cihazı kapatmayın") \
  X(T_MAINT_PERCENT, sc700_64, "%") \
  X(T_MAINT_NOTE, b400_16, "Kayıt alanı hazırlanıyor. Bitince cihaz kendiliğinden açılır.") \
  X(T_MAINT_LEFT_FMT, b600_16, "Kalan yaklaşık %d sn") \
  X(T_MAINT_NO_CARD, b400_16, "Bu sırada kart okunmaz") \
  X(T_UPDATE_TITLE, sc700_46, "Güncelleme gerekli") \
  X(T_UPDATE_VERSION_FMT, b600_20, "Bu sürüm (%s) artık desteklenmiyor") \
  X(T_UPDATE_NOTE, b400_16, "Cihazı bilgisayara USB ile takıp panelden güncelleyin.") \
  X(T_UPDATE_CARDS_OK, b600_15, "Kartla giriş çalışıyor, okutmalar cihazda saklanıyor") \
  /* kept so the large fonts keep these letters */ \
  X(T_DESIGN_NAME_SAMPLE, sc700_40, "Dağcı Doğal")

#define UI_TEXTS(X) UI_TEXTS_CORE(X) UI_TEXTS_SETUP(X) UI_TEXTS_QR(X) UI_TEXTS_ADMIN(X)

#define UI_TEXT_DECL(n, f, s) inline constexpr char n[] = s;
UI_TEXTS(UI_TEXT_DECL)
#undef UI_TEXT_DECL
