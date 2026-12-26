// The bottom screen before two consoles are linked: nearby or over the internet, the two codes with a keyboard, and
// the search. The game itself knows nothing of it; it only waits for link_search.
#ifndef GUARD_UI_LINK_SCREEN_H
#define GUARD_UI_LINK_SCREEN_H

#include <stdbool.h>
#include <stdint.h>

#include "touch.h"

bool link_screen_open(void);
bool link_screen_full(void); // covers the whole screen
// The console's buttons and the stylus, once per frame; tapped = the pen went down this frame.
// Returns the GBA keys for the game.
uint16_t link_screen_input(const struct TouchState *touch, bool tapped, uint16_t buttons);

// What ui.c draws. Items: LINK_STAGE_WAY 0 nearby, 1 internet, 2 cancel. LINK_STAGE_CODES 0-31 the letters, then back,
// delete, connect. LINK_STAGE_LOOKING 0 cancel.
enum { LINK_KEYS = 32, LINK_BACK = LINK_KEYS, LINK_DELETE, LINK_CONNECT, LINK_CODE_ITEMS };
int link_screen_items(void);
struct Rect link_screen_rect(int item);
int link_screen_cursor(void);
int link_screen_pressed(void); // the item under the pen, or -1
bool link_screen_enabled(int item);
const char *link_screen_typed(void);
const char *link_screen_message(void);

#endif
