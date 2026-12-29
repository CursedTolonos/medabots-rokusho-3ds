// Drawing on the bottom screen's layer: a BGR555 picture that keeps what does not change. Behind it lies a pattern, or
// the game's own picture. Each picture is described twice: first the steps are only noted and compared with those of
// the last picture, then the areas that differ are drawn.
#ifndef GUARD_UI_CANVAS_H
#define GUARD_UI_CANVAS_H

#include <stdbool.h>
#include <stdint.h>

#include "art.h"
#include "port.h"

#define UI_W PORT_BOTTOM_W
#define UI_H PORT_BOTTOM_H
#define RGB(r, g, b) ((r) | (g) << 5 | (b) << 10) // 0-31 each

enum { INK_DARK = RGB(9, 3, 1), INK_LIGHT = RGB(31, 31, 30), INK_YELLOW = RGB(31, 29, 9), INK_DIM = RGB(17, 22, 17) };
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

extern uint16_t gUi[UI_W * UI_H]; // the layer; ART_CLEAR where one can see through
extern struct PortBottom gUiBottom; // how it is shown

// Runs `draw` as often as needed. all = nothing on the layer is right any more.
void ui_update(void (*draw)(void), bool all);
bool ui_changed(void);    // whether that has made a difference: to the layer, or to what lies behind it
void ui_everywhere(void); // for tests: until the next ui_update, steps are drawn at once

// ---- For use in `draw` ---------------------------------------------------------------------------------------------

// A step of one's own: tells whether to draw it, with ui_dot. The key says what it looks like.
bool ui_step(int x, int y, int w, int h, uint32_t key);
void ui_dot(int x, int y, int color);
uint32_t ui_key(uint32_t key, uint32_t value); // adds a value to a key

void ui_pattern(const struct Sheet *s, int ox, int oy); // what is behind the layer
void ui_fill(int x, int y, int w, int h, int color);
void ui_shade(int x, int y, int w, int h, int color, int alpha); // alpha 0-16
void ui_sheet(const struct Sheet *s, int sx, int sy, int w, int h, int x, int y);
void ui_sheet_double(const struct Sheet *s, int sx, int sy, int w, int h, int x, int y); // twice the size
// The part of a picture from (left, top) on, black outside of it. version: another number when the picture changes.
void ui_picture(const uint16_t *px, int stride, int pw, int ph, int left, int top, int x, int y, int w, int h, int version);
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
// Which version of the port this is and where it comes from: one line at the top, or with a notice at the bottom.
void ui_about(bool notice);

// ---- Without a graphics chip -----------------------------------------------------------------------------------------

// The finished bottom screen from gUiBottom. picture: lines of the game's picture that lie behind the layer are there
// already (ui_enlarge).
void ui_compose(uint16_t *out, bool picture);

#endif
