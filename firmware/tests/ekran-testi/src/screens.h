// Test screens (T2 / T9) and the table of every generated font (T3).
#pragma once
#include <lvgl.h>

#define SCREEN_COUNT 15
// Screens from this index on (T4-T8) do not advance on tap; they have their own "Sonraki" button.
#define FIRST_TEST_SCREEN 9

struct ScreenInfo
{
  const char *id;    // serial log name (ASCII)
  const char *title; // on-screen tag
};
extern const ScreenInfo SCREENS[SCREEN_COUNT];

// Renk ayari screen: gamma mix (0-100) waiting to be written to the panel, or -1.
// The main loop passes it to gamma_apply() (register writes must not run inside lv_timer_handler()).
int screen_take_gamma();
// Implemented in main.cpp: the "Sonraki" button asks for the next screen.
void screen_request_next();

// Builds screen idx (0-based) as a new, unloaded lv_obj screen.
lv_obj_t *screen_build(int idx);

struct FontEntry
{
  const char *name;
  const lv_font_t *font;
  bool text; // false for the Lucide icon fonts
};
extern const FontEntry ALL_FONTS[];
extern const int ALL_FONTS_COUNT;
