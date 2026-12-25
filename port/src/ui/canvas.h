// Drawing on a BGR555 picture.
#ifndef GUARD_UI_CANVAS_H
#define GUARD_UI_CANVAS_H

#include <stdint.h>

#include "art.h"

#define UI_W 320
#define UI_H 240
#define RGB(r, g, b) ((r) | (g) << 5 | (b) << 10) // 0-31 each

enum { INK_DARK = RGB(9, 3, 1), INK_LIGHT = RGB(31, 31, 30), INK_YELLOW = RGB(31, 29, 9), INK_DIM = RGB(17, 22, 17) };
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

extern uint16_t gUi[UI_W * UI_H]; // the bottom screen

void ui_fill(int x, int y, int w, int h, int color);
void ui_shade(int x, int y, int w, int h, int color, int alpha); // alpha 0-16
void ui_pattern(const struct Sheet *s, int ox, int oy);
void ui_sheet(const struct Sheet *s, int sx, int sy, int w, int h, int x, int y);
// Stretches a framed box: the corners keep their size, one row / column in the middle is repeated.
void ui_box(const struct Sheet *s, int sx, int sy, int sw, int sh, int edge_x, int edge_y, int x, int y, int w, int h);
void ui_window(int x, int y, int w, int h);     // the message window
void ui_plate(int green, int x, int y, int w, int h); // the name plates of the Medabots screen

int ui_text_width(const uint8_t *text);
// Text in the game's characters, ended by 0xFE. shadow < 0 for none. Returns the x after it.
int ui_text(const uint8_t *text, int x, int y, int color, int shadow);
void ui_text_in(const uint8_t *text, int x, int y, int w, int align, int color, int shadow);
const uint8_t *ui_encode(const char *ascii); // valid until the next few calls
void ui_label(const char *ascii, int x, int y, int w, int align, int color, int shadow);

#endif
