// The bottom screen, drawn into gUi.
#ifndef GUARD_UI_H
#define GUARD_UI_H

#include <stdint.h>

#include "screen.h"

#define UI_MENU_H 213
// The game's 240x160 picture for LAYOUT_MENU: lines [from, to) of its enlarged version. Goes before ui_draw.
void ui_enlarge(const uint16_t *picture, int stride, int from, int to);
void ui_draw(enum Layout layout);

#endif
