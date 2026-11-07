#include "ui_screens.h"
#include <Arduino.h>

#define SCREEN_W 480
#define SCREEN_H 272

static ScreenDef s_defs[SCR_COUNT];
static lv_obj_t *s_roots[SCR_COUNT];

#ifdef DEV_ALLOW_PLAINTEXT_LAN
static const char *const s_names[] = {"SETUP", "INFO", "ENROLL", "RESULT", "ADMIN", "CONFIRM", "SHOWCASE", "IDENTIFY"};
static_assert(sizeof(s_names) / sizeof(s_names[0]) == SCR_COUNT, "screen names out of sync with ScreenId");
#endif

void screens_register(ScreenId id, const ScreenDef &def)
{
  if (id < SCR_COUNT) s_defs[id] = def;
}

bool screens_is_open(ScreenId id) { return id < SCR_COUNT && s_roots[id] != nullptr; }

lv_obj_t *screens_root(ScreenId id) { return id < SCR_COUNT ? s_roots[id] : nullptr; }

lv_obj_t *screens_open(ScreenId id)
{
  if (id >= SCR_COUNT) return nullptr;
  if (s_roots[id]) return s_roots[id];
  if (!s_defs[id].build) return nullptr;

#ifdef DEV_ALLOW_PLAINTEXT_LAN
  uint32_t t0 = micros();
#endif
  lv_obj_t *root = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(root);
  lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(root, 0, 0);
  lv_obj_set_size(root, SCREEN_W, SCREEN_H);
  s_roots[id] = root;
  s_defs[id].build(root);

  // Place below the lowest open root with a larger id; the new root was created on top.
  for (int i = id + 1; i < SCR_COUNT; i++)
  {
    if (s_roots[i])
    {
      lv_obj_move_to_index(root, lv_obj_get_index(s_roots[i]));
      break;
    }
  }

#ifdef DEV_ALLOW_PLAINTEXT_LAN
  int openCount = 0;
  for (int i = 0; i < SCR_COUNT; i++)
    if (s_roots[i]) openCount++;
  Serial.printf("[ui] open %s %lu us (open=%d)\n", s_names[id], (unsigned long)(micros() - t0), openCount);
#endif
  return root;
}

void screens_close(ScreenId id)
{
  if (id >= SCR_COUNT || !s_roots[id]) return;
  lv_obj_t *root = s_roots[id];
  s_roots[id] = nullptr;
  lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN); // never drawn again while the async delete is pending
  if (s_defs[id].destroyed) s_defs[id].destroyed();
  lv_obj_delete_async(root);
}
