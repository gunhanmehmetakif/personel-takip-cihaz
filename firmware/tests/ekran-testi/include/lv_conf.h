// LVGL 9.5 configuration for the screen test: same as the device (480x272 RGB565, own Barlow fonts),
// plus SVG / ThorVG when EKRAN_SVG is defined (env "tam").
// Everything not listed here takes the default from lv_conf_internal.h.
#if 1
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

// malloc() goes through ESP-IDF's heap: small blocks in internal RAM, big ones in PSRAM.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN

#define LV_DEF_REFR_PERIOD 16
#define LV_INDEV_DEF_READ_PERIOD 15
#define LV_DPI_DEF 130

// LVGL runs in the Arduino loop task only; no OS port, no locking.
#define LV_USE_OS LV_OS_NONE

#define LV_USE_LOG 0
#define LV_USE_SYSMON 0
#define LV_USE_PERF_MONITOR 0
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1
#define LV_ASSERT_HANDLER_INCLUDE <stdlib.h>
#define LV_ASSERT_HANDLER abort();

// Fonts: generated Barlow files (src/fonts); the default must exist, so it is ours.
#define LV_FONT_DEFAULT &lv_font_b500_16
#define LV_FONT_CUSTOM_DECLARE extern const lv_font_t lv_font_b500_16;
#define LV_USE_FONT_COMPRESSED 0
#define LV_FONT_MONTSERRAT_14 0

// QR code widget for T6 / T7: default 0 (lv_conf_internal.h:3213-3218); needs LV_USE_CANVAS (default 1, :2363-2375)
// and LV_DRAW_SW_SUPPORT_I1 (default 1, :535-543). KEYBOARD (:2435-2445), TEXTAREA (:2676-2686), LIST (:2514-2524)
// and ARC (:2228-2238) are already on by default.
#define LV_USE_QRCODE 1
// A8 images (icon path B): software renderer support (default 1 in lv_conf_internal.h:524-532, kept explicit).
#define LV_DRAW_SW_SUPPORT_A8 1

#ifdef EKRAN_SVG
// SVG (icon path C) needs the chain LV_USE_SVG -> LV_USE_VECTOR_GRAPHIC -> LV_USE_MATRIX -> LV_USE_FLOAT
// (lv_conf_template.h:636-640, 1050-1076) and the ThorVG copy that ships in src/libs/thorvg.
#define LV_USE_FLOAT 1
#define LV_USE_MATRIX 1
#define LV_USE_VECTOR_GRAPHIC 1
#define LV_USE_THORVG_INTERNAL 1
#define LV_USE_SVG 1
#else
#define LV_USE_FLOAT 0
#endif

#endif /*LV_CONF_H*/
#endif
