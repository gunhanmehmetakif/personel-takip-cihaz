/*******************************************************************************
 * ui_showcase.h - dev-only "vitrin": icons, headings and a scroll benchmark on
 * the real panel, plus the missing-glyph check of the fixed texts. Loop task
 * only. In release builds every function is an empty stub (nothing links in).
 ******************************************************************************/
#pragma once

void showcase_open(int page); // page 1..3
void showcase_close();
void showcase_tick();         // call from ui_tick; scrolls and prints stats on page 3
void ui_text_check();         // logs every glyph of UI_TEXTS that its font lacks
