#include "global.h"

#include "home_menu.h"

// menu/field_menu.c and menu/medawatch_menu.c
void field_menu_load_gfx(void);
void field_menu_return_init(void);
void medawatch_menu_load_gfx(void);
void medawatch_menu_run_choice(void);

#define REQUEST_FRAMES 40 // a tap waits this long for the player to finish a step

enum { STEP_OPEN = 0, STEP_INPUT = 2, STEP_RETURN = 0x10 };

static s8 sRequest = -1;
static u8 sRequestAge; // in frames of the walking state
static u8 sCursor;
static bool sDirect;  // opened by a tap: go back to the field afterwards
static bool sMapOpen;

bool home_entry_enabled(int entry) {
    int i;

    if (!gFieldWork.medawatch_enabled)
        return false;
    if (entry == HOME_TOWN_MAP)
        return get_item_quantity_by_id(0) != 0 && item_get_use_result(0) == 1; // some areas are not on it
    if (entry == HOME_VEHICLE) {
        for (i = 0; i < 4; i++)
            if (vehicle_check_usable(i) != VEHICLE_NOT_OWNED)
                return true;
        return false;
    }
    return true;
}

int home_menu_cursor(void) {
    return gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_FIELD_MENU && !sDirect ? sCursor : -1;
}

void home_menu_request(int entry) {
    sRequest = entry;
    sRequestAge = 0;
}

bool home_menu_requested(void) {
    if (sRequest < 0)
        return false;
    if (++sRequestAge > REQUEST_FRAMES)
        sRequest = -1;
    return sRequest >= 0;
}

// The game faded to black before it loaded a menu's graphics; the menus still expect that.
static void black_out(void) {
    palette_backup_from_hardware();
    bg_palettes_blend_masked_now(0, 32, 0xFFFF);
    obj_palettes_blend_masked_now(0, 32, 0xFFFF);
}

static void open_watch_screen(int entry) {
    play_song(7);
    gGameWork.fieldMenuCursor = 0;
    gGameWork.medawatchCursor = entry - HOME_MEDABOTS;
    clear_battle_sprite_slot(0x28, 0x57);
    medawatch_menu_load_gfx();
    set_blend_effect_mode(6, 0x3F, 0x20);
    while (!update_blend_effect())
        ;
    medawatch_menu_run_choice();
}

static void open_menu_screen(int state, int entry) {
    gGameWork.fieldMenuCursor = entry == HOME_SAVE ? 3 : 1;
    clear_battle_sprite_slot(0x28, 0x57);
    gGameMode = GAME_MODE_MENU;
    gGameState = state;
    gGameSubState = 0;
}

static void run_entry(int entry) {
    clear_battle_sprite_slot(0, 1);
    clear_battle_sprite_slot(10, 7);
    field_menu_load_gfx(); // also starts the menu's music
    if (entry == HOME_VEHICLE) {
        gGameWork.fieldMenuCursor = 2;
        field_resume(1);
        return;
    }
    black_out();
    switch (entry) {
    case HOME_ITEM:
        open_menu_screen(MODE2_STATE_ITEM_MENU, entry);
        break;
    case HOME_TOWN_MAP:
        sMapOpen = true;
        open_menu_screen(MODE2_STATE_TOWN_MAP, entry);
        break;
    case HOME_SAVE:
        gPlayTimeRunning = 0;
        open_menu_screen(MODE2_STATE_SAVE_SCREEN, entry);
        break;
    default:
        open_watch_screen(entry);
        break;
    }
}

// Back from a screen: reload the field and finish its fade at once, since the top screen never went black.
static void restore_field(void) {
    int i;

    field_menu_return_init();
    if (gGameWork.fieldMenuCursor != 2) {
        for (i = 0; i <= 16; i++) {
            blend_effect_update();
            bg_palettes_blend_masked_now(0, 32 - i * 2, 0x1FFF);
            obj_palettes_blend_masked_now(0, 32 - i * 2, 0xFFFF);
        }
    }
    gVBlankCallback = empty_callback;
    gGameWork.menuRowAnim = 0;
    gGameWork.stepCounter = 0;
}

static void move_cursor(int step) {
    do
        sCursor = (sCursor + HOME_ENTRIES + step) % HOME_ENTRIES;
    while (!home_entry_enabled(sCursor));
    play_sound_effect(2);
}

void home_menu_update(void) {
    int entry = sRequest;

    switch (gGameSubState) {
    case STEP_OPEN:
        sRequest = -1;
        sMapOpen = false;
        sDirect = entry >= 0;
        if (sDirect) {
            play_sound_effect(4);
            run_entry(entry);
        } else {
            sCursor = 0;
            play_song(6);
            gGameSubState = STEP_INPUT;
        }
        break;
    case STEP_INPUT:
        sRequest = -1;
        if (KEYS_LO(gNewKeys) & A_BUTTON)
            entry = sCursor;
        if (entry >= 0 && home_entry_enabled(entry)) {
            sCursor = entry;
            play_sound_effect(4);
            run_entry(entry);
        } else if (entry >= 0) {
            play_sound_effect(6);
        } else if (KEYS_LO(gNewKeys) & (B_BUTTON | START_BUTTON)) {
            play_sound_effect(5);
            return_to_field();
        } else if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
            move_cursor(-1);
        } else if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
            move_cursor(1);
        }
        break;
    default:
        restore_field();
        if (sDirect)
            return_to_field();
        else
            gGameSubState = STEP_INPUT;
        break;
    }
}

void home_menu_from_watch(void) {
    DmaSet(3, gBgTileBackup, BG_VRAM + 0x2800, 0x84000200);
    if (!sDirect)
        play_song(6);
    gGameState = MODE0_STATE_FIELD_MENU;
    gGameSubState = STEP_RETURN;
}

bool home_menu_map_closed(void) {
    bool open = sMapOpen;

    sMapOpen = false;
    if (open) {
        clear_battle_sprite_slot(0, 0x80);
        gGameMode = GAME_MODE_MENU_BATTLE;
        gGameState = MODE0_STATE_FIELD_MENU;
        gGameSubState = STEP_RETURN;
    }
    return open;
}
