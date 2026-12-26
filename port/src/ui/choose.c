// The question which of the two games to play, for a player who has both: the Medabot of each game on the top screen, their
// names as two large buttons in the same order below.
#include "global.h"

#include <stdlib.h>

#include "art.h"
#include "canvas.h"
#include "port.h"
#include "screen.h"

#define SHOWN_LINES 79 // of each picture; two lines between them stay black
#define SHOWN_FROM 4
#define SILENCE 1024

static enum GameVersion sChosen;
static bool sTaken;
static unsigned sTime;
static u16 *sPictures; // both banners

#define BUTTON_H 82

static int button_y(int game) { return 6 + game * 88; }

static void draw(void) {
    int game;

    ui_pattern(&gArt[ART_WATCH_3], sTime / 2, sTime / 2);
    for (game = 0; game < GAME_VERSIONS; game++) {
        int y = button_y(game);
        ui_plate(game != sChosen, 40, y, 240, BUTTON_H);
        ui_sheet_double(&gArt[ART_GAMES], 0, game * 16, 96, 16, 64, y + 25);
        if (game == sChosen && sTaken)
            ui_shade(40, y, 240, BUTTON_H, RGB(31, 31, 31), 6);
    }
    ui_about(true);
}

static void draw_picture(u16 *out) { // the game that is not chosen is darker
    int game, x, y;

    for (game = 0; game < GAME_VERSIONS; game++)
        for (y = 0; y < SHOWN_LINES; y++) {
            const u16 *in = sPictures + (game * ART_BANNER_H + SHOWN_FROM + y) * ART_BANNER_W;
            u16 *line = out + (game * (SHOWN_LINES + 2) + y) * OWN_STRIDE;
            for (x = 0; x < ART_BANNER_W; x++)
                line[x] = game == sChosen ? in[x] : (in[x] >> 2) & 0x1CE7;
        }
}

enum GameVersion choose_game(enum GameVersion first) {
    static s16 silence[SILENCE * 2];
    static u16 picture[OWN_STRIDE * GBA_HEIGHT] __attribute__((aligned(4)));
    struct PortInput input = {0};
    enum GameVersion shown = GAME_VERSIONS;
    u16 before = 0xFFFF; // what has been held since before does not count
    bool down = true, goes_on = true;

    art_load();
    sPictures = malloc(GAME_VERSIONS * ART_BANNER_W * ART_BANNER_H * 2);
    art_banner(GAME_ROKUSHO, sPictures + GAME_ROKUSHO * ART_BANNER_W * ART_BANNER_H);
    art_banner(GAME_METABEE, sPictures + GAME_METABEE * ART_BANNER_W * ART_BANNER_H);
    sChosen = first;
    sTaken = false;
    screen_refresh();
    while (goes_on) {
        uint16_t *top, *bottom;
        bool drawn = platform_screens(&top, &bottom), top_drawn = false;

        if (drawn) {
            if (shown != sChosen)
                draw_picture(picture);
            top_drawn = screen_own(picture, shown != sChosen, draw, top, bottom);
            shown = sChosen;
        }
        if (sTaken && drawn)
            goes_on = false; // the button is shown pressed while the game is loaded
        if (!platform_frame(top_drawn, drawn, &input)) {
            sChosen = GAME_VERSIONS;
            break;
        }
        platform_audio_submit(silence, platform_audio_frames());
        sTime++;
        if (input.touch.down && !down && input.touch.x >= 40 && input.touch.x < 280) {
            int game;
            for (game = 0; game < GAME_VERSIONS; game++)
                if (input.touch.y >= button_y(game) && input.touch.y < button_y(game) + BUTTON_H) {
                    sChosen = game;
                    sTaken = true;
                }
        }
        down = input.touch.down;
        if (input.keys & ~before & DPAD_UP)
            sChosen = GAME_ROKUSHO;
        if (input.keys & ~before & DPAD_DOWN)
            sChosen = GAME_METABEE;
        if (input.keys & ~before & (A_BUTTON | START_BUTTON))
            sTaken = true;
        before = input.keys;
    }
    free(sPictures);
    screen_refresh();
    return sChosen;
}
