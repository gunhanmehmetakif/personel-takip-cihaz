/*******************************************************************************
 * board.h - the panel itself: NV3041A over QSPI (Canvas framebuffer in PSRAM),
 * GT911 touch, and the LVGL 9 plumbing between them.
 *
 * board_begin() returns with LVGL initialised and a display + input device
 * registered, so the UI can be built straight after. Everything here and all
 * LVGL calls belong to one task (the Arduino loop task, core 1).
 ******************************************************************************/
#pragma once
#include <stdint.h>

bool board_begin();

// Runs LVGL's timers and pushes the canvas to the panel when something was drawn.
// Returns the ms LVGL suggests waiting before the next call.
uint32_t board_poll();

struct BoardStats
{
  uint32_t refreshes; // completed screen refreshes since the last call
  uint32_t renderMs;  // total time spent rendering + copying them
  uint32_t flushMs;   // total time spent pushing the canvas to the panel
};
BoardStats board_take_stats();

// Backlight, 0-100 (floored at 10 so a bad setting cannot leave the screen dark).
void board_set_brightness(uint8_t percent);

// Writes one NV3041A register (unlock, write, lock). Main loop only, never inside board_poll().
void board_write_reg(uint8_t cmd, uint8_t val);

// Writes the 33 NV3041A gamma registers as a K/U mix, 0 = K, 100 = U. Main loop only, like board_write_reg().
void gamma_apply(uint8_t pct);
