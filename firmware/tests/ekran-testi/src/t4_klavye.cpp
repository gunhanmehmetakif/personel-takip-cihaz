// T4a: WiFi password screen (design WifiSifre.dc.html): password textarea, show/hide button and a
// Turkish keyboard (lv_keyboard with user maps). Measures press -> frame on the panel per key.
#include "tests.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t *s_kb, *s_ta, *s_info, *s_eyeLbl;
static char s_key[24];    // ASCII name of the last key, for the serial line
static char s_text[48];   // on-screen line

// Vertical budget on the 272 px panel (the top-layer "10/15" tag occupies y 0..18 at the left):
//    0..18   tag "10/15 ..." (top layer)
//   18..34   header label (12 px font, 16 px line)
//   34..64   password box, 30 px (eye button same row; "Sonraki" 44 px at y 8..52 on the right)
//   64..66   gap 2
//   66..83   "son tuş" info line (13 px font, ~17 px line)
//   84..268  keyboard: 4 rows x 43 px + 3 gaps x 4 px = 184 px, 4 px margin to the bottom edge
//   268..272 margin; keyboard y2 = 267
static constexpr int KB_ROW = 43;
static constexpr int KB_GAP = 4;
static constexpr int KB_MARGIN = 4;
static constexpr int KB_H = 4 * KB_ROW + 3 * KB_GAP; // 184

// Control flags: KEY = letter key, FUNC = function key (checked style), GAP = hidden spacer. Low bits: relative width.
static constexpr lv_buttonmatrix_ctrl_t KEY(int w)
{
  return (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_NO_REPEAT | w);
}
static constexpr lv_buttonmatrix_ctrl_t FUNC(int w)
{
  return (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_NO_REPEAT | w);
}
static constexpr lv_buttonmatrix_ctrl_t GAP(int w)
{
  return (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_HIDDEN | LV_BUTTONMATRIX_CTRL_NO_REPEAT | w);
}

// Every row sums to 48 width units (12 letter keys of 4).
static const char *const MAP_LOWER[] = {
    "q", "w", "e", "r", "t", "y", "u", "ı", "o", "p", "ğ", "ü", "\n",
    " ", "a", "s", "d", "f", "g", "h", "j", "k", "l", "ş", "i", " ", "\n",
    "Shift", "z", "x", "c", "v", "b", "n", "m", "ö", "ç", "Sil", "\n",
    "123", ".", "boşluk", "_", "Bağlan", ""};
static const char *const MAP_UPPER[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Ğ", "Ü", "\n",
    " ", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ş", "İ", " ", "\n",
    "SHIFT", "Z", "X", "C", "V", "B", "N", "M", "Ö", "Ç", "Sil", "\n",
    "123", ".", "boşluk", "_", "Bağlan", ""};
static const char *const MAP_NUM[] = {
    " ", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", " ", "\n",
    " ", "!", "@", "#", "$", "%", "&", "*", "(", ")", "-", " ", "\n",
    " ", "+", "=", "?", "/", ":", ";", ",", "'", "\"", "Sil", "\n",
    "abc", ".", "boşluk", "_", "Bağlan", ""};

static const lv_buttonmatrix_ctrl_t CTRL_LETTERS[] = {
    KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4),
    GAP(2), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(2),
    FUNC(6), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(6),
    FUNC(3), KEY(2), KEY(10), KEY(2), KEY(5)};
static const lv_buttonmatrix_ctrl_t CTRL_NUM[] = {
    GAP(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(4),
    GAP(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), GAP(4),
    GAP(6), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), KEY(4), FUNC(6),
    FUNC(3), KEY(2), KEY(10), KEY(2), KEY(5)};

static void on_latency(uint32_t latencyUs, uint32_t, void *)
{
  // Never log or show the key itself: the field may hold a real password.
  Serial.printf("tus: %.1f ms\n", latencyUs / 1000.0f);
  if (s_info)
  {
    snprintf(s_text, sizeof(s_text), "son tuş: %.1f ms", latencyUs / 1000.0f);
    lv_label_set_text(s_info, s_text);
  }
}

static uint32_t utf8_length(const char *s)
{
  uint32_t n = 0;
  for (; *s; s++)
    if (((uint8_t)*s & 0xC0) != 0x80) n++;
  return n;
}

static void on_key(lv_event_t *)
{
  if (!s_kb) return;
  uint32_t id = lv_buttonmatrix_get_selected_button(s_kb);
  if (id == LV_BUTTONMATRIX_BUTTON_NONE) return;
  const char *txt = lv_buttonmatrix_get_button_text(s_kb, id);
  if (!txt) return;

  tests_arm(on_latency, NULL);
  char tmp[24];
  snprintf(s_key, sizeof(s_key), "%s", tests_ascii_key(txt, tmp, sizeof(tmp)));

  lv_keyboard_mode_t mode = lv_keyboard_get_mode(s_kb);
  if (!strcmp(txt, "Shift")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_2);
  else if (!strcmp(txt, "SHIFT")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1);
  else if (!strcmp(txt, "123")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_3);
  else if (!strcmp(txt, "abc")) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1);
  else if (!strcmp(txt, "Sil")) lv_textarea_delete_char(s_ta);
  else if (!strcmp(txt, "Bağlan"))
  {
    // Only the length is reported; the text itself is never printed or shown.
    uint32_t len = utf8_length(lv_textarea_get_text(s_ta));
    Serial.printf("baglan: uzunluk %u\n", (unsigned)len);
  }
  else
  {
    lv_textarea_add_text(s_ta, !strcmp(txt, "boşluk") ? " " : txt);
    if (mode == LV_KEYBOARD_MODE_USER_2) lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1); // one-shot shift
  }
}

// Bağlan: green fill / dark text, boşluk: grey text (the button matrix has no per-button style).
static void on_draw_task(lv_event_t *e)
{
  if (!s_kb) return;
  lv_draw_task_t *t = lv_event_get_draw_task(e);
  lv_draw_dsc_base_t *base = (lv_draw_dsc_base_t *)lv_draw_task_get_draw_dsc(t);
  if (base->part != LV_PART_ITEMS) return;
  const char *txt = lv_buttonmatrix_get_button_text(s_kb, base->id1);
  if (!txt) return;
  bool connect = !strcmp(txt, "Bağlan");
  bool space = !strcmp(txt, "boşluk");
  if (!connect && !space) return;
  lv_draw_task_type_t type = lv_draw_task_get_type(t);
  if (type == LV_DRAW_TASK_TYPE_FILL && connect)
  {
    bool pressed = lv_obj_has_state(s_kb, LV_STATE_PRESSED) && lv_buttonmatrix_get_selected_button(s_kb) == base->id1;
    lv_draw_task_get_fill_dsc(t)->color = TC(pressed ? 0x7FD19C : 0x4CC37E);
  }
  else if (type == LV_DRAW_TASK_TYPE_LABEL)
  {
    lv_draw_task_get_label_dsc(t)->color = TC(connect ? 0x0C1B15 : 0xA9B8AE);
  }
}

static void on_eye(lv_event_t *)
{
  bool hidden = lv_textarea_get_password_mode(s_ta);
  lv_textarea_set_password_mode(s_ta, !hidden);
  lv_label_set_text(s_eyeLbl, hidden ? "Gizle" : "Göster");
}

static void on_delete(lv_event_t *)
{
  tests_disarm();
  s_kb = s_ta = s_info = s_eyeLbl = NULL;
}

lv_obj_t *build_t4_klavye()
{
  lv_obj_t *scr = th_screen(0x11241C);
  th_on_delete(scr, on_delete);

  lv_obj_t *hdr = th_label(scr, &lv_font_b500_12, 0xA9B8AE, "Kurulum, adım 2 / 3: DagciDogal_Magaza şifresi", 370);
  lv_obj_set_pos(hdr, 8, 18);

  s_ta = lv_textarea_create(scr);
  lv_obj_set_size(s_ta, 296, 30);
  lv_obj_set_pos(s_ta, 8, 34);
  lv_textarea_set_one_line(s_ta, true);
  lv_textarea_set_max_length(s_ta, 63);
  lv_textarea_set_password_mode(s_ta, true);
  lv_textarea_set_password_show_time(s_ta, 0);
  lv_font_glyph_dsc_t gd;
  lv_textarea_set_password_bullet(s_ta, lv_font_get_glyph_dsc(&lv_font_b400_17, &gd, 0x2022, 0) ? "•" : "*");
  lv_obj_set_style_bg_color(s_ta, TC(0x0C1B15), 0);
  lv_obj_set_style_bg_opa(s_ta, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(s_ta, 6, 0);
  lv_obj_set_style_border_width(s_ta, 2, 0);
  lv_obj_set_style_border_color(s_ta, TC(0x7FD19C), 0);
  lv_obj_set_style_outline_width(s_ta, 0, 0);
  lv_obj_set_style_pad_hor(s_ta, 10, 0);
  lv_obj_set_style_pad_ver(s_ta, 3, 0);
  lv_obj_set_style_text_font(s_ta, &lv_font_b400_17, 0);
  lv_obj_set_style_text_color(s_ta, TC(0xF1EEE4), 0);
  lv_obj_set_style_text_letter_space(s_ta, 2, 0);
  lv_obj_remove_flag(s_ta, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t *eye = th_button(scr, 308, 34, 60, 30, "Göster", &lv_font_b600_13, on_eye, NULL, 0x1F3A2E);
  s_eyeLbl = lv_obj_get_child(eye, 0);
  lv_obj_set_style_text_color(s_eyeLbl, TC(0xA9B8AE), 0);

  th_next_button(scr);

  s_kb = lv_keyboard_create(scr);
  lv_obj_remove_event_cb(s_kb, lv_keyboard_def_event_cb);
  lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_USER_1, MAP_LOWER, CTRL_LETTERS);
  lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_USER_2, MAP_UPPER, CTRL_LETTERS);
  lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_USER_3, MAP_NUM, CTRL_NUM);
  lv_keyboard_set_popovers(s_kb, false);
  lv_keyboard_set_textarea(s_kb, s_ta);
  lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_USER_1);
  // lv_keyboard_create() aligns the keyboard to BOTTOM_MID; a later lv_obj_set_pos() only adds an offset
  // from the bottom edge (that pushed it off the 272 px panel). So align explicitly instead.
  lv_obj_set_size(s_kb, 464, KB_H);
  lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, -KB_MARGIN);
  lv_obj_set_style_bg_opa(s_kb, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(s_kb, 0, 0);
  lv_obj_set_style_pad_all(s_kb, 0, 0);
  lv_obj_set_style_pad_row(s_kb, KB_GAP, 0);
  lv_obj_set_style_pad_column(s_kb, KB_GAP, 0);
  lv_obj_set_style_bg_color(s_kb, TC(0x1F3A2E), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(s_kb, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_radius(s_kb, 6, LV_PART_ITEMS);
  lv_obj_set_style_border_width(s_kb, 0, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(s_kb, 0, LV_PART_ITEMS);
  lv_obj_set_style_text_font(s_kb, &lv_font_b500_18, LV_PART_ITEMS);
  lv_obj_set_style_text_color(s_kb, TC(0xF1EEE4), LV_PART_ITEMS);
  lv_obj_set_style_bg_color(s_kb, TC(0x2A4A3C), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(s_kb, TC(0xF1EEE4), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(s_kb, TC(0x3E6B55), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_add_flag(s_kb, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
  lv_obj_add_event_cb(s_kb, on_key, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(s_kb, on_draw_task, LV_EVENT_DRAW_TASK_ADDED, NULL);

  s_info = th_label(scr, &lv_font_b500_13, 0xA9B8AE, "son tuş: -", 464);
  lv_obj_set_pos(s_info, 8, 66);

  lv_obj_update_layout(scr);
  int y2 = (int)lv_obj_get_y2(s_kb);
  if (y2 > 271) Serial.printf("klavye: TASTI y2=%d\n", y2);
  else Serial.printf("klavye: y=%d h=%d satir=%dpx\n", (int)lv_obj_get_y(s_kb), (int)lv_obj_get_height(s_kb), KB_ROW);
  return scr;
}
