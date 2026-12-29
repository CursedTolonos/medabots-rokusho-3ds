#include "global.h"

#include "canvas.h"
#include "home_menu.h"
#include "link_screen.h"
#include "screen.h"
#include "touch.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static u16 sTap;     // keys to press for one frame
static u16 sHeld;    // keys held as long as the button is touched
static int sPressed = -1, sPressedBefore = -1;
static int sAnswerTime; // frames for which an answered question may still be shown

static void press(u16 key) { sTap = key; }

int touch_pressed(void) { return sPressed; }
bool touch_changed(void) { return sPressed != sPressedBefore; }

static bool inside(struct Rect r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// ---- Places of the buttons ----------------------------------------------------------------------------------

const u8 gCommandOrder[6] = {0, 1, 3, 4, 5, 2};

struct Rect touch_strip_rect(int i, int count) {
    int from = i * UI_W / count, to = (i + 1) * UI_W / count;
    return (struct Rect){from + 1, 215, to - from - 2, 24};
}

struct Rect touch_scene_rect(int i, int count) {
    int w = count == 1 ? 200 : count == 2 ? 140 : 100, step = w + 8;
    return (struct Rect){(UI_W - count * step + 8) / 2 + i * step, touch_save_slots() ? 30 : 90, w, 60};
}

struct Rect touch_home_rect(int entry) { return (struct Rect){212, 6 + entry * 33, 104, 30}; }
struct Rect touch_command_rect(int i) { return (struct Rect){4 + (i % 3) * 105, 107 + (i / 3) * 65, 102, 61}; }
struct Rect touch_part_rect(int i) { return (struct Rect){4 + (i & 1) * 157, 107 + (i >> 1) * 65, 155, 61}; }
struct Rect touch_back_rect(void) { return (struct Rect){20, 73, 96, 22}; }
struct Rect touch_choice_rect(int i) { return (struct Rect){40 + i * 124, 88, 116, 64}; }
struct Rect touch_cancel_rect(void) { return (struct Rect){102, 124, 116, 34}; }
struct Rect touch_vehicle_rect(int i) {
    return i < 4 ? (struct Rect){18, 18 + i * 30, 176, 27} : (struct Rect){212, 6 + 6 * 33, 104, 30};
}

struct Rect touch_slot_rect(int i) { return (struct Rect){6 + (i % 3) * 104, 118 + (i / 3) * 58, 100, 54}; }

// ---- State of the screens -------------------------------------------------------------------------------------

bool touch_save_slots(void) {
    return gGameMode == GAME_MODE_SCENE && gGameState == MODE3_STATE_TITLE_SCREEN && gGameSubState >= 7 && gGameSubState <= 9;
}

bool touch_choice_open(void) { return gGameWork.choiceState == 6 && gGameMode != GAME_MODE_SCENE; }
bool touch_choice_shown(void) { // states 7 to 11 blink the answer and close the window
    return touch_choice_open() ||
           (sAnswerTime > 0 && gGameWork.choiceState >= 7 && gGameWork.choiceState <= 11 && gGameMode != GAME_MODE_SCENE);
}

bool touch_vehicle_menu(void) { return gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_VEHICLE_MENU; }
bool touch_vehicle_message(void) { return touch_vehicle_menu() && gGameSubState >= 0xB; }

bool touch_link_start(void) { return gGameMode == GAME_MODE_MENU && gGameState == MODE2_STATE_LINK_START; }

// Wings of Wind (field_map_warp_*) and the Silver Locket (field_teleport_*).
static bool field_in_flight(void) {
    return (gGameSubState >= 0x20 && gGameSubState <= 0x23) || gGameSubState == 0x28 || gGameSubState == 0x29;
}

// The message of a place on the map (gRoomExitMessages), which no script runs: field_exit_message_*.
static bool field_place_message(void) { return gGameSubState == 8 || gGameSubState == 9; }

bool touch_field_busy(void) {
    if (touch_link_start())
        return true;
    if (gGameMode == GAME_MODE_FIELD)
        return gGameState != MODE1_STATE_FIELD || gFieldWork.script_running || field_in_flight() ||
               field_place_message();
    return false;
}

enum BattlePanel touch_battle_panel(void) {
    if (gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_ROBATTLE) {
        switch (gGameSubState) {
        case 7:
            return PANEL_COMMANDS;
        case 0x11:
        case 0x12:
            return PANEL_PARTS;
        case 0x19:
        case 0x1A:
            return PANEL_MEDAFORCE;
        }
    }
    return PANEL_IDLE;
}

bool touch_battle_commands(void) {
    return gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_ROBATTLE && gGameSubState >= 4 && gGameSubState < 0x2C;
}

bool touch_battle_back(void) {
    enum BattlePanel panel = touch_battle_panel();
    return panel == PANEL_PARTS || panel == PANEL_MEDAFORCE ||
           (panel == PANEL_COMMANDS && gBattleWork.battleStarted == 0 && gBattleWork.commandBot != 0);
}

// ---- Moving the game's cursors ---------------------------------------------------------------------------------

// A list with one entry per value: tapping the selected entry presses `again`, any other one selects it.
static void choose(u8 *cursor, int want, u16 back, u16 on, u16 again) {
    if (*cursor == want) {
        press(again);
    } else if (want > 0) {
        *cursor = want - 1;
        press(on);
    } else {
        *cursor = 1;
        press(back);
    }
}

// The row under y in a list of `rows` rows of `height` pixels, or -1.
static int row_at(int y, int top, int height, int rows) {
    int row = (y - top) / height;
    return y >= top && row < rows ? row : -1;
}

static int distance(int x, int y, int px, int py) { return (x - px) * (x - px) + (y - py) * (y - py); }

// ---- The game's menu screens: x and y are pixels of the GBA picture ------------------------------------------------

static void tap_title(int x, int y) {
    int row = row_at(y, 4, 24, 3);
    if (row >= gMenuWork->first_entry) {
        gMenuWork->cursor = row;
        press(A_BUTTON);
    }
}

static void tap_options(int x, int y) {
    int row = row_at(y, 0x48, 24, 3);
    if (row >= 0)
        choose(&gMenuWork->cursor, row, DPAD_UP, DPAD_DOWN, DPAD_RIGHT);
}

static void tap_items(int x, int y) {
    int row = row_at(y, 0x18, 16, 5), item = gMenuWork->list_top + row;
    if (row < 0 || x < 80 || item >= gMenuWork->item_count)
        return;
    if (item == gMenuWork->item_cursor) {
        press(A_BUTTON);
    } else if (row > 0) {
        gMenuWork->item_cursor = item - 1;
        press(DPAD_DOWN);
    } else {
        gMenuWork->item_cursor = item + 1;
        press(DPAD_UP);
    }
}

static void tap_name(int x, int y) {
    int row = row_at(y, 0x3B, 24, 3), col = (x - 0x10) / 8;
    if (row >= 0 && x >= 0x10 && col < 26) {
        gMenuWork->grid_row = row;
        gMenuWork->grid_col = col;
        press(A_BUTTON);
    } else if (y >= 0x84 && x >= 0x18 && x < 0xD8) {
        gMenuWork->grid_row = 3;
        gMenuWork->grid_col = (x - 0x18) / 64;
        press(A_BUTTON);
    }
}

static void tap_town_map(int x, int y) {
    static const u16 keys[4] = {DPAD_LEFT, DPAD_RIGHT, DPAD_UP, DPAD_DOWN};
    const u8 *next = (gMenuWork->cursor_style ? gTownMapNeighboursAlt : gTownMapNeighbours) + gFieldWork.town_map_phase * 40;
    int place, best = -1, near = 28 * 28, dir;

    for (place = 0; place < 10; place++) {
        int d = distance(x, y, gTownMapPlacePositions[place][0] * 8 + 8, gTownMapPlacePositions[place][1] * 8 + 8);
        bool reached = place == gMenuWork->town_map_place;
        for (dir = 0; dir < 40; dir++)
            reached |= next[dir] == place && dir / 4 != place;
        if (reached && d < near) {
            near = d;
            best = place;
        }
    }
    if (best < 0)
        return;
    if (best == gMenuWork->town_map_place) {
        // On the Town Map A only closes the screen; in flight it lands here.
        if (gGameState != MODE2_STATE_TOWN_MAP)
            press(A_BUTTON);
        return;
    }
    for (dir = 0; dir < 40; dir++)
        if (next[dir] == best && dir / 4 != best) {
            gMenuWork->town_map_place = dir / 4;
            press(keys[dir & 3]);
            return;
        }
}

static void tap_shop_menu(int x, int y) {
    int row = row_at(y, 0x18, 24, 3);
    if (row >= 0) {
        gMenuWork->cursor = row;
        press(A_BUTTON);
    }
}

static void tap_shop_kind(int x, int y) {
    static const u8 labels[4][2] = {{80, 25}, {44, 47}, {113, 47}, {80, 70}};
    int i, best = -1, near = 30 * 30;
    for (i = 0; i < 4; i++) {
        int d = distance(x, y, labels[i][0], labels[i][1]);
        if (d < near) {
            near = d;
            best = i;
        }
    }
    if (best >= 0) {
        gMenuWork->part_kind = best;
        press(A_BUTTON);
    }
}

static void tap_shop_list(int x, int y) {
    int row = row_at(y, 0x4C, 16, 4);
    if (row >= 0 && row + gListScrollTop < gMenuWork->list_count)
        choose(&gMenuWork->list_cursor, row, DPAD_UP, DPAD_DOWN, DPAD_RIGHT);
}

static void tap_rename(int x, int y) {
    int row = row_at(y, 0x14, 16, 4);
    if (row >= 0 && row < gMenuWork->medal_list_count)
        choose(&gMenuWork->medal_list_top, row, DPAD_UP, DPAD_DOWN, A_BUTTON);
}

static void tap_link_menu(int x, int y) {
    int row = row_at(y, 0x18, 16, 5);
    if (gMenuWork->cursor > 4)
        press(A_BUTTON); // a message is open
    else if (row >= 0)
        choose(&gMenuWork->cursor, row, DPAD_UP, DPAD_DOWN, A_BUTTON);
}

// Details, Decide, Cancel: the window over the list when something is picked for a trade.
static void tap_trade_choice(int x, int y, int top) {
    int row = row_at(y, top, 16, 3);
    if (row >= 0 && x >= 144) {
        gGameWork.tradeChoice = row;
        press(A_BUTTON);
    }
}
static void tap_trade_medal(int x, int y) { tap_trade_choice(x, y, 104); }
static void tap_trade_part(int x, int y) { tap_trade_choice(x, y, 48); }

static void tap_medabots(int x, int y) {
    static const u16 keys[4] = {DPAD_UP, DPAD_DOWN, DPAD_LEFT, DPAD_RIGHT};
    int slot, from, dir, best = -1, near = 26 * 26;

    for (slot = 0; slot < 9; slot++) {
        int d = distance(x, y, gMedabotsCursorOrbitCenters[slot * 2], gMedabotsCursorOrbitCenters[slot * 2 + 1]);
        if (d < near) {
            near = d;
            best = slot;
        }
    }
    if (best < 0)
        return;
    if (best == gGameWork.medabotsCursor) {
        press(A_BUTTON);
        return;
    }
    for (dir = 0; dir < 4; dir++)
        for (from = 0; from < 9; from++)
            if (from != best && gMedabotSlotDpadMoves[dir][from] == best) {
                gGameWork.medabotsCursor = from;
                press(keys[dir]);
                return;
            }
}

static void tap_build(int x, int y) {
    int row = row_at(y, 72, 16, 5);
    if (x < 108)
        press(R_BUTTON); // the Medabot: turn it around
    else if (row >= 0)
        choose(&gGameWork.detailRow, row, DPAD_UP, DPAD_DOWN, A_BUTTON);
}

static void tap_medals(int x, int y) {
    int row = row_at(y, 0x20, 16, 6);
    if (row >= 0)
        choose(&gGameWork.medalRow, row, DPAD_UP, DPAD_DOWN, A_BUTTON);
    else if (y < 0x20)
        press(DPAD_RIGHT);
}

static void tap_medaforce(int x, int y) {
    int row = row_at(y, 0x30, 16, 3);
    if (row >= 0 && row != gGameWork.pageCursor)
        choose(&gGameWork.pageCursor, row, DPAD_UP, DPAD_DOWN, 0);
}

static void tap_rotation(int x, int y) {
    int slot = (x - 0x30) / 16;
    if (gGameWork.listTab == 0 && x >= 0x30 && slot < 8 && !(gGameWork.pageCursor & 0x80))
        choose(&gGameWork.pageCursor, slot, DPAD_LEFT, DPAD_RIGHT, DPAD_UP);
}

static void tap_help(int x, int y) {
    const u8 *places = gHelpCursorLayouts[gGameWork.helpFromPage];
    int i, best = -1, near = 40 * 40;
    for (i = 0; i < gGameWork.helpPageCount; i++) {
        int d = distance(x, y, places[(i + 1) * 2] * 8 + 16, places[(i + 1) * 2 + 1] * 8 + 4);
        if (d < near) {
            near = d;
            best = i;
        }
    }
    if (best >= 0 && gGameWork.helpPageCount > 1)
        choose(&gGameWork.helpPage, best, DPAD_UP, DPAD_DOWN, A_BUTTON);
    else
        press(A_BUTTON);
}

static void tap_parts(int x, int y) {
    int row = row_at(y, 0x28, 16, 4);
    if (row >= 0)
        choose(&gGameWork.medalRow, row, DPAD_UP, DPAD_DOWN, A_BUTTON);
    else if (y < 0x28)
        press(DPAD_RIGHT);
}

static void tap_status(int x, int y) {
    int i, best = -1, near = 26 * 26, base = gGameWork.openedFrom * 3;
    for (i = 0; i < 3; i++) {
        int d = distance(x, y, gTeamBotScreenPositions[(base + i) * 2], gTeamBotScreenPositions[(base + i) * 2 + 1]);
        if (gBattleBots[base + i].teamState && d < near) {
            near = d;
            best = i;
        }
    }
    if (best >= 0 && best != gGameWork.shownId)
        press((best > gGameWork.shownId) == (gGameWork.openedFrom == 0) ? DPAD_LEFT : DPAD_RIGHT);
}

static void tap_nothing(int x, int y) {}

// ---- The row of buttons of each screen ----------------------------------------------------------------------------

static const struct TouchButton sDefault[] = {{"Back", B_BUTTON}, {"Select", SELECT_BUTTON}, {"Start", START_BUTTON}, {"OK", A_BUTTON}},
    sOk[] = {{"OK", A_BUTTON}}, sBackOk[] = {{"Back", B_BUTTON}, {"OK", A_BUTTON}},
    sOptions[] = {{"Back", B_BUTTON}, {"Change", DPAD_RIGHT}},
    sItems[] = {{"Back", B_BUTTON}, {"Reorder", SELECT_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Use", A_BUTTON}},
    sName[] = {{"Erase", B_BUTTON}, {"OK", A_BUTTON}},
    sBack[] = {{"Back", B_BUTTON}},
    sLand[] = {{"Back", B_BUTTON}, {"Land", A_BUTTON}},
    sShopList[] = {{"Back", B_BUTTON}, {"Details", START_BUTTON}, {"Less", DPAD_LEFT}, {"More", DPAD_RIGHT}, {"Done", A_BUTTON}},
    sBots[] = {{"Back", B_BUTTON}, {"Reorder", SELECT_BUTTON}, {"Build", A_BUTTON}},
    sTeam[] = {{"Undo", B_BUTTON}, {"Pick", A_BUTTON}, {"Done", START_BUTTON}},
    sBuild[] = {{"Back", B_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Set", START_BUTTON}, {"Turn", R_BUTTON}, {"Details", A_BUTTON}},
    sMedals[] = {{"Back", B_BUTTON}, {"Swap", SELECT_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Details", A_BUTTON}},
    sMedalPage[] = {{"Back", B_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Help", START_BUTTON}, {"Page", R_BUTTON}},
    sRotation[] = {{"Back", B_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Help", START_BUTTON}, {"Edit", A_BUTTON}, {"Page", R_BUTTON}},
    sRotationEdit[] = {{"Back", B_BUTTON}, {"Left", DPAD_LEFT}, {"Right", DPAD_RIGHT}, {"Up", DPAD_UP}, {"Down", DPAD_DOWN}, {"OK", A_BUTTON}},
    sSkills[] = {{"Back", B_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Page", R_BUTTON}},
    sHelp[] = {{"Back", B_BUTTON}, {"Up", DPAD_UP}, {"Down", DPAD_DOWN}, {"OK", A_BUTTON}},
    sParts[] = {{"Back", B_BUTTON}, {"Kind", R_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Details", A_BUTTON}},
    sPartPage[] = {{"Back", B_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}, {"Help", START_BUTTON}},
    sStatus[] = {{"Back", B_BUTTON}, {"Enemies", R_BUTTON}, {"Prev", DPAD_RIGHT}, {"Next", DPAD_LEFT}},
    sStatusEnemy[] = {{"Back", B_BUTTON}, {"Team", L_BUTTON}, {"Prev", DPAD_LEFT}, {"Next", DPAD_RIGHT}},
    // Scenes: one to three large buttons.
    sStart[] = {{"Touch to start", START_BUTTON}}, sGoOn[] = {{"Touch to continue", A_BUTTON}},
    sCheer[] = {{"Cheer!", A_BUTTON}},
    sBegin[] = {{"Start", A_BUTTON}, {"Rubberobo", START_BUTTON}},
    sPrize[] = {{"Details", START_BUTTON}, {"OK", A_BUTTON}},
    sBomb[] = {{"L", L_BUTTON}, {"A", A_BUTTON}, {"R", R_BUTTON}},
    sYesNo[] = {{"Yes", 0}, {"No", 0}};

#define ROW(buttons) buttons, COUNT(buttons)

static const struct ScreenTouch {
    u8 mode, state, sub; // the sub-state in which the screen reads its keys
    const struct TouchButton *buttons;
    u8 count;
    void (*tap)(int x, int y);
} sScreens[] = {
    {2, MODE2_STATE_TITLE_MENU, 4, ROW(sOk), tap_title},
    {2, MODE2_STATE_TITLE_MENU, 5, ROW(sOptions), tap_options},
    {2, MODE2_STATE_ITEM_MENU, 5, ROW(sItems), tap_items},
    {2, MODE2_STATE_SAVE_SCREEN, 0xFF, ROW(sBackOk), NULL},
    {2, MODE2_STATE_NAME_ENTRY, 4, ROW(sName), tap_name},
    {2, MODE2_STATE_TOWN_MAP, 5, ROW(sBack), tap_town_map},
    {2, MODE2_STATE_TOWN_MAP_2, 5, ROW(sLand), tap_town_map},
    {2, MODE2_STATE_SHOP_MENU, 5, ROW(sBackOk), tap_shop_menu},
    {2, MODE2_STATE_SHOP_MENU, 0xA, ROW(sBackOk), tap_shop_kind},
    {2, MODE2_STATE_SHOP_RETURN, 0xFF, ROW(sBackOk), NULL},
    {2, MODE2_STATE_SHOP_LIST, 4, ROW(sShopList), tap_shop_list},
    {2, MODE2_STATE_MEDAL_RENAME, 5, ROW(sBackOk), tap_rename},
    {2, MODE2_STATE_NEW_GAME_PROMPT, 0xFF, ROW(sOk), NULL},
    {2, MODE2_STATE_LINK_MENU, 3, ROW(sOk), tap_link_menu},
    {2, MODE2_STATE_LINK_HANDSHAKE, 0xFF, ROW(sOk), NULL},
    {2, MODE2_STATE_LINK_MEDAL_SYNC, 0xFF, ROW(sOk), NULL},
    {2, MODE2_STATE_MEDAPART_TRADE, 0xFF, ROW(sOk), NULL},
    {2, MODE2_STATE_MEDAL_TRADE, 0xFF, ROW(sOk), NULL},
    {0, MODE0_STATE_MEDABOTS, 2, ROW(sBots), tap_medabots},
    {0, MODE0_STATE_MEDABOTS, 0x12, ROW(sBuild), tap_build},
    {0, MODE0_STATE_MEDALS, 2, ROW(sMedals), tap_medals},
    {0, MODE0_STATE_MEDALS, 0xC, ROW(sMedalPage), tap_nothing},
    {0, MODE0_STATE_MEDALS, 0x1C, ROW(sMedalPage), tap_medaforce},
    {0, MODE0_STATE_MEDALS, 0x2C, ROW(sRotation), tap_nothing},
    {0, MODE0_STATE_MEDALS, 0x32, ROW(sRotationEdit), tap_rotation},
    {0, MODE0_STATE_MEDALS, 0x3A, ROW(sSkills), tap_nothing},
    {0, MODE0_STATE_MEDALS, 0x4A, ROW(sHelp), tap_help},
    {0, MODE0_STATE_MEDALS, 0x61, ROW(sBackOk), tap_trade_medal},
    {0, MODE0_STATE_MEDAPARTS, 4, ROW(sParts), tap_parts},
    {0, MODE0_STATE_MEDAPARTS, 0x41, ROW(sBackOk), tap_trade_part},
    {0, MODE0_STATE_MEDAPARTS, 0x14, ROW(sPartPage), tap_nothing},
    {0, MODE0_STATE_MEDAPARTS, 0x22, ROW(sHelp), tap_help},
    {0, MODE0_STATE_ROBATTLE, 0x25, ROW(sStatus), tap_status},
};

static const struct ScreenTouch *current_screen(void) {
    int i;
    for (i = 0; i < COUNT(sScreens); i++)
        if (sScreens[i].mode == gGameMode && sScreens[i].state == gGameState && sScreens[i].sub == gGameSubState)
            return &sScreens[i];
    return NULL;
}

static int menu_buttons(const struct TouchButton **buttons) {
    // While a screen opens, closes or shows a message it keeps the row it had.
    static const struct ScreenTouch *last;
    const struct ScreenTouch *s = current_screen();
    int i;

    if (s == NULL && last && last->mode == gGameMode && last->state == gGameState)
        s = last;
    for (i = 0; s == NULL && i < COUNT(sScreens); i++)
        if (sScreens[i].mode == gGameMode && sScreens[i].state == gGameState)
            s = &sScreens[i];
    last = s;
    if (s == NULL) {
        *buttons = sDefault;
        return COUNT(sDefault);
    }
    if (s->buttons == sBots && gGameWork.medabotsMode) {
        *buttons = sTeam;
        return COUNT(sTeam);
    }
    if (s->buttons == sStatus && gGameWork.openedFrom)
        *buttons = sStatusEnemy;
    else
        *buttons = s->buttons;
    return s->count;
}

static int scene_buttons(const struct TouchButton **buttons) {
    if (gGameMode == GAME_MODE_SCENE && gGameState <= MODE3_STATE_TITLE_SCREEN) {
        *buttons = sStart;
        return COUNT(sStart);
    }
    if (gGameMode == GAME_MODE_SCENE && gGameState == MODE3_STATE_RACE) {
        *buttons = sCheer;
        return COUNT(sCheer);
    }
    if (gGameMode == GAME_MODE_SCENE && gGameState == MODE3_STATE_BOMB_GAME) {
        *buttons = sBomb;
        return COUNT(sBomb);
    }
    if (gGameMode == GAME_MODE_MENU && gGameState == MODE2_STATE_TEXT_SCROLL)
        return 0; // the staff roll takes no buttons
    if (gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_PREBATTLE) {
        if (gGameSubState == 0x3D) {
            *buttons = sPrize;
            return COUNT(sPrize);
        }
        if (gGameSubState == 0xD && get_item_quantity_by_id(50) && gFieldWork.fixed_battle == 0) {
            *buttons = sBegin;
            return COUNT(sBegin);
        }
    }
    *buttons = sGoOn;
    return COUNT(sGoOn);
}

int touch_buttons(const struct TouchButton **buttons) {
    if (touch_choice_shown()) {
        *buttons = sYesNo;
        return COUNT(sYesNo);
    }
    return screen_layout() == LAYOUT_MENU ? menu_buttons(buttons) : scene_buttons(buttons);
}

// ---- The stylus ------------------------------------------------------------------------------------------------------

static void answer(int choice) {
    sPressed = choice;
    gGameWork.choiceCursor = choice;
    gSpriteEntries[gGameWork.scrollSpriteSlot].y = choice * 16 + 0x48; // the game's own cursor
    press(A_BUTTON);
}

// The row of buttons: each works like the key it stands for, also when it is held.
static bool tap_row(int x, int y, struct Rect (*place)(int, int)) {
    const struct TouchButton *buttons;
    int count = touch_buttons(&buttons), i;

    for (i = 0; i < count; i++)
        if (inside(place(i, count), x, y)) {
            if (buttons == sYesNo) {
                if (touch_choice_open())
                    answer(i);
            } else {
                sPressed = i;
                sHeld = buttons[i].key;
            }
            return true;
        }
    return false;
}

static void tap_menu(int x, int y) {
    const struct ScreenTouch *s = current_screen();

    if (y >= 213) {
        tap_row(x, y, touch_strip_rect);
    } else if (!touch_choice_shown()) {
        if (s && s->tap)
            s->tap(x * 3 / 4, y * 3 / 4);
        else
            press(A_BUTTON);
    }
}

static bool tap_choice(int x, int y) {
    int i;
    if (!touch_choice_shown())
        return false;
    for (i = 0; i < 2 && touch_choice_open(); i++)
        if (inside(touch_choice_rect(i), x, y))
            answer(i);
    return true;
}

static void tap_home(int x, int y) {
    int i;

    if (tap_choice(x, y))
        return;
    if (touch_vehicle_message()) {
        sHeld = A_BUTTON;
        return;
    }
    if (touch_vehicle_menu()) {
        for (i = 0; i <= 4 && gGameSubState == 2; i++)
            if (inside(touch_vehicle_rect(i), x, y)) {
                sPressed = i;
                if (i < 4)
                    gFieldScriptWork.cursor = i;
                press(i < 4 ? A_BUTTON : B_BUTTON);
            }
        return;
    }
    if (touch_field_busy()) {
        sHeld = A_BUTTON;
        return;
    }
    for (i = 0; i < HOME_ENTRIES; i++)
        if (inside(touch_home_rect(i), x, y)) {
            sPressed = i;
            if (home_entry_enabled(i))
                home_menu_request(i);
            else
                play_sound_effect(6);
            return;
        }
    if (home_menu_cursor() >= 0)
        press(B_BUTTON);
}

// What the game wants for each of a command's four choices.
static const u16 sPartKeys[4] = {DPAD_UP, DPAD_LEFT, DPAD_RIGHT, DPAD_DOWN};

static void tap_battle(int x, int y) {
    enum BattlePanel panel = touch_battle_panel();
    int i;

    if (tap_choice(x, y))
        return;
    if (panel == PANEL_IDLE) {
        sHeld = A_BUTTON;
        return;
    }
    if (touch_battle_back() && inside(touch_back_rect(), x, y)) {
        sPressed = 6;
        press(B_BUTTON);
        return;
    }
    if (panel == PANEL_COMMANDS) {
        for (i = 0; i < 6; i++)
            if (inside(touch_command_rect(i), x, y) && !gBattleWork.ringTurning) {
                sPressed = i;
                gBattleWork.ringSlot = gCommandOrder[i];
                press(A_BUTTON);
            }
        return;
    }
    for (i = 0; i < 4; i++)
        if (inside(touch_part_rect(i), x, y)) {
            sPressed = i;
            press(gBattleWork.partCursor == (i + 1) % 4 ? A_BUTTON : sPartKeys[i]);
        }
}

// ---- The +Control Pad ----------------------------------------------------------------------------------------------

#define DIRECTIONS (DPAD_LEFT | DPAD_RIGHT | DPAD_UP | DPAD_DOWN)

// Where these directions lead from button i in a block of two rows. There is nothing beyond its edges.
static int next_button(int i, int columns, u16 keys) {
    int x = i % columns, y = i / columns;
    if ((keys & DPAD_LEFT) && x > 0)
        x--;
    if ((keys & DPAD_RIGHT) && x < columns - 1)
        x++;
    if (keys & DPAD_UP)
        y = 0;
    if (keys & DPAD_DOWN)
        y = 1;
    return y * columns + x;
}

// In a Robattle the game has its commands on a ring and the choices below them on a cross, and its directions fit those.
// The bottom screen shows them as blocks of buttons, so here a direction leads to the button that lies there.
static u16 steer(u16 buttons) {
#ifndef GBA_DIRECTIONS // for recordings of button presses that were made before version 1.4
    static u16 before, taken; // taken: directions that the game does not get to see until they are released
    enum BattlePanel panel = touch_battle_panel();
    u16 fresh = buttons & ~before & DIRECTIONS;
    int from = 0, to;

    before = buttons;
    taken &= buttons;
    if (panel != PANEL_IDLE)
        taken |= buttons & DIRECTIONS;
    buttons &= ~taken;
    if (!fresh || sTap)
        return buttons;
    if (panel == PANEL_COMMANDS) {
        while (from < 5 && gCommandOrder[from] != gBattleWork.ringSlot)
            from++;
        to = next_button(from, 3, fresh);
        if (to != from) {
            gBattleWork.ringSlot = gCommandOrder[to];
            play_sound_effect(2);
        }
    } else if (panel != PANEL_IDLE) {
        from = (gBattleWork.partCursor + 3) % 4;
        to = next_button(from, 2, fresh);
        if (to != from)
            press(sPartKeys[to]);
    } else if (touch_choice_open() && screen_layout() != LAYOUT_MENU) { // Yes and No are side by side
        if ((fresh & DPAD_LEFT) && gGameWork.choiceCursor)
            press(DPAD_UP);
        if ((fresh & DPAD_RIGHT) && !gGameWork.choiceCursor)
            press(DPAD_DOWN);
    }
#endif
    return buttons;
}

static void select_slot(int slot) {
    if (gGameSubState != 8)
        return;
    if (slot != gSaveSlot)
        save_open(slot);
    gSceneWork.timer = 0; // the title screen's own time limit
    play_sound_effect(2);
}

static bool tap_slot(int x, int y) {
    int i;
    for (i = 0; touch_save_slots() && i < SAVE_SLOTS; i++)
        if (inside(touch_slot_rect(i), x, y)) {
            select_slot(i);
            return true;
        }
    return false;
}

uint16_t touch_update(const struct TouchState *touch, uint16_t buttons) {
    static bool down, question;
    static u16 before;
    static int screen;
    int now = gGameMode << 8 | gGameState;
    u16 keys;

    sPressedBefore = sPressed;
    if (!touch->down || now != screen) {
        sPressed = -1;
        sHeld = 0;
    }
    sAnswerTime = touch_choice_open() ? 60 : touch_choice_shown() && now == screen ? sAnswerTime - 1 : 0;
    if (question != touch_choice_shown()) { // the button under the stylus is another one now
        question = !question;
        sPressed = -1;
    }
    screen = now;
    buttons = link_screen_input(touch, touch->down && !down, buttons);
    if (touch->down && !down && !link_screen_open()) {
        switch (screen_layout()) {
        case LAYOUT_MENU:
            tap_menu(touch->x, touch->y);
            break;
        case LAYOUT_HOME:
            tap_home(touch->x, touch->y);
            break;
        case LAYOUT_BATTLE:
            tap_battle(touch->x, touch->y);
            break;
        case LAYOUT_SCENE:
            if (!tap_choice(touch->x, touch->y) && !tap_slot(touch->x, touch->y) && !tap_row(touch->x, touch->y, touch_scene_rect)) {
                const struct TouchButton *buttons;
                if (scene_buttons(&buttons) == 1)
                    sHeld = buttons[0].key;
            }
            break;
        }
    }
    down = touch->down;
    if (touch_save_slots()) {
        static const struct { u16 key; s8 step; } moves[] = {{L_BUTTON, -1}, {R_BUTTON, 1}, {DPAD_LEFT, -1}, {DPAD_RIGHT, 1}, {DPAD_UP, -3}, {DPAD_DOWN, 3}};
        int i;
        for (i = 0; i < COUNT(moves); i++)
            if (buttons & ~before & moves[i].key)
                select_slot((gSaveSlot + moves[i].step + SAVE_SLOTS) % SAVE_SLOTS);
    }
    before = buttons;
    buttons = steer(buttons);
    keys = sTap | sHeld | buttons;
    sTap = 0;
    return keys;
}
