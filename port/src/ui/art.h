// The bottom screen's graphics, composed at start-up from the tiles, tilemaps and palettes in the user's ROM.
#ifndef GUARD_UI_ART_H
#define GUARD_UI_ART_H

#include <stdint.h>

#define ART_CLEAR 0x8000

// A picture made of game tiles: BGR555, ART_CLEAR where transparent.
struct Sheet {
    uint16_t *px;
    int w, h;
};

enum SheetId {
    ART_WATCH_1, // Medawatch menu, front layer (labels, watch)
    ART_WATCH_2,
    ART_WATCH_3, // the scrolling hexagon pattern
    ART_ITEM_1,
    ART_ITEM_2,
    ART_ITEM_3,
    ART_WINDOW, // message window
    ART_LABELS, // MEDAWATCH / ITEM / VEHICLE / SAVE, one below the other
    ART_MONEY,
    ART_TOWN_1,
    ART_TOWN_2,
    ART_TOWN_3,
    ART_BOTS_0,
    ART_BOTS_1,
    ART_BOTS_2,
    ART_BOTS_3,
    ART_COMMANDS, // the six icons of the command ring, 32x32 each
    ART_GAMES,    // the names of the two games from their title screens, 96x16 each, in the order of enum GameVersion
    ART_SHEETS
};

extern struct Sheet gArt[ART_SHEETS];
void art_load(void); // the first time it is called; both games have the same pictures

#define ART_BANNER_W 240
#define ART_BANNER_H 88
// A picture from the intro: the Medabot of one of the two games (enum GameVersion).
void art_banner(int game, uint16_t *out);

#endif
