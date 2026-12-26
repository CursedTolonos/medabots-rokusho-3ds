#include "global.h"

#include "art.h"
#include "version.h"

#include <stdlib.h>

struct Sheet gArt[ART_SHEETS];

static u8 *sTiles; // 0x400 tiles
static u16 sPalette[256];

static void sheet_new(struct Sheet *s, int w, int h) {
    int i;
    s->w = w;
    s->h = h;
    s->px = malloc(w * h * 2);
    for (i = 0; i < w * h; i++)
        s->px[i] = ART_CLEAR;
}

static void draw_entry(struct Sheet *s, int tx, int ty, u32 e) {
    const u8 *t = sTiles + (e & 0x3FF) * 32;
    const u16 *pal = sPalette + (e >> 12) * 16;
    int x, y;

    if ((tx + 1) * 8 > s->w || (ty + 1) * 8 > s->h)
        return;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            int sx = (e & 0x400) ? 7 - x : x, sy = (e & 0x800) ? 7 - y : y;
            u32 p = (t[sy * 4 + sx / 2] >> ((sx & 1) * 4)) & 15;
            if (p)
                s->px[(ty * 8 + y) * s->w + tx * 8 + x] = pal[p] & 0x7FFF;
        }
}

// A compressed tilemap (struct Tilemap) with `base` added to its entries, as the game's loaders do. The menu
// screens of game mode 2 store theirs in the BIOS format, the others in the game's own.
static void compose_from(enum SheetId id, const void *map_lz, u32 base, int bios) {
    struct Tilemap *map = malloc(0x4000);
    u32 x, y;

    if (bios)
        LZ77UnCompWram(map_lz, map);
    else
        lz_decompress_dispatch(map_lz, map);
    sheet_new(&gArt[id], map->width * 8, map->height * 8);
    for (y = 0; y < map->height; y++)
        for (x = 0; x < map->width; x++)
            draw_entry(&gArt[id], x, y, (map->data[y * map->width + x] + base) & 0xFFFF);
    free(map);
}

static void compose(enum SheetId id, const void *map, u32 base) { compose_from(id, map, base, 0); }
static void compose_bios(enum SheetId id, const void *map) { compose_from(id, map, 0, 1); }

static void tiles(const void *lz, u32 tile) { lz_decompress_dispatch(lz, sTiles + tile * 32); }

static void palette(const void *src, u32 first, u32 colors) {
    const u16 *s = src;
    u32 i;
    for (i = 0; i < colors; i++)
        sPalette[first + i] = s[i];
}

// A frame of the game's sprites with its centre at (cx, cy) of the sheet; colours from `pal`.
static void draw_frame(struct Sheet *s, const struct SpriteFrame *f, const u16 *pal, int cx, int cy) {
    static const u8 widths[4][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}, {8, 8, 8, 8}};
    static const u8 heights[4][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}, {8, 8, 8, 8}};
    u32 n;
    int i, j;

    for (n = f->count; n-- > 0;) {
        u32 shape = (f->parts[n].shape >> 6) & 3, size = (f->parts[n].size >> 6) & 3;
        int w = widths[shape][size], h = heights[shape][size];
        for (j = 0; j < h; j++)
            for (i = 0; i < w; i++) {
                const u8 *t = sTiles + ((f->parts[n].tile & 0x3FF) + (j >> 3) * (w >> 3) + (i >> 3)) * 32;
                u32 p = (t[(j & 7) * 4 + ((i & 7) >> 1)] >> ((i & 1) * 4)) & 15;
                int x = cx + f->parts[n].x + i, y = cy + f->parts[n].y + j;
                if (p && x >= 0 && x < s->w && y >= 0 && y < s->h)
                    s->px[y * s->w + x] = pal[p] & 0x7FFF;
            }
    }
}

void art_banner(int game, uint16_t *out) {
    const u16 *pal = game == GAME_METABEE ? gIntroUnusedArtPalette : gIntroVersusArtPalette;
    u8 *tile = malloc(0x8000);
    u16 *map = malloc(30 * 20 * 2);
    int x, y;

    LZ77UnCompWram(game == GAME_METABEE ? gIntroUnusedArtTilesLz : gIntroVersusArtTilesLz, tile);
    LZ77UnCompWram(game == GAME_METABEE ? gIntroUnusedArtTilemapLz : gIntroVersusArtTilemapLz, map);
    for (y = 0; y < ART_BANNER_H; y++)
        for (x = 0; x < ART_BANNER_W; x++) {
            u32 e = map[(y / 8 + 1) * 30 + x / 8]; // the first row is black
            int sx = (e & 0x400) ? 7 - x % 8 : x % 8, sy = (e & 0x800) ? 7 - y % 8 : y % 8;
            *out++ = pal[tile[(e & 0x1FF) * 64 + sy * 8 + sx]] & 0x7FFF;
        }
    free(map);
    free(tile);
}

void art_load(void) {
    static const u8 rows[4] = {0x1F, 0x2C, 0x39, 0x46};
    int i, x, y;

    if (gArt[0].px)
        return;
    sTiles = calloc(0x800, 32);

    tiles(gMedawatchBgTilesLz, 0);
    palette(gMedawatchBgPalettes, 0, 0xC0);
    compose(ART_WATCH_1, gMedawatchBg1Tilemap, 0);
    compose(ART_WATCH_2, gMedawatchBg2Tilemap, 0);
    compose(ART_WATCH_3, gMedawatchBg3Tilemap, 0);

    dma3_copy_or_decompress((const void *)gItemMenuBgTiles, sTiles);
    palette(gItemMenuBgPalettes, 0, 0xE0);
    compose_bios(ART_ITEM_1, gItemMenuBg1Tilemap);
    compose_bios(ART_ITEM_2, gItemMenuBg2Tilemap);
    compose_bios(ART_ITEM_3, gItemMenuBg3Tilemap);

    dma3_copy_or_decompress(gTownMapBgTiles, sTiles);
    palette(gTownMapBgPalettes, 0, 0xE0);
    compose_bios(ART_TOWN_1, gTownMapBg1Tilemap);
    compose_bios(ART_TOWN_2, gTownMapBg2Tilemap);
    compose_bios(ART_TOWN_3, gTownMapBg3Tilemap);

    tiles(gMedabotsBgTiles, 0x200);
    palette(gMedabotsBgPalette, 0, 0xC0);
    compose(ART_BOTS_0, gMedabotsBg0Tilemap, 0x200);
    compose(ART_BOTS_1, gMedabotsBg1Tilemap, 0x200);
    compose(ART_BOTS_2, gMedabotsBg2Tilemap, 0x200);
    compose(ART_BOTS_3, gMedabotsBg3Tilemap, 0x200);

    palette(gMenuBgPalette, 0xF0, 16);
    tiles(gMessageWindowTiles, 1);
    compose(ART_WINDOW, gMessageWindowTilemap, 1);
    tiles(gFieldMenuMedawatchLabelTiles, 0xC0);
    tiles(gFieldMenuItemLabelTiles, 0xD8);
    tiles(gFieldMenuVehicleLabelTiles, 0xF0);
    tiles(gFieldMenuSaveLabelTiles, 0x108);
    sheet_new(&gArt[ART_LABELS], 96, 64);
    for (i = 0; i < 4; i++)
        for (y = 0; y < 2; y++)
            for (x = 0; x < 12; x++)
                draw_entry(&gArt[ART_LABELS], x, i * 2 + y, ((const u16 *)gUiTilemaps[rows[i]])[y * 12 + x]);
    tiles(gMoneyWindowTiles, 0x120);
    compose(ART_MONEY, gMoneyWindowTilemap, 0x120);

    tiles(gBattleUiSpriteTiles, 0x100);
    sheet_new(&gArt[ART_COMMANDS], 6 * 32, 32);
    for (i = 0; i < 6; i++)
        draw_frame(&gArt[ART_COMMANDS], gSpriteFrameSets[6][0xC + i], (const u16 *)gTargetLinePalette, i * 32 + 16, 16);

    LZ77UnCompWram(gTitleObjTiles, sTiles);
    sheet_new(&gArt[ART_GAMES], 96, 32);
    draw_frame(&gArt[ART_GAMES], gSpriteFrameSets3[2][0x11], gTitleObjPalettes + 16, 48, 8 + GAME_ROKUSHO * 16);
    draw_frame(&gArt[ART_GAMES], gSpriteFrameSets3[2][0x10], gTitleObjPalettes + 16, 48, 8 + GAME_METABEE * 16);
    free(sTiles);
}
