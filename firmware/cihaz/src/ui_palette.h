#pragma once
#include <stdint.h>

// Design colors (0xRRGGBB). Single source for ui.cpp.
namespace pal {

// Base
inline constexpr uint32_t GROUND = 0x11241C;           // screen background (most screens)
inline constexpr uint32_t SURFACE = 0x172E24;          // status bar, notice box, cards (Main)
inline constexpr uint32_t TEXT = 0xF1EEE4;             // primary text (all screens)
inline constexpr uint32_t TEXT_SECONDARY = 0xC9D4CC;   // date line (Main), secondary text (EslestirmeKodu, PinGiris)
inline constexpr uint32_t TEXT_MUTED = 0xA9B8AE;       // muted text and icons (Main, Bakim, WifiSecimi)
inline constexpr uint32_t TEXT_FAINT = 0x8FA197;       // faint hint text (Acilis, EslestirmeKodu)
inline constexpr uint32_t ICON_LIGHT = 0xD8E2DA;       // light icon stroke / text (Main, KartTanimlama, KartCakisma)
inline constexpr uint32_t ON_COLOR = 0xFFFFFF;         // text and icons on colored screens (result screens)
inline constexpr uint32_t ON_ACCENT = 0x0C1B15;        // text on accent / primary button (CihaziBul, keyboards)
inline constexpr uint32_t ACCENT = 0x7FD19C;           // accent: names, icons, progress ring (Main, CihaziBul)
inline constexpr uint32_t PRIMARY_BUTTON_BG = 0x4CC37E; // primary button (EslestirmeKodu, PinGiris, WifiSifre)
inline constexpr uint32_t BUTTON_BG = 0x1F3A2E;        // secondary button / key (keyboards, Bakim, YonetimMenusu)
inline constexpr uint32_t KEY_BG = 0x2A4A3C;           // delete key (EslestirmeKodu, PinGiris, SunucuAdresi, WifiSifre)
inline constexpr uint32_t OUTLINE = 0x4C6B5D;          // outline button / input border (EslestirmeKodu, WifiSecimi)
inline constexpr uint32_t DIVIDER = 0x2E4A3E;          // card border, ring track (Main, WifiSecimi, OnayPenceresi)
inline constexpr uint32_t SPINNER_TRACK = 0x2E5444;    // spinner track (Acilis)
inline constexpr uint32_t DANGER_OUTLINE = 0xD2675C;   // destructive button outline (EslestirmeKodu, PinGiris, YonetimMenusu)
inline constexpr uint32_t ENROLL_ICON_OUTER_BG = 0x1A3328; // outer icon disc (KartTanimlama)
inline constexpr uint32_t ENROLL_ICON_INNER_BG = 0x23443A; // inner icon disc (KartTanimlama)

// Entry (Giris)
inline constexpr uint32_t IN_BG = 0x1E7A47;            // entry screen background (Giris, KartAtandi)
inline constexpr uint32_t IN_ICON_BG = 0x2B8F57;       // check icon disc (Giris, Acilis, OnayPenceresi)
inline constexpr uint32_t IN_BAR = 0x3E9466;           // bottom progress bar (Giris)
inline constexpr uint32_t IN_SUB_TEXT = 0xDCEFE3;      // greeting line (Giris)

// Exit (Cikis)
inline constexpr uint32_t OUT_BG = 0xE3A33B;           // exit screen background, warn notice, weak signal (Cikis, Main)
inline constexpr uint32_t OUT_TEXT = 0x24180A;         // text and icon on exit background (Cikis)
inline constexpr uint32_t OUT_ICON_BG = 0xEDB862;      // icon disc (Cikis)
inline constexpr uint32_t OUT_BAR = 0xC98A26;          // bottom progress bar (Cikis)
inline constexpr uint32_t OUT_SUB_TEXT = 0x4A3415;     // greeting line (Cikis)

// Errors (TanimsizKart, PersonelPasif, KartKullanilamaz)
inline constexpr uint32_t ERROR_BG = 0xA8332A;         // error screen background, server-down dot (TanimsizKart)
inline constexpr uint32_t ERROR_ICON_BG = 0xBC4A40;    // icon disc (TanimsizKart, PersonelPasif)
inline constexpr uint32_t ERROR_BAR = 0xBF5A50;        // bottom progress bar (TanimsizKart)
inline constexpr uint32_t ERROR_SUB_TEXT = 0xF6D6D2;   // sub text (TanimsizKart, PersonelPasif)
inline constexpr uint32_t ERROR_TEXT = 0xF0A096;       // inline error text and icon (Main, WifiBaglanamadi, PinGiris)

// Device warnings (EslesmeYok, KayitHatasi, KayitYeriDolu)
inline constexpr uint32_t DEVICE_WARN_BG = 0x6B4A1F;       // screen background
inline constexpr uint32_t DEVICE_WARN_ICON_BG = 0x82602F;  // icon disc
inline constexpr uint32_t DEVICE_WARN_BAR = 0x8A6532;      // bottom progress bar
inline constexpr uint32_t DEVICE_WARN_SUB_TEXT = 0xF3DFC0; // sub text
inline constexpr uint32_t UPDATE_ICON_BG = 0x3A2E14;       // icon disc (GuncellemeGerekli)

// Saved (Kaydedildi)
inline constexpr uint32_t SAVED_BG = 0x2D4657;         // screen background
inline constexpr uint32_t SAVED_ICON_BG = 0x3B5A6E;    // icon disc
inline constexpr uint32_t SAVED_BAR = 0x436479;        // bottom progress bar
inline constexpr uint32_t SAVED_SUB_TEXT = 0xD3E1EA;   // sub text

// Birthday celebration (entry result of a staff member on their birthday)
inline constexpr uint32_t BDAY_BG = 0xA33A8F;          // screen background (white text contrast ~5.9)
inline constexpr uint32_t BDAY_ICON_BG = 0xBD55A8;     // cake icon disc
inline constexpr uint32_t BDAY_BAR = 0xC66BB4;         // bottom progress bar
inline constexpr uint32_t BDAY_SUB_TEXT = 0xF8E1F2;    // entry time line
inline constexpr uint32_t BDAY_FLAME = 0xFFC93C;        // candle flames on the cake
inline constexpr uint32_t BDAY_NAME_ACCENT = 0xFFE066;  // name pulse colour (phase 2)
inline constexpr uint32_t BDAY_CONFETTI[] = {0xFFD23F, 0x5EE0A0, 0x58C4FF, 0xFF8A3D, 0xFF8FC0, 0xFFFFFF};

// Present in the current device but not in the design
inline constexpr uint32_t LEGACY_SAVED = 0x41596B;     // saved result background; moves to design color in Step 2
inline constexpr uint32_t LEGACY_BAR_OFF = 0x2E4A3B;   // inactive signal bar; moves to design color in Step 2

} // namespace pal
