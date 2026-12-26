// The bottom screen, drawn into gUi.
#ifndef GUARD_UI_H
#define GUARD_UI_H

#include <stdint.h>

#include "screen.h"

#define UI_MENU_H 213
// Brings the bottom screen's layer up to date (canvas.h). all = it has to be drawn anew.
void ui_draw(enum Layout layout, bool all);
// Without a graphics chip: the game's 240x160 picture for LAYOUT_MENU, lines [from, to) of its enlarged version.
void ui_enlarge(const uint16_t *picture, int stride, uint16_t *out, int from, int to);

#endif
