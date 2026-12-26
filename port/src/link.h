// Link play over the platform's connection instead of the link cable, for game/src/link/serial.c.
#ifndef GUARD_LINK_H
#define GUARD_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "port.h"

enum LinkSearch { LINK_SEARCHING, LINK_READY, LINK_FAILED };
// What link_search waits for: the player's choice of the way, the two codes, or the other console.
enum LinkStage { LINK_STAGE_NONE, LINK_STAGE_WAY, LINK_STAGE_CODES, LINK_STAGE_LOOKING };

// Looks for the other console, or goes on looking. Once it says LINK_READY both games run in step.
enum LinkSearch link_search(void);
enum LinkStage link_stage(void);
enum LinkWay link_way(void);        // the one chosen last
void link_choose(enum LinkWay way); // nearby: looks for the other console; internet: asks for the codes
void link_choose_again(void);
void link_connect(void);            // the codes are there
unsigned link_looking(void);        // for how many milliseconds
int link_player(void);  // 0 or 1
bool link_active(void); // the other console is there
bool link_unavailable(void); // the last search failed because the console has no wireless, or it is off
void link_close(void);

// What the other game sends is used to look things up in tables and may come from anywhere on the internet. These say
// whether it can be real (link_check.c); if not, link_refuse ends the link and the game shows its error screen.
struct MedalData;
bool link_medal_fine(const struct MedalData *medal);
bool link_team_fine(void);            // the Medabots that have arrived in gBattleBots[3] to [5]
bool link_command_fine(unsigned command);
void link_clean_name(uint8_t *name, int size); // name[size - 1] becomes the end at the latest
void link_refuse(void);

// One packet of 4 bytes per frame and player. link_receive waits for the other console's packet and puts it and the
// own one of the same frame into recv[0] and recv[1]; false when there is none: the first frames, or the link is lost.
void link_send(const void *packet);
bool link_receive(uint32_t *recv);

#endif
