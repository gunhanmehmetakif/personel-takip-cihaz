/*******************************************************************************
 * ui_screens.h - tiny screen manager: full-screen panels are built when opened
 * and deleted when closed. Loop task only. The enum order is the z order (a
 * larger id is drawn above a smaller one).
 ******************************************************************************/
#pragma once
#include <lvgl.h>
#include <stdint.h>

enum ScreenId : uint8_t
{
  SCR_SETUP,    // first-run setup flow (WiFi, password, pairing code, server address)
  SCR_INFO,     // full-screen notices: maintenance, update required (cards still work above it)
  SCR_ENROLL,
  SCR_RESULT,
  SCR_ADMIN,    // PIN entry and admin menu pages
  SCR_CONFIRM,  // confirmation dialog above the admin menu
  SCR_SHOWCASE, // dev only
  SCR_IDENTIFY,
  SCR_COUNT
};

struct ScreenDef
{
  void (*build)(lv_obj_t *root); // fills the root and stores the module's own object pointers
  void (*destroyed)();           // clears those pointers (the root is already gone from the user's view)
};

void screens_register(ScreenId id, const ScreenDef &def);

// Returns the existing root when already open; otherwise builds it (480x272, no border, no scroll, clickable).
lv_obj_t *screens_open(ScreenId id);

// Safe to call from an LVGL event callback; the object is deleted asynchronously, pointers are reset at once.
void screens_close(ScreenId id);
bool screens_is_open(ScreenId id);
lv_obj_t *screens_root(ScreenId id); // nullptr when closed
