// The pause menu. The game's own (mode 0 states 1 and 2, drawn over the field) is replaced by the buttons of the
// bottom screen: a tap opens a screen directly, B moves the buttons' cursor with the D-pad.
#ifndef GUARD_HOME_MENU_H
#define GUARD_HOME_MENU_H

#include <stdbool.h>

enum HomeEntry {
    HOME_MEDABOTS,
    HOME_MEDALS,
    HOME_MEDAPARTS,
    HOME_ITEM,
    HOME_TOWN_MAP,
    HOME_VEHICLE,
    HOME_SAVE,
    HOME_ENTRIES
};

bool home_entry_enabled(int entry);
int home_menu_cursor(void);      // the highlighted entry, or -1 while the player walks
void home_menu_request(int entry); // a button was tapped

// Called by the game code.
bool home_menu_requested(void); // field_walk_update: open the menu as if B had been pressed
void home_menu_update(void);    // field_menu_update
void home_menu_from_watch(void); // medawatch_menu_update
bool home_menu_map_closed(void); // town_map_fade_out_exit; true if the map was opened from the buttons

#endif
