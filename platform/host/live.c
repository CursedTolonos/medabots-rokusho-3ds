// -l 1: is the bottom screen up to date? In a Robattle it reads names, bars and numbers from the finished picture,
// compares them with the game's memory and counts how many frames pass until a change can be seen. In the field it
// compares the area map with a freshly drawn one.
#include "global.h"

#include <stdio.h>
#include <string.h>

#include "../../port/src/ui/area_map.h"
#include "../../port/src/ui/canvas.h"
#include "../../port/src/ui/screen.h"
#include "live.h"

#define TEAM 3
#define EPISODE 30 // changes of one Medabot less than this many frames apart belong together

static const u16 *sBottom;

static u16 pixel(int x, int y) { return sBottom[x * UI_H + UI_H - 1 - y]; }
static u16 rgb565(u32 c) { return (c & 31) << 11 | (c & 0x3E0) << 1 | ((c >> 4) & 0x20) | ((c >> 10) & 31); }

// Whether exactly this text is there, in dark ink.
static bool text_there(const u8 *text, int x, int y, int w, int align) {
    static u16 kept[16][UI_W];
    bool same = true;
    int i, j;

    for (j = 0; j < 16; j++) {
        memcpy(kept[j], gUi + j * UI_W, w * 2);
        memset(gUi + j * UI_W, 0, w * 2);
    }
    ui_everywhere();
    ui_text_in(text, 0, 0, w, align, INK_DARK, -1);
    for (j = 0; j < 16; j++) {
        for (i = 0; i < w; i++)
            same &= (gUi[j * UI_W + i] == INK_DARK) == (pixel(x + i, y + j) == rgb565(INK_DARK));
        memcpy(gUi + j * UI_W, kept[j], w * 2);
    }
    return same;
}

static bool gauge_there(int x, int y, int w, int value, int max) {
    int fill = 0;
    while (fill < w - 2 && pixel(x + 1 + fill, y + 4) != rgb565(RGB(9, 9, 13)))
        fill++;
    return fill == (max ? (w - 2) * value / max : 0);
}

static bool shows(int bot) {
    const struct BattleBot *b = &gBattleBots[bot];
    char text[16];
    int i;

    for (i = 0; i < 4; i++)
        if (!gauge_there(170, 16 + i * 21, 84, b->parts[i].armor, b->parts[i].data[4]))
            return false;
    if (!gauge_there(21, 56, 94, b->medaforceGauge, 80) || !text_there(b->medal.name, 20, 15, 96, ALIGN_CENTER))
        return false;
    for (i = 0; i < 4; i++) {
        sprintf(text, "%d/%d", b->parts[i].armor, b->parts[i].data[4]);
        if (!text_there(ui_encode(text), 256, 11 + i * 21, 44, ALIGN_RIGHT))
            return false;
    }
    sprintf(text, "%d/80", b->medaforceGauge);
    return text_there(ui_encode(text), 80, 38, 34, ALIGN_RIGHT); // right of the word before it
}

static struct Watch {
    u8 armor[4], medaforce;
    int from, last, late; // the changes that belong together: first and last frame, longest wait so far
    int waiting;          // since when a change has not been seen, -1 = none
    bool open, life;
} sWatch[TEAM];

static const char *const sKinds[2] = {"Medaforce", "part life"};
static const int sLimits[5] = {1, 10, 60, 300, 1 << 30};
static int sCounts[2][6], sWorst[2], sBattles, sMatches, sFrames, sSwitches, sShort;
static int sMapChecks, sMapMoving, sMapOld, sMapWorst;
static bool sInBattle;

static void close_episode(int bot, bool never) {
    struct Watch *w = &sWatch[bot];
    int i = 0;
    if (!w->open)
        return;
    if (never)
        i = 5;
    else
        while (w->late > sLimits[i])
            i++;
    sCounts[w->life][i]++;
    if (!never && w->late > sWorst[w->life])
        sWorst[w->life] = w->late;
    if (i > 1)
        printf("live %d: %s of Medabot %d changed, %s %d\n", w->from, sKinds[w->life], bot, never ? "not seen before the end," : "seen after", w->late);
    w->open = w->life = false;
    w->late = 0;
}

static void battle_frame(int frame) {
    static int shown = -1, since;
    int i, now = -1;

    if (!sInBattle) {
        sBattles++;
        shown = -1;
    }
    for (i = 0; i < TEAM; i++) {
        struct Watch *w = &sWatch[i];
        const struct BattleBot *b = &gBattleBots[i];
        bool life = false, changed = false, there;
        int k;

        for (k = 0; k < 4; k++) {
            life |= w->armor[k] != b->parts[k].armor;
            w->armor[k] = b->parts[k].armor;
        }
        changed = life || w->medaforce != b->medaforceGauge;
        w->medaforce = b->medaforceGauge;
        if (!sInBattle || !gBattleWork.battleStarted) { // the Medabots are put together before the first command
            *w = (struct Watch){.waiting = -1, .medaforce = w->medaforce, .armor = {w->armor[0], w->armor[1], w->armor[2], w->armor[3]}};
            changed = false;
        }
        if (!b->parts[0].data[4])
            continue; // no Medabot in this place
        if (w->open && w->waiting < 0 && frame - w->last > EPISODE)
            close_episode(i, false);
        if (changed) {
            if (!w->open) {
                w->open = true;
                w->from = frame;
            }
            w->last = frame;
            w->life |= life;
            if (w->waiting < 0)
                w->waiting = frame;
        }
        there = shows(i);
        if (there && (now < 0 || i == shown))
            now = i;
        if (w->waiting >= 0) {
            if (frame - w->waiting > w->late)
                w->late = frame - w->waiting;
            if (there)
                w->waiting = -1;
        }
    }
    sFrames++;
    sMatches += now >= 0;
    if (now >= 0 && now != shown) {
        if (shown >= 0) {
            sSwitches++;
            sShort += frame - since < 30;
        }
        shown = now;
        since = frame;
    }
    sInBattle = true;
}

// Returns whether the map is out of date. The first look only says so, the second one (4 frames later) counts it.
static bool map_frame(int frame, bool again) {
    static u16 kept[AREA_MAP_SIZE * AREA_MAP_SIZE];
    int i, w = gAreaMapW, h = gAreaMapH, differ = 0;

    memcpy(kept, gAreaMap, sizeof(kept));
    area_map_build();
    for (i = 0; i < AREA_MAP_SIZE * AREA_MAP_SIZE; i++)
        if (i % AREA_MAP_SIZE < gAreaMapW && i / AREA_MAP_SIZE < gAreaMapH)
            differ += kept[i] != gAreaMap[i];
    differ += (w != gAreaMapW || h != gAreaMapH) * 1000000;
    memcpy(gAreaMap, kept, sizeof(kept));
    gAreaMapW = w;
    gAreaMapH = h;
    if (differ >= 1000000 && !again)
        return true; // a room change has just ended
    sMapChecks++;
    if (differ && gFieldWork.bg_anim_enabled && gAreaTileAnims[gFieldWork.area_id][2]) {
        sMapMoving++; // water, lava: the map shows them standing still
    } else if (differ) {
        static int last = -1;
        sMapOld++;
        if (differ > sMapWorst)
            sMapWorst = differ;
        if (last != gFieldWork.area_id)
            printf("live %d: area %d, %d points of the map have changed\n", frame, gFieldWork.area_id, differ);
        last = gFieldWork.area_id;
        return true;
    }
    return false;
}

static bool battle_moves(int frame) {
    int i, k;
    for (i = 0; i < TEAM; i++) {
        const struct Watch *w = &sWatch[i];
        if (w->open || w->medaforce != gBattleBots[i].medaforceGauge)
            return true;
        for (k = 0; k < 4; k++)
            if (w->armor[k] != gBattleBots[i].parts[k].armor)
                return true;
    }
    return !sInBattle;
}

// The bottom screen is drawn every second time, so two pictures in a row are needed.
bool live_draws(int frame) {
    if (screen_layout() == LAYOUT_BATTLE && (frame % 8 < 2 || battle_moves(frame)))
        return true;
    return frame % 64 <= 4 || frame % 64 >= 60;
}

static int sLate; // looks that had to be repeated
static int sHomeChecks, sHomeWrong[4]; // money, play time, names, the player's place on the map

static bool marker_there(void) {
    int px = gFieldWork.player_x / 2, py = gFieldWork.player_y / 2, w = 182, h = 136, left, top, i, j;
    left = gAreaMapW <= w ? (gAreaMapW - w) / 2 : px - w / 2 < 0 ? 0 : px - w / 2 > gAreaMapW - w ? gAreaMapW - w : px - w / 2;
    top = gAreaMapH <= h ? (gAreaMapH - h) / 2 : py - h / 2 < 0 ? 0 : py - h / 2 > gAreaMapH - h ? gAreaMapH - h : py - h / 2;
    for (j = -2; j <= 2; j++)
        for (i = -2; i <= 2; i++)
            if (pixel(15 + px - left + i, 12 + py - top + j) == rgb565(RGB(31, 6, 3)))
                return true;
    return false;
}

static bool home_frame(int frame, bool again) {
    char text[32];
    bool wrong[4] = {false};
    int i;

    sprintf(text, "$%u.%02u", (unsigned)(gPlayerRecord.money / 100), (unsigned)(gPlayerRecord.money % 100));
    wrong[0] = !text_there(ui_encode(text), 14, 210, 78, ALIGN_RIGHT);
    sprintf(text, "%u:%02u", (unsigned)(gPlayerRecord.playTime / 216000), (unsigned)(gPlayerRecord.playTime / 3600 % 60));
    wrong[1] = !text_there(ui_encode(text), 117, 210, 78, ALIGN_RIGHT);
    for (i = 0; i < TEAM; i++)
        if (gTeamSlots[i].state == 3 && find_medal_slot_by_id(gTeamSlots[i].medal))
            wrong[2] |= !text_there(gMedals[find_medal_slot_by_id(gTeamSlots[i].medal) - 1].name, 6 + i * 68, 164, 64, ALIGN_CENTER);
    wrong[3] = !marker_there();
    if (!again && (wrong[0] || wrong[1] || wrong[2] || wrong[3]))
        return true;
    sHomeChecks++;
    for (i = 0; i < 4; i++)
        if (wrong[i] && sHomeWrong[i]++ < 5)
            printf("live %d: area %d, %s is not right\n", frame, gFieldWork.area_id,
                   ((const char *const[]){"money", "play time", "a name", "the place on the map"})[i]);
    return false;
}

void live_frame(int frame, const uint16_t *bottom) {
    enum Layout layout = screen_layout();
    int i;

    sBottom = bottom;
    if (layout == LAYOUT_BATTLE) {
        if (frame % 8 == 1 || battle_moves(frame))
            battle_frame(frame);
    } else if (sInBattle && !(gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_ROBATTLE)) {
        for (i = 0; i < TEAM; i++)
            close_episode(i, sWatch[i].waiting >= 0);
        sInBattle = false;
    }
    // A picture shows what was there one or two frames ago: what is wrong right after a room change, or while the clock
    // turns over, has to be right 4 frames later.
    if (gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD && gGameSubState == 5 && !gFieldWork.script_running) {
        static bool mapAgain, homeAgain;
        if (frame % 64 == 0) {
            mapAgain = map_frame(frame, false);
            homeAgain = home_frame(frame, false);
        } else if (frame % 64 == 4) {
            sLate += mapAgain || homeAgain;
            if (mapAgain)
                map_frame(frame, true);
            if (homeAgain)
                home_frame(frame, true);
            mapAgain = homeAgain = false;
        }
    }
}

void live_report(void) {
    int k;
    printf("live looked again after 4 frames: %d\n", sLate);
    for (k = 1; k >= 0; k--)
        printf("live total %s: %d at once, %d in 10 frames, %d in 60, %d in 300, %d later, %d never, worst %d\n", sKinds[k],
               sCounts[k][0], sCounts[k][1], sCounts[k][2], sCounts[k][3], sCounts[k][4], sCounts[k][5], sWorst[k]);
    printf("live total Robattles %d, frames %d, readable %d, panel changes %d, shorter than 30 frames %d\n", sBattles, sFrames,
           sMatches, sSwitches, sShort);
    printf("live total home %d, money wrong %d, time wrong %d, names wrong %d, place wrong %d\n", sHomeChecks, sHomeWrong[0],
           sHomeWrong[1], sHomeWrong[2], sHomeWrong[3]);
    printf("live total maps %d, with moving water or lights %d, out of date %d, worst %d points\n", sMapChecks, sMapMoving, sMapOld, sMapWorst);
}
