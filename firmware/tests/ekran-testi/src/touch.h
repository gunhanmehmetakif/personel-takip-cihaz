/*******************************************************************************
 * touch.h - GT911 capacitive touch on Wire (SDA IO8, SCL IO4, INT IO3, RST IO38).
 *
 * The GT911 latches its I2C address from INT while RST is released (INT low ->
 * 0x5D, high -> 0x14), so bring-up drives INT on purpose and then probes both.
 * Call touch_read() from one task only (the LVGL task).
 ******************************************************************************/
#pragma once
#include <stdint.h>

// Resets the controller and finds its address. Safe to call again to recover a wedged panel.
bool touch_bringup();

// Latest finger position. Returns true while a finger is down.
bool touch_read(int16_t &x, int16_t &y);
