// LVGL 9.5 configuration: 480x272 RGB565, own Barlow fonts (Montserrat disabled).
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

#define LV_USE_FLOAT 0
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

// QR widget for the idle screen QR (qr.cpp)
#define LV_USE_QRCODE 1

#endif /*LV_CONF_H*/
#endif
