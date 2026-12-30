#include "global.h"

#include <stdbool.h>
#include <string.h>

#include "area_map.h"

#define CELL 4 // dots of the map for one square of the area, which has 8 x 8
#define CELLS (AREA_MAP_SIZE / CELL)

uint16_t gAreaMap[AREA_MAP_SIZE * AREA_MAP_SIZE] __attribute__((aligned(4)));
int gAreaMapW, gAreaMapH;

static struct {
    const u32 *tiles;
    const u16 *map;
} sLayers[3]; // BG1 to BG3, from the front to the back

// An area repeats its squares a lot: 4096 of them are about 800 different ones. Most are found here and copied.
#define SEEN 4096 // a power of 2
#define TRIES 8
static struct {
    u16 parts[3]; // the square's entries in the three layers
    u16 at;       // where the map has it already, + 1
} sSeen[SEEN];

static bool all_opaque(const u32 *rows) {
    int y;
    for (y = 0; y < 8; y++)
        if ((rows[y] - 0x11111111) & ~rows[y] & 0x88888888) // one of the eight dots is 0
            return false;
    return true;
}

// The eight dots of a tile's row; those of number 0 are clear.
static void draw_row(u16 *line, u32 bits, bool flip, const u16 *pal) {
    if (flip) { // the other way round
        bits = (bits & 0x0F0F0F0F) << 4 | (bits >> 4 & 0x0F0F0F0F);
        bits = (bits & 0x00FF00FF) << 8 | (bits >> 8 & 0x00FF00FF);
        bits = bits << 16 | bits >> 16;
    }
    for (; bits; bits >>= 4, line++)
        if (bits & 15)
            *line = pal[bits & 15];
}

static void draw_cell(const u16 *parts, const u16 *palettes, u16 *out) {
    u16 px[8 * 8] __attribute__((aligned(4)));
    int back = 0, layer, x, y;

    while (back < 2 && !all_opaque(sLayers[back].tiles + (parts[back] & 0x3FF) * 8))
        back++; // nothing behind an opaque tile can be seen
    memset(px, 0, sizeof(px));
    for (layer = back; layer >= 0; layer--) {
        u32 e = parts[layer];
        const u32 *rows = sLayers[layer].tiles + (e & 0x3FF) * 8;
        const u16 *pal = palettes + (e >> 12) * 16;
        for (y = 0; y < 8; y++)
            draw_row(px + y * 8, rows[(e & 0x800) ? 7 - y : y], e & 0x400, pal);
    }
    for (y = 0; y < CELL; y++, out += AREA_MAP_SIZE)
        for (x = 0; x < CELL; x++) { // the average of 2 x 2 dots
            const u16 *p = px + y * 16 + x * 2;
            u32 a = p[0], b = p[1], c = p[8], d = p[9];
            u32 rb = (a & 0x7C1F) + (b & 0x7C1F) + (c & 0x7C1F) + (d & 0x7C1F);
            u32 g = (a & 0x3E0) + (b & 0x3E0) + (c & 0x3E0) + (d & 0x3E0);
            out[x] = (rb >> 2 & 0x7C1F) | (g >> 2 & 0x3E0);
        }
}

void area_map_build(void) {
    const u16 *pal = gAreaBgPalettes[gFieldWork.area_id];
    int x, y, i;

    if (pal == NULL)
        pal = (const u16 *)PLTT;
    gAreaMapW = gFieldWork.bg_map_width * CELL;
    gAreaMapH = gFieldWork.bg_map_height * CELL;
    if (gAreaMapW <= 0 || gAreaMapW > AREA_MAP_SIZE)
        gAreaMapW = AREA_MAP_SIZE;
    if (gAreaMapH <= 0 || gAreaMapH > AREA_MAP_SIZE)
        gAreaMapH = AREA_MAP_SIZE;
    for (i = 0; i < 3; i++) {
        u32 cnt = *(vu16 *)(REG_BASE + 10 + i * 2);
        sLayers[i].tiles = (const u32 *)(VRAM + ((cnt >> 2) & 3) * 0x4000);
        sLayers[i].map = (const u16 *)(VRAM + ((cnt >> 8) & 0x1F) * 0x800);
    }
    memset(sSeen, 0, sizeof(sSeen));
    for (y = 0; y < gAreaMapH / CELL; y++) {
        for (x = 0; x < gAreaMapW / CELL; x++) {
            int entry = (y >> 5) * 0x800 + (y & 31) * 32 + ((x & 32) << 5) + (x & 31), at = (y * AREA_MAP_SIZE + x) * CELL;
            u16 parts[3] = {sLayers[0].map[entry], sLayers[1].map[entry], sLayers[2].map[entry]};
            u32 seen = ((parts[0] | (u32)parts[1] << 16) * 0x9E3779B1u ^ parts[2] * 0x85EBCA77u) >> 20;
            for (i = 0; i < TRIES && sSeen[seen].at && memcmp(sSeen[seen].parts, parts, sizeof(parts)); i++)
                seen = (seen + 1) % SEEN;
            if (i < TRIES && sSeen[seen].at) {
                const u16 *from = gAreaMap + (sSeen[seen].at - 1) * CELL;
                for (i = 0; i < CELL; i++)
                    memcpy(gAreaMap + at + i * AREA_MAP_SIZE, from + i * AREA_MAP_SIZE, CELL * 2);
                continue;
            }
            draw_cell(parts, pal, gAreaMap + at);
            memcpy(sSeen[seen].parts, parts, sizeof(parts));
            sSeen[seen].at = at / CELL + 1;
        }
    }
}
