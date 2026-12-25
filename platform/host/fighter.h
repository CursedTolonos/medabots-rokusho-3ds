// Presses the buttons of a whole Robattle, see fighter.c.
#ifndef GUARD_FIGHTER_H
#define GUARD_FIGHTER_H

#include <stdbool.h>

#define FIGHT_COMMANDS 300
#define FIGHT_STUCK -100000

struct Fight {
    int value;                          // above 10000 for a won Robattle, see fighter.c
    int count;                          // commands given (before fighter_start: how many of them are fixed)
    unsigned char commands[FIGHT_COMMANDS]; // 1-3 head, right arm, left arm, 11-13 Medaforce
};

void fighter_start(struct Fight *fight, int seed);
bool fighter_keys(unsigned int *keys);

#endif
