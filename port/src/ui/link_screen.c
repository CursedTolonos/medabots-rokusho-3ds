#include "global.h"

#include <string.h>

#include "../link.h"
#include "link_screen.h"

#define REPEAT_AFTER 20 // frames
#define REPEAT_EVERY 6

static enum LinkStage sStage; // the one the cursor belongs to
static int sCursor, sPressed = -1;
static char sTyped[PLATFORM_CODE + 1]; // stays for the next time
static char sTold[PLATFORM_CODE + 1];  // the own code as it was shown first
static bool sChanged, sSwallow, sReady;
static const char *sMessage = "";
static u16 sBefore;
static int sHeldFor;

static bool inside(struct Rect r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

bool link_screen_open(void) { return touch_link_start() && link_stage() != LINK_STAGE_NONE; }
bool link_screen_full(void) {
    return link_screen_open() &&
           (link_stage() == LINK_STAGE_CODES || (link_stage() == LINK_STAGE_LOOKING && link_way() == LINK_INTERNET));
}

int link_screen_items(void) {
    enum LinkStage stage = link_stage();
    return stage == LINK_STAGE_WAY ? 3 : stage == LINK_STAGE_CODES ? LINK_CODE_ITEMS : 1;
}

struct Rect link_screen_rect(int i) {
    switch (link_stage()) {
    case LINK_STAGE_WAY:
        return i < 2 ? (struct Rect){40 + i * 124, 72, 116, 48} : touch_cancel_rect();
    case LINK_STAGE_CODES:
        if (i < LINK_KEYS)
            return (struct Rect){5 + i % 8 * 39, 85 + i / 8 * 28, 37, 26};
        return (struct Rect){5 + (i - LINK_KEYS) * 104, 203, 102, 32};
    default:
        return touch_cancel_rect();
    }
}

int link_screen_cursor(void) { return sCursor; }
int link_screen_pressed(void) { return sPressed; }
const char *link_screen_typed(void) { return sTyped; }

static bool complete(void) { return strlen(sTyped) == PLATFORM_CODE; }

bool link_screen_enabled(int i) {
    if (link_stage() != LINK_STAGE_CODES || i == LINK_BACK)
        return true;
    if (i == LINK_DELETE)
        return sTyped[0] != 0;
    if (i == LINK_CONNECT)
        return sReady;
    return !complete();
}

const char *link_screen_message(void) { return sMessage; }

static const char *message(void) {
    enum PlatformInternet state = platform_internet_state();

    sReady = false;
    if (state == PLATFORM_INTERNET_NONE)
        return "No internet. Check the console's Wi-Fi.";
    if (state == PLATFORM_INTERNET_ASKING)
        return "Getting your code...";
    if (state == PLATFORM_INTERNET_SILENT)
        return "Still no answer from the internet...";
    if (sChanged)
        return "Your code is a new one. Tell it again.";
    if (!complete())
        return "Tell your friend your code and enter theirs.";
    switch (platform_internet_friend(sTyped)) {
    case PLATFORM_FRIEND_WRONG:
        return "Something in your friend's code is wrong.";
    case PLATFORM_FRIEND_OWN:
        return "That is your own code.";
    default:
        sReady = true;
        return "Now both of you choose Connect.";
    }
}

static u16 choose(int i) {
    int n = strlen(sTyped);

    if (!link_screen_enabled(i)) {
        play_sound_effect(6);
        return 0;
    }
    switch (link_stage()) {
    case LINK_STAGE_WAY:
        if (i == 2)
            return B_BUTTON;
        play_sound_effect(2);
        link_choose(i == 0 ? LINK_NEARBY : LINK_INTERNET);
        break;
    case LINK_STAGE_CODES:
        if (i < LINK_KEYS) {
            play_sound_effect(1);
            sTyped[n] = PLATFORM_CODE_LETTERS[i];
            sTyped[n + 1] = 0;
            sChanged = false;
            if (complete())
                sCursor = LINK_CONNECT;
        } else if (i == LINK_DELETE) {
            play_sound_effect(1);
            sTyped[n - 1] = 0;
            sReady = false;
        } else if (i == LINK_CONNECT) {
            play_sound_effect(2);
            link_connect();
        } else {
            play_sound_effect(5);
            link_choose_again();
        }
        break;
    default:
        if (link_way() == LINK_NEARBY)
            return B_BUTTON;
        play_sound_effect(5);
        link_choose(LINK_INTERNET); // back to the codes
    }
    return 0;
}

static void move(u16 key) {
    int c = sCursor;

    if (link_stage() == LINK_STAGE_WAY) {
        if (key & (DPAD_LEFT | DPAD_RIGHT))
            c = c == 0 ? 1 : 0;
        else
            c = c == 2 ? 0 : 2;
    } else if (link_stage() == LINK_STAGE_CODES) {
        bool low = c >= LINK_KEYS;
        if (key & DPAD_LEFT)
            c = low ? LINK_KEYS + (c - LINK_KEYS + 2) % 3 : (c & ~7) | ((c - 1) & 7);
        else if (key & DPAD_RIGHT)
            c = low ? LINK_KEYS + (c - LINK_KEYS + 1) % 3 : (c & ~7) | ((c + 1) & 7);
        else if (key & DPAD_UP)
            c = low ? 24 + (c - LINK_KEYS) * 3 : c < 8 ? LINK_KEYS + c * 3 / 8 : c - 8;
        else
            c = low ? (c - LINK_KEYS) * 3 : c >= 24 ? LINK_KEYS + (c - 24) * 3 / 8 : c + 8;
    }
    if (c != sCursor)
        play_sound_effect(1);
    sCursor = c;
}

u16 link_screen_input(const struct TouchState *touch, bool tapped, u16 buttons) {
    u16 fresh = buttons & ~sBefore, pad = buttons & (DPAD_LEFT | DPAD_RIGHT | DPAD_UP | DPAD_DOWN);
    int i;

    sBefore = buttons;
    if (!link_screen_open()) {
        // A button that is still held from the last choice is not one for the game.
        sSwallow = sSwallow && buttons;
        sStage = LINK_STAGE_NONE;
        sPressed = -1;
        sChanged = false;
        sTold[0] = 0;
        return sSwallow ? 0 : buttons;
    }
    if (!sSwallow) { // it has just opened, maybe with a button held
        sSwallow = true;
        fresh = 0;
    }
    if (sStage != link_stage()) {
        sStage = link_stage();
        sCursor = sStage == LINK_STAGE_WAY ? link_way() == LINK_INTERNET : sStage == LINK_STAGE_CODES && complete() ? LINK_CONNECT : 0;
        sPressed = -1;
        fresh = 0;
        tapped = false;
    }
    if (sStage == LINK_STAGE_CODES && platform_internet_code()[0] && strcmp(sTold, platform_internet_code())) {
        sChanged = sTold[0] != 0;
        strcpy(sTold, platform_internet_code());
    }
    if (sStage == LINK_STAGE_CODES)
        sMessage = message();
    if (!touch->down)
        sPressed = -1;
    if (tapped)
        for (i = 0; i < link_screen_items(); i++)
            if (inside(link_screen_rect(i), touch->x, touch->y)) {
                sPressed = i;
                sCursor = i;
                return choose(i);
            }
    sHeldFor = pad && !(fresh & pad) ? sHeldFor + 1 : 0;
    if (sHeldFor >= REPEAT_AFTER && (sHeldFor - REPEAT_AFTER) % REPEAT_EVERY == 0)
        fresh |= pad;
    if (fresh & pad)
        move(fresh & pad);
    if (fresh & A_BUTTON)
        return choose(sCursor);
    if (fresh & B_BUTTON)
        return choose(sStage == LINK_STAGE_WAY ? 2 : sStage == LINK_STAGE_CODES ? sTyped[0] ? LINK_DELETE : LINK_BACK : 0);
    if ((fresh & START_BUTTON) && sStage == LINK_STAGE_CODES)
        return choose(LINK_CONNECT);
    return 0;
}
