#include "global.h"

#include <string.h>

#include "canvas.h"
#include "port.h"
#include "ppu.h"
#include "screen.h"
#include "speed.h"
#include "touch.h"
#include "ui.h"

#define WIDE 268 // columns of the field that fill the top screen
#define VIEW_STRIDE OWN_STRIDE

// The top screen's recent pictures: a menu that opens after a fade to black keeps the last one from before it.
#define KEPT 4
#define KEEP_EVERY 16

static u16 sView[VIEW_STRIDE * GBA_HEIGHT] __attribute__((aligned(4)));
static int sViewWidth;
static const struct PpuLines sWhole = {0, GBA_HEIGHT};
static struct PpuLines sNotShown[2] = {{0, GBA_HEIGHT}, {0, GBA_HEIGHT}}; // lines of sView that are new to a screen: top, bottom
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

// The game's own menu of a Robattle: the command ring, the part list and their texts, which are on the bottom screen.
static bool battle_menu(void) {
    return screen_layout() == LAYOUT_BATTLE && gGameState == MODE0_STATE_ROBATTLE && gGameSubState >= 4 && gGameSubState < 0x40;
}

// A picture is drawn after the game has built the sprites of the next one, so which ones are to be hidden is settled
// here, when they are copied to where the picture takes them from.
void screen_sprites(int count) {
    bool battle = battle_menu(), vehicles = touch_vehicle_menu();
    int i;

    for (i = 0; i < 128; i++) {
        int owner = i < count ? gOamOwners[i] : 0xFF;
        sHideSprites[i] = (battle && (owner < 9 || (owner > 9 && owner < 70))) ||
                          (vehicles && ((owner >= 0x20 && owner <= 0x23) || owner == 0x7F)); // the list's icons and cursor
    }
}

static void render(void) {
    struct PpuLines drawn;
    int i;
    struct PpuView view = {.out = sView, .stride = VIEW_STRIDE, .width = GBA_WIDTH, .hide_sprites = sHideSprites};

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
            view.hide |= 0x100; // the list itself
    }
    if (sLayout == LAYOUT_BATTLE && battle_menu() && (gGameSubState < 0x28 || gGameSubState >= 0x30))
        view.hide |= 0x300; // in between BG0 has the message of the Aim command
    sViewWidth = view.width;
    TIMED(SPEED_PICTURE, drawn = ppu_render(&view));
    for (i = 0; i < 2 && drawn.to; i++) {
        struct PpuLines *n = &sNotShown[i];
        if (!n->to || drawn.from < n->from)
            n->from = drawn.from;
        if (drawn.to > n->to)
            n->to = drawn.to;
    }
}

// ---- Output -----------------------------------------------------------------------------------------------

// Bit 15 of a source pixel has no meaning (see paint_blended in ppu.c).
static inline u32 rgb565(u32 c) { return (c & 31) << 11 | (c & 0x3E0) << 1 | ((c >> 4) & 0x20) | ((c >> 10) & 31); }
static inline u32 rgb565_2(u32 c) { // two pixels at once
    return (c & 0x001F001F) << 11 | (c & 0x03E003E0) << 1 | ((c >> 4) & 0x00200020) | ((c >> 10) & 0x001F001F);
}
static inline u32 half(u32 a, u32 b) { return (a & b) + (((a ^ b) & 0xF7DEF7DE) >> 1); }

static struct PortTop sTop; // for a graphics chip

// Two source pixels become three, in both directions.
static void show_top(const u16 *view, int width, u16 *top) {
    int columns = width * 3 / 2, left = (TOP_W - columns) / 2, x, y;
    struct PpuLines lines = view == sView ? sNotShown[0] : sWhole;

    sNotShown[0] = view == sView ? (struct PpuLines){0, 0} : sWhole;
    if (!top) {
        sTop = (struct PortTop){view, VIEW_STRIDE, width, lines.from, lines.to};
        return;
    }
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

static u16 sBottom[UI_W * UI_H]; // put together without a graphics chip

static void show_bottom(u16 *bottom, int from, int to) { // columns [from, to)
    int x, y;

    for (x = from; x < to; x++) {
        const u16 *p = sBottom + x;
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
            TIMED(SPEED_ENLARGE, show_top(sKept[n].px, sKept[n].width, top));
            return true;
        }
    }
    return false;
}

static bool sRefresh, sSkipped;
static u16 *sBottomOut;

void screen_refresh(void) { sRefresh = true; }
void screen_skip(void) {
    ppu_render(NULL);
    sSkipped = true;
}

static void draw_layer(void) { TIMED(SPEED_BOTTOM, ui_draw(sLayout, sRefresh)); }

static void draw_bottom(void) {
    draw_layer();
    ui_compose(sBottom, false);
    TIMED(SPEED_BOTTOM_COPY, show_bottom(sBottomOut, 0, UI_W));
}

// A menu needs the game's picture first, so here each step is shared between the processor cores.
static void enlarge_upper(void) { TIMED(SPEED_MENU_ENLARGE, ui_enlarge(sView, VIEW_STRIDE, sBottom, 0, UI_MENU_H / 2)); }
static void show_left(void) { TIMED(SPEED_BOTTOM_COPY, show_bottom(sBottomOut, 0, UI_W / 2)); }

static void show_menu_bottom(void) {
    platform_run(enlarge_upper);
    TIMED(SPEED_MENU_ENLARGE, ui_enlarge(sView, VIEW_STRIDE, sBottom, UI_MENU_H / 2, UI_MENU_H));
    platform_wait();
    ui_compose(sBottom, true);
    platform_run(show_left);
    TIMED(SPEED_BOTTOM_COPY, show_bottom(sBottomOut, UI_W / 2, UI_W));
    platform_wait();
}

void screen_draw(uint16_t *top, uint16_t *bottom, bool *top_changed, bool *bottom_changed) {
    enum Layout before = sLayout;
    static bool hidden, odd;
    bool entered, chip = !bottom; // a graphics chip puts the screens together

    sLayout = screen_layout();
    entered = sLayout != before;
    if (sRefresh)
        sNotShown[0] = sNotShown[1] = sWhole;
    // The pattern moves every other frame. The menus have none.
    *bottom_changed = entered || sRefresh || (sLayout != LAYOUT_MENU && (odd = !odd)) || touch_changed() || (chip && sSkipped);
    sSkipped = false;
    sBottomOut = bottom;
    gUiBottom.picture = sLayout == LAYOUT_MENU ? sView : NULL;
    gUiBottom.stride = VIEW_STRIDE;

    *top_changed = false;
    if (sLayout == LAYOUT_MENU) {
        render();
        // From the home screen the menus open without a fade, so its picture is still right.
        if (sRefresh || (entered && !hidden && before != LAYOUT_MENU))
            *top_changed = show_kept(top);
        hidden = false;
        draw_layer();
        *bottom_changed |= ui_changed() || sNotShown[1].to;
        if (*bottom_changed && !chip)
            show_menu_bottom();
        if (*bottom_changed) {
            gUiBottom.from = sNotShown[1].from;
            gUiBottom.to = sNotShown[1].to;
            sNotShown[1] = (struct PpuLines){0, 0};
        }
    } else {
        // Here the bottom screen does not depend on the game's picture, so both can be drawn at the same time.
        if (*bottom_changed)
            platform_run(chip ? draw_layer : draw_bottom);
        render();
        if (!(hidden = field_hidden()) || sRefresh) {
            if (!hidden) {
                *top_changed = sNotShown[0].to;
                if (*top_changed)
                    TIMED(SPEED_ENLARGE, show_top(sView, sViewWidth, top));
                keep_picture();
            } else {
                *top_changed = show_kept(top);
            }
        }
        if (*bottom_changed)
            platform_wait();
    }
    if (chip)
        platform_compose(*top_changed ? &sTop : NULL, *bottom_changed ? &gUiBottom : NULL);
    sRefresh = false;
}

bool screen_own(const uint16_t *picture, bool changed, void (*draw)(void), uint16_t *top, uint16_t *bottom) {
    changed |= sRefresh;
    if (changed)
        show_top(picture, GBA_WIDTH, top);
    gUiBottom.picture = NULL;
    ui_update(draw, sRefresh);
    sRefresh = false;
    if (bottom) {
        ui_compose(sBottom, false);
        show_bottom(bottom, 0, UI_W);
    } else {
        platform_compose(changed ? &sTop : NULL, &gUiBottom);
    }
    return changed;
}
