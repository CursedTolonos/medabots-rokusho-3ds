// For tests of link play: loads the save, talks to the person in front of the player (one who offers link play) and
// then does what the plan says, one letter after the other. Two consoles run it at the same time, with the same letters;
// the one with the capital letter picks the entry of the link menu:
//   F just for fun, R real Robattle, P trade a part, M give a Medal, D disconnect and save
// Before them, I: over the internet. The codes go through test_own_code and test_friend_code, and this side enters the
// other one's with the buttons.
// Also: X break off the search once (before the link), S this console resets (a small s: the other one does).
// What happens goes to the log in a form that both consoles' logs can be compared.
#include "global.h"
#include "constants/game_states.h"
#include <stdio.h>
#include <string.h>

#include "../../port/include/port.h"
#include "../../port/src/link.h"
#include "../../port/src/ui/link_screen.h"

void test_log(const char *format, ...);
void test_own_code(const char *code);
bool test_friend_code(char *code, int size);

enum { A = 1, B = 2, SELECT = 4, START = 8, RIGHT = 0x10, LEFT = 0x20, UP = 0x40, DOWN = 0x80, RSIDE = 0x100 };

static char sPlan[32];
static int sAt, sWait, sTried, sLinked;
static u8 sStock[960], sMedalsBefore[30 * 64], sArmorBefore[24];
static bool sBusy, sMenuLeft;
static int sOver;
static u32 sFrames, sRandom = 1;

static bool sInternet;

void test_link_plan(const char *plan) {
    sInternet = plan[0] == 'I' || plan[0] == 'i';
    snprintf(sPlan, sizeof(sPlan), "%s", plan + sInternet);
}
bool test_link_over(void) { return sOver > 60; }

static int tap(int key) { return sFrames % 8 < 2 ? key : 0; }

// The screens before the link.
static int choose_way(void) {
    static char told[PLATFORM_CODE + 1];
    char friend[PLATFORM_CODE + 1];
    const char *typed = link_screen_typed();
    int at = link_screen_cursor(), n = strlen(typed), want;

    if (link_stage() == LINK_STAGE_WAY)
        return tap(at == sInternet ? A : at == 2 ? UP : RIGHT);
    if (link_stage() != LINK_STAGE_CODES || !platform_internet_code()[0])
        return 0;
    if (strcmp(told, platform_internet_code())) {
        strcpy(told, platform_internet_code());
        test_own_code(told);
    }
    if (sFrames % 8 == 0 && n < PLATFORM_CODE && !test_friend_code(friend, sizeof(friend)))
        return 0;
    if (n == PLATFORM_CODE)
        return at == LINK_CONNECT && link_screen_enabled(LINK_CONNECT) ? tap(A) : at < LINK_CONNECT ? tap(RIGHT) : 0;
    if (!test_friend_code(friend, sizeof(friend)))
        return 0;
    want = strchr(PLATFORM_CODE_LETTERS, friend[n]) - PLATFORM_CODE_LETTERS;
    return tap(at == want ? A : at / 8 < want / 8 ? DOWN : at / 8 > want / 8 ? UP : at < want ? RIGHT : LEFT);
}

static u32 random_below(u32 n) {
    sRandom = sRandom * 1103515245u + 12345u;
    return (sRandom >> 16) % n;
}

static void log_changes(void) {
    u32 i;
    for (i = 0; i < 480; i++)
        if (sStock[i * 2] != gMedapartInventory[i * 2])
            test_log("link: part %d of kind %d: %d -> %d\n", (int)(i % 120), (int)(i / 120), sStock[i * 2],
                     gMedapartInventory[i * 2]);
    for (i = 0; i < 30; i++) {
        const u8 *now = (const u8 *)&gMedals[i], *old = sMedalsBefore + i * 64;
        if ((now[0] ^ old[0]) & 0x80)
            test_log("link: Medal %d %s\n", (now[0] & 0x80) ? now[1] : old[1], (now[0] & 0x80) ? "received" : "given");
    }
}

static void log_battle(void) {
    u8 armor[24];
    int bot, part;
    for (bot = 0; bot < 6; bot++)
        for (part = 0; part < 4; part++)
            armor[bot * 4 + part] = gBattleBots[bot].teamState ? gBattleBots[bot].parts[part].armor : 0;
    if (!memcmp(armor, sArmorBefore, sizeof(armor)))
        return;
    memcpy(sArmorBefore, armor, sizeof(armor));
    // player 0's team first on both consoles
    test_log("battle: random %d armor", gGameWork.rngIndex);
    for (bot = 0; bot < 24; bot++)
        test_log(" %d", armor[(bot + gLinkPlayerId * 12) % 24]);
    test_log("\n");
}

// The directions that lead from one button to another in a block of them.
int test_way(int from, int to, int columns) {
    int x = to % columns - from % columns, y = to / columns - from / columns;
    return (x > 0 ? RIGHT : x < 0 ? LEFT : 0) | (y > 0 ? DOWN : y < 0 ? UP : 0);
}

static int fight(void) {
    struct BattleBot *bot = &gBattleBots[gBattleWork.commandBot];
    static int want;

    if (gGameState == MODE0_STATE_ROBATTLE && gGameSubState == 7) {
        want = random_below(3);
        while (want < 3 && !bot->parts[want].armor)
            want++;
        want = want < 3 ? want + 1 : 0;
        return tap(A);
    }
    if (gGameState == MODE0_STATE_ROBATTLE && gGameSubState == 0x12)
        return tap(gBattleWork.partCursor == want ? A : test_way((gBattleWork.partCursor + 3) % 4, (want + 3) % 4, 2));
    if (gGameState == MODE0_STATE_ROBATTLE)
        return 0;
    return tap(A); // messages
}

static int pick_team(void) {
    static const u8 keys[4] = {DOWN, RIGHT, UP, LEFT};
    if (gGameSubState != 2)
        return 0;
    if (gBattleWork.teamPicks[2] || (gBattleWork.teamPicks[0] && sTried > 120))
        return tap(START);
    sTried += sFrames % 8 == 0;
    return tap(sFrames / 8 % 2 ? A : keys[random_below(4)]);
}

static int trade_part(void) {
    if (gGameSubState == 0x41)
        return tap(gGameWork.tradeChoice == 1 ? A : DOWN);
    if (gGameSubState != 4)
        return 0;
    if (sTried < 20 + gLinkPlayerId * 7) { // not the same part on both sides
        if (sFrames % 8 == 0)
            sTried++;
        return tap(DOWN);
    }
    return tap(gMedapartInventory[gGameWork.partSlot * 240 + gGameWork.shownId * 2] >
                       gMedapartInventory[gGameWork.partSlot * 240 + gGameWork.shownId * 2 + 1]
                   ? A
                   : DOWN);
}

static int give_medal(void) {
    static bool refused;
    if (gGameSubState == 0x61)
        return tap(gGameWork.tradeChoice == 1 ? A : DOWN);
    if (gGameSubState >= 0x64) { // the other player has this one, or it is in a Medabot
        refused = true;
        sWait = 0;
        return tap(A);
    }
    if (gGameSubState != 2 || ++sWait < 16)
        return 0;
    if (sTried >= 30) // none will do
        return tap(B);
    if (!refused)
        return tap(A);
    if (sWait == 20) {
        refused = false;
        sTried++;
        sWait = 0;
    }
    return sWait == 16 || sWait == 17 ? DOWN : 0;
}

int test_link_frame(void) {
    static const char letters[] = "FRPMD";
    char step = sPlan[sAt], *row;

    sFrames++;
    sOver += sOver > 0;
    if (sOver || (!step && !sBusy))
        return 0;
    if (gGameMode == GAME_MODE_SCENE) {
        if (sLinked && (step == 'S' || step == 's')) {
            test_log("link: reset, %s\n", step == 'S' ? "by this console" : "by the other one");
            sAt++;
            sBusy = sMenuLeft = false;
            sLinked = sWait = 0;
            sFrames = 0;
            return 0;
        }
        if (sLinked) {
            test_log("link: %s after %s\n", step == 'D' || step == 'd' ? "left" : "BROKEN", sPlan);
            sOver = 1;
            return 0;
        }
        return sFrames > 600 && sFrames % 30 < 2 ? START : 0;
    }
    if (!sLinked) {
        if (gGameMode == GAME_MODE_MENU && gGameState == MODE2_STATE_LINK_MENU) {
            sLinked = 1;
            sAt += step == 'X' || step == 'x'; // found before it was broken off
            test_log("link: menu, player %d\n", gLinkPlayerId);
            memcpy(sStock, gMedapartInventory, sizeof(sStock));
            memcpy(sMedalsBefore, gMedals, sizeof(sMedalsBefore));
        } else if (gGameWork.choiceState == 6 && gGameWork.choiceCursor) {
            return tap(UP);
        } else if (gGameMode == GAME_MODE_MENU && gGameState == MODE2_STATE_LINK_START && gGameSubState == 5) {
            if ((step == 'X' || step == 'x') && ++sWait > 300) {
                test_log("link: breaks the search off\n");
                sWait = 0;
                sAt++;
                return B;
            }
            return choose_way();
        } else {
            return sFrames % 30 < 2 ? A : 0;
        }
    }
    if (gGameMode == GAME_MODE_MENU && gGameState == MODE2_STATE_LINK_MENU) {
        if (sBusy && sMenuLeft) { // back from it
            log_changes();
            memcpy(sStock, gMedapartInventory, sizeof(sStock));
            memcpy(sMedalsBefore, gMedals, sizeof(sMedalsBefore));
            if (step == 'F' || step == 'f' || step == 'R' || step == 'r')
                test_log("link: Robattle %s\n", gGameWork.battleResult == 1 ? "won" : "lost");
            test_log("link: did %c\n", step & ~0x20);
            step = sPlan[++sAt];
            sBusy = sMenuLeft = false;
            sWait = 0;
        }
        if (gGameWork.choiceState == 6) // save?
            return tap(gGameWork.choiceCursor ? UP : A);
        if (gGameSubState != 3 || ++sWait < 40)
            return 0;
        if (step == 'S') // not A alone: that would pick something
            return sWait < 43 ? B | SELECT : A | B | SELECT | START;
        if (step == 's')
            return 0;
        sBusy = true;
        sTried = 0;
        row = strchr(letters, step);
        if (!step || !row)
            return 0;
        return tap(gMenuWork->cursor == row - letters ? A : DOWN);
    }
    sMenuLeft = true;
    if (gGameMode == GAME_MODE_MENU_BATTLE) {
        switch (gGameState) {
        case MODE0_STATE_MEDABOTS:
            return pick_team();
        case MODE0_STATE_MEDAPARTS:
            return trade_part();
        case MODE0_STATE_MEDALS:
            return give_medal();
        case MODE0_STATE_ROBATTLE:
        case MODE0_STATE_ACTION_PHASE:
        case MODE0_STATE_ACTION_SCRIPT:
            log_battle();
            return fight();
        }
    }
    return tap(A);
}
