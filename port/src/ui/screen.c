#include "global.h"

#include <string.h>

#include "canvas.h"
#include "port.h"
#include "ppu.h"
#include "screen.h"
#include "touch.h"
#include "ui.h"

#define WIDE 268 // columns of the field that fill the top screen
#define VIEW_STRIDE 272

// The top screen's recent pictures: a menu that opens after a fade to black keeps the last one from before it.
#define KEPT 4
#define KEEP_EVERY 16

static u16 sView[VIEW_STRIDE * GBA_HEIGHT] __attribute__((aligned(4)));
static int sViewWidth;
static struct {
    u16 px[VIEW_STRIDE * GBA_HEIGHT] __attribute__((aligned(4)));
    int width; // 0 = unused
} sKept[KEPT];
static int sKeptNext, sKeptTimer;
static enum Layout sLayout = LAYOUT_SCENE;

enum Layout screen_layout(void) {
    switch (gGameMode) {
    case GAME_MODE_FIELD:
        return LAYOUT_HOME;
    case GAME_MODE_MENU_BATTLE:
        switch (gGameState) {
        case MODE0_STATE_FIELD_MENU:
        case MODE0_STATE_MEDAWATCH:
            return LAYOUT_HOME;
        case MODE0_STATE_MEDABOTS:
        case MODE0_STATE_MEDALS:
        case MODE0_STATE_MEDAPARTS:
            return LAYOUT_MENU;
        case MODE0_STATE_ROBATTLE:
            // 0x20-0x26 is the Status command's screen.
            return gGameSubState >= 0x20 && gGameSubState <= 0x26 ? LAYOUT_MENU : LAYOUT_BATTLE;
        case MODE0_STATE_ACTION_PHASE:
        case MODE0_STATE_ACTION_SCRIPT:
            return LAYOUT_BATTLE;
        }
        return LAYOUT_SCENE;
    case GAME_MODE_MENU:
        switch (gGameState) {
        case MODE2_STATE_LINK_START:
            return LAYOUT_HOME;
        case MODE2_STATE_GAME_OVER:
        case MODE2_STATE_SCROLL_BANNER:
        case MODE2_STATE_TEXT_SCROLL:
        case MODE2_STATE_MEDAL_TRANSFORM:
            return LAYOUT_SCENE;
        }
        return gGameState >= MODE2_STATE_TITLE_MENU ? LAYOUT_MENU : LAYOUT_SCENE;
    }
    return LAYOUT_SCENE;
}

// The field's graphics are being replaced or loaded back: keep the picture that is on the top screen.
static bool field_hidden(void) {
    return gGameMode == GAME_MODE_MENU_BATTLE &&
           (gGameState == MODE0_STATE_MEDAWATCH || (gGameState == MODE0_STATE_FIELD_MENU && gGameSubState != 2));
}

// ---- Rendering --------------------------------------------------------------------------------------------

extern u8 gOamOwners[128]; // engine/oam.c: the sprite entry behind each OAM entry
static u8 sHideSprites[128];

static void render(void) {
    struct PpuView view = {.out = sView, .stride = VIEW_STRIDE, .width = GBA_WIDTH};
    int i;

    if (sLayout == LAYOUT_HOME && (REG_DISPCNT & 7) == 0) {
        int map = gFieldWork.bg_map_width * 8, scroll = *(vu16 *)(REG_BASE + 0x14) & 0x1FF;
        if (map >= WIDE && scroll <= map - GBA_WIDTH) {
            view.x0 = (GBA_WIDTH - WIDE) / 2;
            if (view.x0 < -scroll)
                view.x0 = -scroll;
            if (view.x0 > map - WIDE - scroll)
                view.x0 = map - WIDE - scroll;
            view.width = WIDE;
        }
    }
    if (sLayout == LAYOUT_HOME && touch_vehicle_menu()) {
        if (touch_vehicle_message())
            view.text_from = 100; // the message is below the list
        else
            view.hide |= 0x100; // the list itself, and its icons and cursor
        for (i = 0; i < 128; i++)
            sHideSprites[i] = (gOamOwners[i] >= 0x20 && gOamOwners[i] <= 0x23) || gOamOwners[i] == 0x7F;
        view.hide_sprites = sHideSprites;
    }
    if (sLayout == LAYOUT_BATTLE && touch_battle_commands()) {
        // The command ring, the part list and their texts are on the bottom screen.
        if (gGameSubState < 0x20) // after that BG0 has the message of the Aim command
            view.hide |= 0x300;
        for (i = 0; i < 128; i++) {
            int owner = gOamOwners[i];
            sHideSprites[i] = owner < 9 || (owner > 9 && owner < 70);
        }
        view.hide_sprites = sHideSprites;
    }
    sViewWidth = view.width;
    ppu_render(&view, 1);
}

// ---- Output -----------------------------------------------------------------------------------------------

// Bit 15 of a source pixel has no meaning (see paint_blended in ppu.c).
static inline u32 rgb565(u32 c) { return (c & 31) << 11 | (c & 0x3E0) << 1 | ((c >> 4) & 0x20) | ((c >> 10) & 31); }
static inline u32 rgb565_2(u32 c) { // two pixels at once
    return (c & 0x001F001F) << 11 | (c & 0x03E003E0) << 1 | ((c >> 4) & 0x00200020) | ((c >> 10) & 0x001F001F);
}
static inline u32 half(u32 a, u32 b) { return (a & b) + (((a ^ b) & 0xF7DEF7DE) >> 1); }

// Two source pixels become three, in both directions.
static void show_top(const u16 *view, int width, u16 *top) {
    int columns = width * 3 / 2, left = (TOP_W - columns) / 2, x, y;

    if (left > 0) {
        memset(top, 0, left * TOP_H * 2);
        memset(top + (left + columns) * TOP_H, 0, (TOP_W - left - columns) * TOP_H * 2);
    }
    for (x = 0; x < width; x += 2) {
        static u16 spare[TOP_H];
        int at = left + x / 2 * 3;
        u16 *c0 = (at >= 0 ? top + at * TOP_H : spare) + TOP_H - 1;
        u16 *c1 = top + (at + 1) * TOP_H + TOP_H - 1;
        u16 *c2 = (at + 2 < TOP_W ? top + (at + 2) * TOP_H : spare) + TOP_H - 1;
        const u16 *p = view + x;
        for (y = 0; y < GBA_HEIGHT; y += 2, p += VIEW_STRIDE * 2, c0 -= 3, c1 -= 3, c2 -= 3) {
            u32 upper = rgb565_2(*(const u32 *)p), lower = rgb565_2(*(const u32 *)(p + VIEW_STRIDE));
            u32 middle = half(upper, lower); // each with the left pixel in the low half
            u32 ab = half(upper & 0xFFFF, upper >> 16), cd = half(lower & 0xFFFF, lower >> 16);
            c0[0] = upper;
            c0[-1] = middle;
            c0[-2] = lower;
            c1[0] = ab;
            c1[-1] = half(ab, cd);
            c1[-2] = cd;
            c2[0] = upper >> 16;
            c2[-1] = middle >> 16;
            c2[-2] = lower >> 16;
        }
    }
}

static void show_bottom(u16 *bottom, int from, int to) { // columns [from, to)
    int x, y;

    for (x = from; x < to; x++) {
        const u16 *p = gUi + x;
        u16 *out = bottom + x * UI_H + UI_H - 1;
        for (y = 0; y < UI_H; y++, p += UI_W)
            *out-- = rgb565(*p);
    }
}

// ---- The kept top picture -----------------------------------------------------------------------------------

static bool one_color(const u16 *view, int width) {
    int x, y;
    for (y = 4; y < GBA_HEIGHT; y += 8)
        for (x = 4; x < width; x += 8)
            if ((view[y * VIEW_STRIDE + x] ^ view[4 * VIEW_STRIDE + 4]) & 0x7FFF)
                return false;
    return true;
}

static void keep_picture(void) {
    if (++sKeptTimer < KEEP_EVERY)
        return;
    sKeptTimer = 0;
    memcpy(sKept[sKeptNext].px, sView, sizeof(sView));
    sKept[sKeptNext].width = sViewWidth;
    sKeptNext = (sKeptNext + 1) % KEPT;
}

// Fades last about 32 frames, so the third last picture is the newest one that is surely from before it.
static bool show_kept(u16 *top) {
    int i;
    for (i = 2; i < KEPT + 2; i++) {
        int n = (sKeptNext - 1 - i % KEPT + 2 * KEPT) % KEPT;
        if (sKept[n].width && !one_color(sKept[n].px, sKept[n].width)) {
            show_top(sKept[n].px, sKept[n].width, top);
            return true;
        }
    }
    return false;
}

static bool sRefresh;
static u16 *sBottomOut;

void screen_refresh(void) { sRefresh = true; }
void screen_skip(void) { ppu_render(NULL, 0); }

static void draw_bottom(void) {
    ui_draw(sLayout);
    show_bottom(sBottomOut, 0, UI_W);
}

// A menu needs the game's picture first, so here each step is shared between the processor cores.
static void enlarge_upper(void) { ui_enlarge(sView, VIEW_STRIDE, 0, UI_MENU_H / 2); }
static void show_left(void) { show_bottom(sBottomOut, 0, UI_W / 2); }

static void draw_menu_bottom(void) {
    platform_run(enlarge_upper);
    ui_enlarge(sView, VIEW_STRIDE, UI_MENU_H / 2, UI_MENU_H);
    platform_wait();
    ui_draw(sLayout);
    platform_run(show_left);
    show_bottom(sBottomOut, UI_W / 2, UI_W);
    platform_wait();
}

void screen_draw(uint16_t *top, uint16_t *bottom, bool *top_changed, bool *bottom_changed) {
    enum Layout before = sLayout;
    static bool hidden, odd;
    bool entered;

    sLayout = screen_layout();
    entered = sLayout != before;
    *bottom_changed = entered || sRefresh || sLayout == LAYOUT_MENU || (odd = !odd) || touch_changed();
    sBottomOut = bottom;

    *top_changed = false;
    if (sLayout == LAYOUT_MENU) {
        render();
        // From the home screen the menus open without a fade, so its picture is still right.
        if (sRefresh || (entered && !hidden && before != LAYOUT_MENU))
            *top_changed = show_kept(top);
        hidden = false;
        draw_menu_bottom();
    } else {
        // Here the bottom screen does not depend on the game's picture, so both can be drawn at the same time.
        if (*bottom_changed)
            platform_run(draw_bottom);
        render();
        if (!(hidden = field_hidden()) || sRefresh) {
            if (!hidden) {
                show_top(sView, sViewWidth, top);
                keep_picture();
                *top_changed = true;
            } else {
                *top_changed = show_kept(top);
            }
        }
        if (*bottom_changed)
            platform_wait();
    }
    sRefresh = false;
}
