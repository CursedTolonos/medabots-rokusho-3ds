// For remote play (remote.c): presses the buttons of a whole Robattle, choosing the commands by itself. How freely
// it chooses depends on the seed, so different seeds fight different Robattles; a list of commands to begin with can
// be given.
#include "global.h"
#include "fighter.h"

enum { ST_RING = 7, ST_PARTS = 0x12, ST_MEDAFORCE = 0x1A, FIRST_MEDAFORCE = 11 };

static struct Fight *sFight;
static u8 sTaste[3][6]; // of this Robattle: how much each Medabot likes each command
static u32 sSeed, sLevel, sGiven, sHold, sRest, sKey, sPhase, sWaited, sTap, sFrames;

static u32 next_random(void) {
    sSeed ^= sSeed << 13;
    sSeed ^= sSeed >> 17;
    sSeed ^= sSeed << 5;
    return sSeed;
}

void fighter_start(struct Fight *fight, int seed) {
    sFight = fight;
    sGiven = fight->count;
    fight->count = 0;
    sLevel = seed == 0 ? 0 : 1 + seed % 4;
    sSeed = 0x9E3779B9u * (seed + 1) | 1;
    for (int i = 0; i < 18; i++)
        sTaste[i / 6][i % 6] = seed ? next_random() % (seed % 3 * 30 + 1) : 0;
    sHold = sRest = sPhase = sWaited = sTap = sFrames = 0;
}

static int choose(void) {
    struct BattleBot *bot = &gBattleBots[gBattleWork.commandBot];
    int options[6], n = 0, i, best = 0, value = -1;

    for (i = 0; i < 3; i++) {
        int power = bot->parts[i].data[6] + (i == 0 ? 0 : 5) + 1 + sTaste[gBattleWork.commandBot][i];
        if (bot->parts[i].armor == 0 || (i == 0 && bot->parts[0].headUses == 0))
            continue;
        options[n++] = i + 1;
        if (power > value) {
            value = power;
            best = i + 1;
        }
    }
    if (bot->medaforceGauge == 0x50 && !gBattleWork.medaforceBlocked) {
        static const u8 levels[3] = {10, 30, 60};
        for (i = 0; i < 3; i++)
            if (bot->medal.level >= levels[i])
                options[n++] = FIRST_MEDAFORCE + i;
            else
                break;
        if (i)
            best = FIRST_MEDAFORCE + (sLevel ? sTaste[gBattleWork.commandBot][3] % i : i - 1);
    }
    if (n && sLevel && next_random() % 100 < 15 * sLevel)
        return options[next_random() % n];
    return best;
}

static u32 press(u32 key, u32 hold, u32 rest) {
    sKey = key;
    sHold = hold - 1;
    sRest = rest;
    return key;
}

// A won Robattle is worth more than 10000, the quicker the better; a lost one less than 0: the armor
// the opponents have left, that of their leader's head counts most (without it they lose).
static int fight_value(void) {
    int side[2] = {0, 0}, i, k;
    for (i = 0; i < 6; i++)
        if (gBattleBots[i].present == 1 && gBattleBots[i].parts[0].armor)
            for (k = 0; k < 4; k++)
                side[i / 3] += gBattleBots[i].parts[k].armor;
    if (gGameWork.battleResult != 1)
        return -side[1] - 4 * gBattleBots[3].parts[0].armor;
    return 10001 + (sFrames < 40000 ? (40000 - sFrames) / 8 : 0) + side[0];
}

int test_way(int from, int to, int columns);

// The buttons for the next frame; false when the Robattle is over or got stuck.
bool fighter_keys(u32 *keys) {
    static const u8 places[6] = {0, 1, 5, 2, 3, 4}; // of the commands on the bottom screen
    u32 sub = gGameSubState;
    int command, cursor;

    *keys = 0;
    sFrames++;
    if (gGameMode != GAME_MODE_MENU_BATTLE || gGameState == 6) {
        sFight->value = fight_value();
        return false;
    }
    if (++sWaited > 20000 || sFight->count >= FIGHT_COMMANDS) {
        sFight->value = FIGHT_STUCK;
        return false;
    }
    if (sHold) {
        sHold--;
        *keys = sKey;
        return true;
    }
    if (sRest) {
        sRest--;
        return true;
    }
    if (gGameState != 7) {
        *keys = sTap++ % 6 < 2 ? A_BUTTON : 0;
        return true;
    }
    if (sPhase == 2 && sub != ST_PARTS && sub != ST_MEDAFORCE)
        sPhase = 0;
    if (sub == ST_RING && sPhase == 0) {
        if (sFight->count >= sGiven)
            sFight->commands[sFight->count] = choose();
        sFight->count++;
        sPhase = 1;
        sWaited = 0;
    }
    if (sPhase == 0)
        return true;
    command = sFight->commands[sFight->count - 1];
    if (sub == ST_RING) {
        if (!gBattleWork.ringTurning)
            *keys = gBattleWork.ringSlot != command / 10 ? press(test_way(places[gBattleWork.ringSlot], places[command / 10], 3), 1, 1) : press(A_BUTTON, 2, 2);
    } else if (sub == ST_PARTS || sub == ST_MEDAFORCE) {
        sPhase = 2;
        cursor = command % 10;
        if (sWaited > 600) {
            sFight->value = FIGHT_STUCK;
            return false;
        }
        *keys = gBattleWork.partCursor != cursor ? press(test_way((gBattleWork.partCursor + 3) % 4, (cursor + 3) % 4, 2), 2, 2) : press(A_BUTTON, 2, 2);
    }
    return true;
}
