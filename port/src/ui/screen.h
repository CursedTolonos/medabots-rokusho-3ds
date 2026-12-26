// Which of the two screens shows what, and the final pictures for them.
#ifndef GUARD_UI_SCREEN_H
#define GUARD_UI_SCREEN_H

#include <stdbool.h>
#include <stdint.h>

#define TOP_W 400
#define TOP_H 240

enum Layout {
    LAYOUT_SCENE,  // the game on top, a plain bottom screen with the keys the scene uses
    LAYOUT_HOME,   // the field on top; map, team and menu buttons below
    LAYOUT_BATTLE, // the arena on top; commands and armor below
    LAYOUT_MENU    // one of the game's menu screens below; the top keeps the picture it had
};

enum Layout screen_layout(void);

// Draws the frame the game has finished. The buffers are RGB565 in the 3DS's order, columns from the bottom up;
// only the ones reported as changed have been written.
void screen_skip(void);    // instead of screen_draw: only what the game expects to happen while a picture is sent
void screen_sprites(int count); // the first `count` sprites the game has built are now the ones that are shown
void screen_refresh(void); // the next screen_draw writes both screens
void screen_draw(uint16_t *top, uint16_t *bottom, bool *top_changed, bool *bottom_changed);
// Instead of screen_draw, a screen of the port's own: 240 x GBA_HEIGHT on top, and what `draw` draws on the bottom screen,
// see ui_update. Returns whether the top screen has been written, which is done if the picture has changed or has to be
// shown again.
#define OWN_STRIDE 272
bool screen_own(const uint16_t *picture, bool changed, void (*draw)(void), uint16_t *top, uint16_t *bottom);

#endif
