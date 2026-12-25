// For tests: fills the save with three complete Medabots, Medals, Medaparts, items and money, and lets the
// pause menu open.
#include "global.h"
#include "constants/medals.h"
#include "constants/vehicles.h"
#include <stdio.h>

void test_give_all(void) {
    static const u8 parts[3] = {0x2A, 0x05, 0x10};
    static const u8 name[] = {0x14, 0x1F, 0x2D, 0x2E, 0xFE}; // "Test" in the game's characters
    u32 i, kind;

    for (i = 0; i < 120; i++)
        for (kind = 0; kind < 4; kind++)
            if (i % 3 == 0)
                gMedapartInventory[kind * 240 + i * 2] = 1 + i % 5;
    for (i = 0; i < 12; i++) {
        u32 slot = medal_add_by_id(i);
        copy_bytes((void *)gMedalNames[i], gMedals[slot].name, 11);
    }
    copy_bytes((void *)name, gPlayerRecord.name, sizeof(name));
    for (i = 0; i < 3; i++) {
        u32 slot = find_medal_slot_by_id(i) - 1;
        if (gTeamSlots[i].state == 0)
            team_add_tinpet(i == 1);
        gMedals[slot].flags |= MEDAL_FLAG_OWNED | MEDAL_FLAG_IN_MEDABOT;
        gTeamSlots[i].state = 3;
        gTeamSlots[i].medal = i;
        for (kind = 0; kind < 4; kind++) {
            (&gTeamSlots[i].head)[kind] = parts[i];
            gMedapartInventory[kind * 240 + parts[i] * 2 + 1]++;
        }
    }
    for (i = 0; i < 24; i++)
        item_add_quantity(i, i + 1);
    gPlayerRecord.money = 45678; // the game rejects saves with more than 99999
    gFieldWork.medawatch_enabled = 1;
}

// The items of the Vehicle menu and the three Medabots they need; every place on the Town Map. After test_give_all.
void test_give_vehicles(void) {
    static const u8 models[3] = {MODEL_LANDMOTOR, MODEL_FEMJET, MODEL_AQUAMAR};
    static const u8 items[4] = {ITEM_MINI_S_WHEEL, ITEM_SILVER_LOCKET, ITEM_WINGS_OF_WIND, ITEM_PERISCOPE};
    int i, kind;

    for (i = 0; i < 4; i++)
        item_add_quantity(items[i], 1);
    for (i = 0; i < 3; i++)
        for (kind = 0; kind < 4; kind++) {
            u8 *part = &(&gTeamSlots[i].head)[kind];
            gMedapartInventory[kind * 240 + *part * 2 + 1]--;
            *part = models[i];
            gMedapartInventory[kind * 240 + models[i] * 2]++;
            gMedapartInventory[kind * 240 + models[i] * 2 + 1]++;
        }
    gFieldWork.town_map_phase = 2;
}

// Where the player is and a checksum of what they have done and own: story flags, Medals, team, items, parts, money.
void test_mark(char *text, int size) {
    const struct {
        const void *data;
        u32 size;
    } part[] = {{&gFieldWork, 0x5DC}, {gMedals, 30 * 64}, {gTeamSlots, 9 * 8}, {&gPlayerRecord.money, 4},
                {gItemInventory, 128}, {gMedapartInventory, 960}};
    u32 sum = 2166136261u, i, k;

    for (i = 0; i < sizeof(part) / sizeof(part[0]); i++)
        for (k = 0; k < part[i].size; k++)
            sum = (sum ^ ((const u8 *)part[i].data)[k]) * 16777619u;
    snprintf(text, size, "area %d (%d, %d) chapter %d, %08x", gFieldWork.area_id, gFieldWork.player_tile_x,
             gFieldWork.player_tile_y, gFieldWork.story_phase, (unsigned)sum);
}

void test_start_battle(int id) {
    gFieldWork.battle_flags = 0;
    gFieldWork.story_battle = 0;
    gFieldWork.fixed_battle = 1;
    gFieldWork.battle_id = id;
    gGameMode = GAME_MODE_MENU_BATTLE;
    gGameState = MODE0_STATE_PREBATTLE;
    gGameSubState = 0;
}

// Runs map script commands as if the player had stepped on something, in the bank format the interpreter reads.
static u8 bank[0x4200];

void test_run_script(const u8 *bytes, int count) {
    int i;

    bank[0] = 0x00, bank[1] = 0x40; // script offsets
    bank[2] = 0x10, bank[3] = 0x40; // script banks
    bank[0x4000] = 0x00, bank[0x4001] = 0x41;
    for (i = 0; i < count; i++)
        bank[0x100 + i] = bytes[i];
    bank[0x100 + count] = 6; // end
    gMapScriptData = bank;
    gFieldWork.script_id = 0;
    gFieldWork.script_pos = 0;
    gFieldWork.cmd_busy = 0;
    gFieldWork.script_running = 1;
}

// From now on every Robattle is won when the first action ends: their leader counts as down.
static int win_battles;

void test_win_battles(void) {
    win_battles = 1;
}

#define ACTION_PHASE_END_CHECK 0x40 // action_phase_end_check

void test_frame(void) {
    if (win_battles && gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_ACTION_PHASE &&
        gGameSubState == ACTION_PHASE_END_CHECK)
        gBattleBots[3].teamState = 0;
    // the area's own scripts again once the test's has ended
    if (gMapScriptData == bank && !gFieldWork.script_running)
        gMapScriptData = (u8 *)gMapScripts;
}

// The n-th tile from which the player can step into water, facing it.
static void find_shore(int area, int n, int *x, int *y) {
    static const s8 dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0};
    const u8 *tiles = gAreaCollisionMaps[area];
    int w = area_map_size(area, 0) / 2, h = area_map_size(area, 1) / 2, dir;

    for (*y = 1; *y < h - 1; ++*y)
        for (*x = 1; *x < w - 1; ++*x)
            for (dir = 0; dir < 4 && tiles[*y * w + *x] == 0; dir++)
                if (tiles[(*y + dy[dir]) * w + *x + dx[dir]] == 3 && n-- == 0) {
                    gFieldWork.player_facing = dir;
                    return;
                }
    *x = *y = -1;
}

// Like the game's own area debug page (field_debug_reload_area).
void test_enter_area(int area, int x, int y) {
    gMapScriptData = (u8 *)gMapScripts;
    gFieldWork.area_id = area;
    field_load_area_tiles(area);
    if (x == -2)
        find_shore(area, y, &x, &y);
    if (x < 0)
        x = area_map_size(area, 0) / 4;
    if (y < 0)
        y = area_map_size(area, 1) / 4;
    gFieldWork.player_x = (x << 4) + gFieldWork.map_origin_x;
    gFieldWork.player_y = (y << 4) + gFieldWork.map_origin_y;
    gFieldWork.player_tile_x = x;
    gFieldWork.player_tile_y = y;
    field_center_camera_on_player();
    gFieldWork.loaded_form = gFieldWork.player_form;
    load_battle_terrain_data();
    REG_DISPCNT = 0x1E40;
    clear_vram_tiles_1000();
    gFieldWork.npc_load_mode = 0;
    gGameMode = GAME_MODE_FIELD;
    gGameState = MODE1_STATE_FIELD;
    gGameSubState = 1;
}
