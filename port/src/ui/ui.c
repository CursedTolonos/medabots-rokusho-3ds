#include "global.h"
#include "constants/vehicles.h"

#include "area_map.h"
#include "canvas.h"
#include "../link.h"
#include "home_menu.h"
#include "link_screen.h"
#include "touch.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

static const u8 sNoText[] = {0xFE};

// A button in one of the two plate styles; `lit` = the game's cursor is on it.
static void draw_button(struct Rect r, bool lit) { ui_plate(!lit, r.x, r.y, r.w, r.h); }
static int button_ink(bool lit) { return lit ? INK_DARK : INK_LIGHT; }
static int button_shadow(bool lit) { return lit ? -1 : RGB(0, 6, 2); }

static void draw_pressed(struct Rect r) { ui_shade(r.x, r.y, r.w, r.h, RGB(31, 31, 31), 6); }
static void draw_disabled(struct Rect r) { ui_shade(r.x, r.y, r.w, r.h, RGB(4, 6, 10), 9); }

static void draw_label_button(struct Rect r, const char *label, bool lit) {
    draw_button(r, lit);
    ui_label(label, r.x, r.y + (r.h - 16) / 2, r.w, ALIGN_CENTER, button_ink(lit), button_shadow(lit));
}

// The Yes / No question the game asks, as two large buttons.
static void draw_choice(void) {
    int i;
    ui_shade(0, 0, UI_W, UI_H, RGB(2, 3, 6), 8);
    ui_window(24, 68, 272, 104);
    for (i = 0; i < 2; i++) {
        draw_label_button(touch_choice_rect(i), i ? "No" : "Yes", gGameWork.choiceCursor == i);
        if (touch_pressed() == i)
            draw_pressed(touch_choice_rect(i));
    }
}

static void draw_notice(const char *line1, const char *line2) {
    ui_shade(0, 0, UI_W, UI_H, RGB(2, 3, 6), 8);
    ui_window(24, 68, 272, 104);
    ui_label(line1, 24, 82, 272, ALIGN_CENTER, INK_DARK, -1);
    ui_label(line2, 24, 100, 272, ALIGN_CENTER, INK_DARK, -1);
}

static void draw_link_item(int i, const char *label, bool lit) {
    struct Rect r = link_screen_rect(i);
    draw_label_button(r, label, lit);
    if (!link_screen_enabled(i))
        draw_disabled(r);
    else if (link_screen_pressed() == i)
        draw_pressed(r);
}

// Twelve places in three groups; the empty ones are lines.
static void draw_code(const char *code, int x, int y) {
    int i, n = strlen(code);
    for (i = 0; i < PLATFORM_CODE; i++, x += i % 4 ? 11 : 17) {
        char letter[2] = {i < n ? code[i] : 0, 0};
        if (i < n)
            ui_label(letter, x, y, 11, ALIGN_CENTER, INK_DARK, -1);
        else
            ui_fill(x + 2, y + 13, 7, 1, RGB(20, 12, 0));
    }
}

static void draw_codes(void) {
    static const char *const labels[] = {"Back", "Delete", "Connect"};
    int i;

    ui_pattern(&gArt[ART_WATCH_3], gFrameCounter / 2, gFrameCounter / 2);
    ui_window(5, 3, 310, 78);
    ui_label("Your code", 22, 11, 110, ALIGN_LEFT, RGB(20, 12, 0), -1);
    draw_code(platform_internet_code(), 142, 11);
    ui_label("Your friend's code", 22, 31, 110, ALIGN_LEFT, RGB(20, 12, 0), -1);
    draw_code(link_screen_typed(), 142, 31);
    ui_label(link_screen_message(), 5, 54, 310, ALIGN_CENTER, INK_DARK, -1);
    if (link_stage() != LINK_STAGE_CODES)
        return;
    for (i = 0; i < LINK_CODE_ITEMS; i++) {
        char key[2] = {i < LINK_KEYS ? PLATFORM_CODE_LETTERS[i] : 0, 0};
        draw_link_item(i, i < LINK_KEYS ? key : labels[i - LINK_KEYS], link_screen_cursor() == i);
    }
}

static void draw_link(void) {
    static const char *const dots[4] = {"", ".", "..", "..."};
    const char *more = dots[gFrameCounter / 32 % 4];
    char text[48];

    switch (link_stage()) {
    case LINK_STAGE_WAY:
        ui_shade(0, 0, UI_W, UI_H, RGB(2, 3, 6), 8);
        ui_window(24, 42, 272, 126);
        ui_label("Where is the other player?", 24, 51, 272, ALIGN_CENTER, INK_DARK, -1);
        draw_link_item(0, "Next to you", link_screen_cursor() == 0);
        draw_link_item(1, "Far away", link_screen_cursor() == 1);
        draw_link_item(2, "Cancel", link_screen_cursor() == 2);
        break;
    case LINK_STAGE_LOOKING:
        if (link_way() == LINK_NEARBY) {
            sprintf(text, "Looking for the other player%s", more);
            draw_notice(text, "They have to connect at the same time.");
        } else {
            unsigned time = link_looking();
            draw_codes();
            sprintf(text, "Connecting to your friend%s", more);
            draw_notice(text, time < 20000                 ? "They have to choose Connect as well."
                              : platform_internet_hard() && time / 6000 % 2 ? "Your router may not allow this."
                                                           : "No answer yet. Compare both codes.");
        }
        draw_link_item(0, "Cancel", false);
        break;
    default:
        break;
    }
}

static const u8 *medal_nickname(u8 medal) {
    u32 slot = find_medal_slot_by_id(medal);
    return slot ? gMedals[slot - 1].name : sNoText;
}

// ---- Field: the area map, the team and the menu buttons -------------------------------------------------

struct HomeButton {
    u8 sheet, sx, sy;
};

static const struct HomeButton sHomeButtons[] = {
    {ART_WATCH_1, 144, 32}, // Medabots
    {ART_WATCH_1, 136, 56}, // Medals
    {ART_WATCH_1, 128, 80}, // Medaparts
    {ART_LABELS, 0, 16},    // Item
    {ART_TOWN_1, 0, 0},     // Town Map
    {ART_LABELS, 0, 32},    // Vehicle
    {ART_LABELS, 0, 48},    // Save
};

#define MAP_X 6
#define MAP_Y 6
#define MAP_W 200
#define MAP_H 150

static int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static void draw_marker(int x, int y, int color) {
    static const u8 shape[9] = {0x0, 0x7C, 0xFE, 0xFE, 0x7C, 0x38, 0x38, 0x10, 0};
    int i, j;
    for (j = -1; j < 9; j++)
        for (i = -1; i < 9; i++) {
            int in = j >= 0 && i >= 0 && i < 8 && (shape[j] >> (7 - i)) & 1, near = 0, a, b;
            for (a = -1; a <= 1; a++)
                for (b = -1; b <= 1; b++)
                    if (j + a >= 0 && j + a < 9 && i + b >= 0 && i + b < 8 && (shape[j + a] >> (7 - i - b)) & 1)
                        near = 1;
            if (in || near)
                ui_fill(x - 3 + i, y - 8 + j, 1, 1, in ? color : RGB(31, 31, 31));
        }
}

static int sMapArea = -1; // the area gAreaMap shows

// The area number changes before the area's graphics are there: for one frame in a scene that moves the player (map
// script commands 0x0B and 0x0C), longer in the other cases. Walking (sub-state 5) and arriving by air (0x23) or with
// the Silver Locket (0x29) they are loaded.
static bool area_loaded(void) {
    return gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD &&
           (gGameSubState == 5 || gGameSubState == 0x23 || gGameSubState == 0x29) &&
           !(gFieldWork.script_running && gFieldWork.cmd_busy && (gFieldWork.cmd == 0xB || gFieldWork.cmd == 0xC));
}

static void draw_area_map(int x, int y, int w, int h) {
    static int px, py;
    bool here = sMapArea == gFieldWork.area_id;
    int left, top, i, j;

    if (here) { // else the player's position is already one in the next area
        px = gFieldWork.player_x / 2;
        py = gFieldWork.player_y / 2;
    }
    left = gAreaMapW <= w ? (gAreaMapW - w) / 2 : clamp(px - w / 2, 0, gAreaMapW - w);
    top = gAreaMapH <= h ? (gAreaMapH - h) / 2 : clamp(py - h / 2, 0, gAreaMapH - h);

    ui_fill(x, y, w, h, 0);
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (top + j >= 0 && top + j < gAreaMapH && left + i >= 0 && left + i < gAreaMapW)
                gUi[(y + j) * UI_W + x + i] = gAreaMap[(top + j) * AREA_MAP_SIZE + left + i];
    if (here)
        draw_marker(x + px - left, y + py - top, RGB(31, 6, 3));
}

static void draw_vehicles(void) {
    static const u8 items[4] = {ITEM_MINI_S_WHEEL, ITEM_SILVER_LOCKET, ITEM_WINGS_OF_WIND, ITEM_PERISCOPE};
    int i;

    for (i = 0; i < 4; i++) {
        struct Rect r = touch_vehicle_rect(i);
        bool lit = gFieldScriptWork.cursor == i;
        u32 usable = vehicle_check_usable(i);
        draw_button(r, lit);
        if (usable == VEHICLE_NOT_OWNED)
            ui_label("- - - - -", r.x, r.y + 5, r.w, ALIGN_CENTER, button_ink(lit), button_shadow(lit));
        else
            ui_text_in((const u8 *)gItemNames[items[i]], r.x, r.y + 5, r.w, ALIGN_CENTER, button_ink(lit), button_shadow(lit));
        if (usable != VEHICLE_USABLE)
            ui_shade(r.x, r.y, r.w, r.h, RGB(4, 6, 10), 5);
        if (touch_pressed() == i)
            draw_pressed(r);
    }
}

static void draw_home(void) {
    bool vehicles = touch_vehicle_menu(), busy = touch_field_busy() || touch_choice_open();
    char text[32];
    int i;

    if (link_screen_full()) {
        if (link_stage() == LINK_STAGE_CODES)
            draw_codes();
        else
            draw_link();
        return;
    }
    ui_pattern(&gArt[ART_WATCH_3], gFrameCounter / 2, gFrameCounter / 2);
    ui_window(MAP_X, MAP_Y, MAP_W, MAP_H);
    if (vehicles)
        draw_vehicles();
    else
        draw_area_map(MAP_X + 9, MAP_Y + 7, MAP_W - 18, MAP_H - 14);

    for (i = 0; i < 3; i++) {
        int x = 6 + i * 68;
        ui_plate(0, x, 161, 64, 23);
        if (gTeamSlots[i].state == 3)
            ui_text_in(medal_nickname(gTeamSlots[i].medal), x, 164, 64, ALIGN_CENTER, INK_DARK, -1);
    }

    ui_box(&gArt[ART_MONEY], 0, 0, 72, 32, 24, 12, 4, 190, 100, 44);
    ui_label("Money", 16, 194, 60, ALIGN_LEFT, RGB(20, 12, 0), -1);
    sprintf(text, "$%u.%02u", (unsigned)(gPlayerRecord.money / 100), (unsigned)(gPlayerRecord.money % 100));
    ui_label(text, 14, 210, 78, ALIGN_RIGHT, INK_DARK, -1);
    ui_box(&gArt[ART_MONEY], 0, 0, 72, 32, 24, 12, 107, 190, 100, 44);
    ui_label("Play time", 119, 194, 60, ALIGN_LEFT, RGB(20, 12, 0), -1);
    sprintf(text, "%u:%02u", (unsigned)(gPlayerRecord.playTime / 216000), (unsigned)(gPlayerRecord.playTime / 3600 % 60));
    ui_label(text, 117, 210, 78, ALIGN_RIGHT, INK_DARK, -1);

    for (i = 0; i < HOME_ENTRIES; i++) {
        const struct HomeButton *b = &sHomeButtons[i];
        struct Rect r = touch_home_rect(i);
        if (vehicles && i == HOME_SAVE) {
            draw_label_button(r, "Back", false);
            if (touch_pressed() == 4)
                draw_pressed(r);
            continue;
        }
        draw_button(r, vehicles ? i == HOME_VEHICLE : home_menu_cursor() == i);
        ui_sheet(&gArt[b->sheet], b->sx, b->sy, 96, 16, r.x + 3, r.y + 6);
        if (vehicles ? i != HOME_VEHICLE : busy || !home_entry_enabled(i))
            draw_disabled(r);
        else if (!vehicles && touch_pressed() == i)
            draw_pressed(r);
    }
    if (touch_choice_open())
        draw_choice();
    else if (link_screen_open())
        draw_link();
    else if (touch_link_start() && link_unavailable())
        draw_notice("Wireless is off.", "Turn it on in the HOME Menu's settings.");
}

// ---- Robattle: a Medabot's commands and armor -------------------------------------------------------------

static void draw_command_icon(int command, int x, int y) { // twice the size
    const struct Sheet *s = &gArt[ART_COMMANDS];
    int i, j;
    for (j = 0; j < 32; j++)
        for (i = 0; i < 32; i++) {
            int c = s->px[j * s->w + command * 32 + i];
            if (c != ART_CLEAR)
                ui_fill(x + i * 2, y + j * 2, 2, 2, c);
        }
}

static void draw_gauge(int x, int y, int w, int value, int max, int color) {
    int fill = max ? (w - 2) * value / max : 0;
    ui_fill(x, y, w, 7, RGB(3, 3, 6));
    ui_fill(x + 1, y + 1, w - 2, 5, RGB(9, 9, 13));
    ui_fill(x + 1, y + 1, fill, 5, color);
    ui_shade(x + 1, y + 1, fill, 2, RGB(31, 31, 31), 8);
}

static void draw_commands(bool enabled) {
    static const char *const commands[6] = {"Medaparts", "Medaforce", "Status", "Aim", "Rotation", "Auto"};
    int i;

    for (i = 0; i < 6; i++) {
        struct Rect r = touch_command_rect(i);
        int c = gCommandOrder[i];
        bool lit = enabled && gBattleWork.ringSlot == c;
        draw_button(r, lit);
        draw_command_icon(c, r.x + 19, r.y - 11);
        ui_label(commands[c], r.x, r.y + 36, r.w, ALIGN_CENTER, button_ink(lit), button_shadow(lit));
        if (!enabled || (c == 5 && gGameWork.skipBotSetup == 1))
            draw_disabled(r);
        if (enabled && touch_pressed() == i)
            draw_pressed(r);
    }
}

// The four choices of the Medaparts and Medaforce commands: name on top, what it does below.
static void draw_choices(const struct BattleBot *bot, bool medaforce) {
    static const char *const parts[3] = {"Head", "Right arm", "Left arm"};
    static const u8 levels[3] = {10, 30, 60};
    const u8 *forces = gMedalMedaforceIds + bot->medal.graphicId * 3;
    char text[32];
    int i;

    for (i = 0; i < 4; i++) {
        struct Rect r = touch_part_rect(i);
        bool lit = gBattleWork.partCursor == (i + 1) % 4, usable = true;
        int ink = button_ink(lit), shadow = button_shadow(lit), x = r.x + 10, w = r.w - 20;

        draw_button(r, lit);
        if (i == 3) {
            ui_label("Charge", r.x, r.y + 14, r.w, ALIGN_CENTER, ink, shadow);
            ui_label(medaforce ? "Fill the Medaforce" : "Medaforce up", r.x, r.y + 32, r.w, ALIGN_CENTER, ink, shadow);
        } else if (medaforce) {
            usable = bot->medal.level >= levels[i] && gBattleWork.medaforceBlocked == 0 && bot->medaforceGauge == 80;
            if (bot->medal.level >= levels[i]) {
                const u8 *record = gMedaforceRecords + forces[i] * 6;
                ui_text_in((const u8 *)gMedaforceNames[forces[i]], x, r.y + 14, w, ALIGN_CENTER, ink, shadow);
                ui_text_in((const u8 *)gSkillTypeNames[record[1]], x, r.y + 32, w, ALIGN_CENTER, ink, shadow);
            } else {
                sprintf(text, "Medal level %d", levels[i]);
                ui_label(text, x, r.y + 23, w, ALIGN_CENTER, ink, shadow);
            }
        } else {
            const struct BattlePart *p = &bot->parts[i];
            usable = gBattleWork.partBlockReason[i] == 0 && p->armor;
            ui_label(parts[i], x, r.y + 5, w, ALIGN_LEFT, ink, shadow);
            if (i == 0) {
                sprintf(text, "%d/%d", p->headUses, p->data[8]);
                ui_label(text, x, r.y + 5, w, ALIGN_RIGHT, ink, shadow);
            }
            ui_text_in((const u8 *)gMedapartNames[p->partId][i], x, r.y + 22, w, ALIGN_LEFT, ink, shadow);
            ui_text_in((const u8 *)gSkillNames[p->data[1]], x, r.y + 39, w, ALIGN_LEFT, ink, shadow);
            ui_text_in((const u8 *)gSkillTypeNames[p->data[2]], x, r.y + 39, w, ALIGN_RIGHT, ink, shadow);
        }
        if (!usable)
            draw_disabled(r);
        if (touch_pressed() == i)
            draw_pressed(r);
    }
}

#define TEAM 3
#define TURN_TIME 40 // frames that each Medabot stays when two of them burn at the same time

// The Medabot of the team whose life is shown: the one that gets a command, and while the Robattle goes on the one that
// acts or is hit in the close-up, or whose armor, Medaforce or head uses have just changed.
static int shown_bot(void) {
    static struct Shape {
        u8 armor[4], medaforce, uses;
    } last[TEAM];
    static bool unseen[TEAM]; // changed while another one was shown
    static int shown;
    static u32 since;
    bool command = touch_battle_commands() || gBattleWork.battleStarted == 0, changed[TEAM];
    int closeup = !gGameWork.inCloseup ? TEAM : gBattleWork.target < TEAM ? gBattleWork.target : gBattleWork.actor;
    int i, k, next = shown;

    for (i = 0; i < TEAM; i++) {
        const struct BattleBot *bot = &gBattleBots[i];
        struct Shape now = {.medaforce = bot->medaforceGauge, .uses = bot->parts[0].headUses};
        for (k = 0; k < 4; k++)
            now.armor[k] = bot->parts[k].armor;
        changed[i] = memcmp(&now, &last[i], sizeof(now)) != 0;
        unseen[i] = !command && (unseen[i] || changed[i]);
        last[i] = now;
    }
    if (command) {
        if (gBattleWork.commandBot < TEAM && gBattleBots[gBattleWork.commandBot].teamState)
            next = gBattleWork.commandBot;
    } else {
        unseen[shown] = false;
        if (changed[shown])
            since = gFrameCounter;
        else if (closeup < TEAM)
            next = closeup;
        for (i = 0; i < TEAM; i++)
            if (unseen[i] && !changed[shown] && (changed[i] || gFrameCounter - since >= TURN_TIME))
                next = i;
    }
    if (next != shown)
        since = gFrameCounter;
    unseen[next] = false;
    return shown = next;
}

static void draw_battle(void) {
    static const char *const parts[4] = {"Head", "R. Arm", "L. Arm", "Legs"};
    const struct BattleBot *bot = &gBattleBots[shown_bot()];
    enum BattlePanel panel = touch_battle_panel();
    char text[32];
    int i;

    ui_pattern(&gArt[ART_ITEM_3], gFrameCounter / 2, gFrameCounter / 2);
    ui_window(4, 4, 312, 98);
    ui_plate(0, 20, 12, 96, 23);
    ui_text_in(bot->medal.name, 20, 15, 96, ALIGN_CENTER, INK_DARK, -1);
    ui_label("Medaforce", 22, 38, 60, ALIGN_LEFT, INK_DARK, -1);
    sprintf(text, "%d/80", bot->medaforceGauge);
    ui_label(text, 56, 38, 58, ALIGN_RIGHT, INK_DARK, -1);
    draw_gauge(21, 56, 94, bot->medaforceGauge, 80, RGB(31, 14, 4));
    for (i = 0; i < 4; i++) {
        const struct BattlePart *p = &bot->parts[i];
        int y = 12 + i * 21;
        ui_label(parts[i], 130, y - 1, 40, ALIGN_LEFT, INK_DARK, -1);
        draw_gauge(170, y + 4, 84, p->armor, p->data[4], p->armor * 4 <= p->data[4] ? RGB(31, 6, 3) : RGB(6, 26, 4));
        sprintf(text, "%d/%d", p->armor, p->data[4]);
        ui_label(text, 256, y - 1, 44, ALIGN_RIGHT, INK_DARK, -1);
    }
    if (touch_battle_back()) {
        draw_label_button(touch_back_rect(), "Back", false);
        if (touch_pressed() == 6)
            draw_pressed(touch_back_rect());
    }
    if (panel == PANEL_PARTS || panel == PANEL_MEDAFORCE)
        draw_choices(bot, panel == PANEL_MEDAFORCE);
    else
        draw_commands(panel == PANEL_COMMANDS);
    if (touch_choice_open())
        draw_choice();
}

// ---- Scenes: the keys they use, as large buttons ---------------------------------------------------------------

static void draw_slots(void) {
    char text[32];
    int i;

    ui_label("Save slot", 0, 98, UI_W, ALIGN_CENTER, INK_LIGHT, RGB(0, 6, 2));
    for (i = 0; i < SAVE_SLOTS; i++) {
        const struct SaveInfo *info = save_info(i);
        struct Rect r = touch_slot_rect(i);
        bool open = i == gSaveSlot;
        draw_button(r, open);
        sprintf(text, "%d", i + 1);
        ui_label(text, r.x + 9, r.y + 8, 12, ALIGN_LEFT, button_ink(open), button_shadow(open));
        if (info->used) {
            ui_text_in(info->name, r.x + 20, r.y + 8, r.w - 28, ALIGN_CENTER, button_ink(open), button_shadow(open));
            sprintf(text, "%u:%02u", info->minutes / 60, info->minutes % 60);
        } else {
            strcpy(text, "Empty");
        }
        ui_label(text, r.x + 20, r.y + 27, r.w - 28, ALIGN_CENTER, button_ink(open), button_shadow(open));
    }
}

static void draw_scene(void) {
    const struct TouchButton *buttons;
    int count = touch_buttons(&buttons), i;

    ui_pattern(&gArt[ART_WATCH_3], gFrameCounter / 2, gFrameCounter / 2);
    if (touch_choice_open()) {
        draw_choice();
        return;
    }
    if (touch_save_slots())
        draw_slots();
    for (i = 0; i < count; i++) {
        draw_label_button(touch_scene_rect(i, count), buttons[i].label, count == 1);
        if (touch_pressed() == i)
            draw_pressed(touch_scene_rect(i, count));
    }
}

// ---- The game's own menu screens, enlarged to the bottom screen, over a strip of buttons --------------------

static inline u32 mix3(u32 a, u32 b, u32 of_a) { // of_a / 32 of colour a
    u32 x = (a | a << 16) & 0x03E07C1Fu, y = (b | b << 16) & 0x03E07C1Fu;
    x = ((x * of_a + y * (32 - of_a)) >> 5) & 0x03E07C1Fu;
    return (x | x >> 16) & 0x7FFF;
}

// 240x160 to 320x213: each 3 pixels become 4, the ones that straddle two source pixels mix them.
void ui_enlarge(const uint16_t *picture, int stride, int from, int to) {
    u16 rows[2][UI_W];
    int y, x, have = -1;

    for (y = from; y < to; y++) {
        int src = y * 3 / 4, i;
        static const u8 share[4] = {32, 11, 21, 32}; // of the first of the two source lines
        int first = src, phase = y & 3;
        const u16 *a = rows[0], *b = rows[1];
        u16 *out = gUi + y * UI_W;

        if (first != have) {
            for (i = 0; i < 2; i++) {
                const u16 *p = picture + (first + i > 159 ? 159 : first + i) * stride;
                u16 *r = rows[i];
                for (x = 0; x < 240; x += 3, p += 3, r += 4) {
                    r[0] = p[0];
                    r[1] = mix3(p[0], p[1], 11);
                    r[2] = mix3(p[1], p[2], 21);
                    r[3] = p[2];
                }
            }
            have = first;
        }
        for (x = 0; x < UI_W; x++)
            out[x] = share[phase] == 32 ? a[x] : mix3(a[x], b[x], share[phase]);
    }
}

static void draw_menu(void) {
    const struct TouchButton *buttons;
    int count = touch_buttons(&buttons), i;

    ui_fill(0, UI_MENU_H, UI_W, UI_H - UI_MENU_H, RGB(1, 4, 9));
    for (i = 0; i < count; i++) {
        struct Rect r = touch_strip_rect(i, count);
        bool lit = touch_choice_open() ? gGameWork.choiceCursor == i : buttons[i].key == A_BUTTON;
        draw_label_button(r, buttons[i].label, lit);
        if (touch_pressed() == i)
            draw_pressed(r);
    }
}

void ui_draw(enum Layout layout) {
    static int loaded;

    if (!loaded) {
        art_load();
        loaded = 1;
    }
    if (sMapArea != gFieldWork.area_id && area_loaded()) {
        sMapArea = gFieldWork.area_id;
        area_map_build();
    }
    switch (layout) {
    case LAYOUT_MENU:
        draw_menu();
        break;
    case LAYOUT_HOME:
        draw_home();
        break;
    case LAYOUT_BATTLE:
        draw_battle();
        break;
    case LAYOUT_SCENE:
        draw_scene();
        break;
    }
}
