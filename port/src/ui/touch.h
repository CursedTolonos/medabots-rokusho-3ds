// Touch input: turns the stylus into the buttons the current screen understands. A tap on a list entry first
// puts the game's own cursor next to it and then presses the direction key that leads there, so the game moves,
// redraws and plays its sound itself.
#ifndef GUARD_UI_TOUCH_H
#define GUARD_UI_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#include "port.h"

struct Rect {
    short x, y, w, h;
};

struct TouchButton {
    const char *label;
    uint16_t key;
};

#define TOUCH_BUTTONS 6

// Returns the GBA keys for this frame: the console's own buttons and what the stylus stands for.
uint16_t touch_update(const struct TouchState *touch, uint16_t buttons);
bool touch_changed(void);                              // the pressed button is not the one of the last frame

// What the drawing code needs to know.
int touch_buttons(const struct TouchButton **buttons); // the current screen's row of buttons
struct Rect touch_strip_rect(int i, int count);
struct Rect touch_scene_rect(int i, int count);
struct Rect touch_home_rect(int entry);
struct Rect touch_command_rect(int i);
struct Rect touch_part_rect(int i);
struct Rect touch_back_rect(void);
struct Rect touch_choice_rect(int i);
struct Rect touch_vehicle_rect(int i); // 4 = back
struct Rect touch_slot_rect(int i);
struct Rect touch_cancel_rect(void);
int touch_pressed(void);               // number of the pressed button of the current group, or -1

bool touch_save_slots(void);     // the title screen, where the save slot is chosen
bool touch_choice_open(void);    // a Yes / No question waits for an answer
bool touch_choice_shown(void);   // that, or it has just been answered and the game still closes it
bool touch_vehicle_menu(void);   // the Vehicle menu is open
bool touch_vehicle_message(void); // and says why a vehicle can't be used
bool touch_link_start(void);     // the talk before two consoles are linked
bool touch_field_busy(void);     // a script or message runs, so a tap means A
bool touch_battle_commands(void); // the command ring or one of its lists is open
enum BattlePanel { PANEL_IDLE, PANEL_COMMANDS, PANEL_PARTS, PANEL_MEDAFORCE } touch_battle_panel(void);
bool touch_battle_back(void); // the back button does something

extern const uint8_t gCommandOrder[6]; // command ring slot of each button

#endif
