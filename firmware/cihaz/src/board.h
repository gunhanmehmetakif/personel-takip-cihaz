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

// Panel path. Default (false): LVGL flushes each region straight to the panel (byte swap + QSPI write,
// no framebuffer). true: legacy PSRAM canvas, whole 480x272 frame pushed after every change. The canvas is
// allocated on the first enable and freed on disable; the screen is redrawn on change. Loop task only.
void board_set_canvas(bool on);
bool board_canvas();

// Reallocates the LVGL draw buffer(s) at run time: one or two of 480 x lines x 2 bytes, internal DMA RAM
// first, PSRAM otherwise. lines 8..272. On failure the old setup is kept and false is returned.
// Call from the loop task only (never from inside an LVGL callback).
bool board_set_draw_buffer(int lines, bool dbl);

struct BoardDrawStats
{
  int lines;           // current buffer height
  bool dbl;            // two buffers
  bool psram;          // at least one buffer lives in PSRAM
  uint32_t frames;     // direct path: LVGL refreshes; canvas path: canvas pushes (gfx->flush); since the last reset
  uint32_t renderUs;   // total LVGL render time (RENDER_START..RENDER_READY, includes flush cb)
  uint32_t flushCbUs;  // total time inside on_flush (canvas copy)
  uint32_t pushUs;     // direct path: panel write inside on_flush; canvas path: total time inside gfx->flush
};
void board_draw_stats(BoardDrawStats &out, bool reset);

// Backlight, 0-100 (floored at 10 so a bad setting cannot leave the screen dark).
void board_set_brightness(uint8_t percent);
