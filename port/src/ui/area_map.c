#include "global.h"

#include "area_map.h"

uint16_t gAreaMap[AREA_MAP_SIZE * AREA_MAP_SIZE];
int gAreaMapW, gAreaMapH;

static u16 sLines[2][512];

static void layer_line(int bg, int y, u16 *out, const u16 *palettes) {
    u32 cnt = *(vu16 *)(REG_BASE + 8 + bg * 2);
    const u8 *tiles = (const u8 *)VRAM + ((cnt >> 2) & 3) * 0x4000;
    const u16 *map = (const u16 *)(VRAM + ((cnt >> 8) & 0x1F) * 0x800) + (y >> 8) * 0x800 + ((y >> 3) & 31) * 32;
    int col, x;

    for (col = 0; col < 64; col++, out += 8) {
        u32 e = map[(col & 31) + ((col & 32) << 5)];
        u32 bits = *(const u32 *)(tiles + (e & 0x3FF) * 32 + (((e & 0x800) ? 7 - y : y) & 7) * 4);
        const u16 *pal = palettes + (e >> 12) * 16;
        for (x = 0; x < 8; x++) {
            u32 p = (bits >> (((e & 0x400) ? 7 - x : x) * 4)) & 15;
            if (p)
                out[x] = pal[p] & 0x7FFF;
        }
    }
}

void area_map_build(void) {
    const u16 *pal = gAreaBgPalettes[gFieldWork.area_id];
    int x, y, i, bg;

    if (pal == NULL)
        pal = (const u16 *)PLTT;
    gAreaMapW = gFieldWork.bg_map_width * 4;
    gAreaMapH = gFieldWork.bg_map_height * 4;
    if (gAreaMapW <= 0 || gAreaMapW > AREA_MAP_SIZE)
        gAreaMapW = AREA_MAP_SIZE;
    if (gAreaMapH <= 0 || gAreaMapH > AREA_MAP_SIZE)
        gAreaMapH = AREA_MAP_SIZE;
    for (y = 0; y < AREA_MAP_SIZE; y++) {
        for (i = 0; i < 2; i++) {
            mem_fill8((u8 *)sLines[i], sizeof(sLines[i]), 0);
            for (bg = 3; bg >= 1; bg--)
                layer_line(bg, y * 2 + i, sLines[i], pal);
        }
        for (x = 0; x < AREA_MAP_SIZE; x++) {
            u32 r = 0, g = 0, b = 0;
            for (i = 0; i < 4; i++) {
                u32 c = sLines[i >> 1][x * 2 + (i & 1)];
                r += c & 31;
                g += (c >> 5) & 31;
                b += c >> 10;
            }
            gAreaMap[y * AREA_MAP_SIZE + x] = (r >> 2) | (g >> 2) << 5 | (b >> 2) << 10;
        }
    }
}
