// Scanline renderer for the GBA picture: modes 0-2 (text and affine backgrounds), sprites, windows, mosaic,
// blending, and per-line register changes from the HBlank handler and HBlank DMA.
//
// Columns are counted from the left edge of a view; screen x = column + view->x0.
//
// Only lines that can look different from last time are drawn, see "What is new".
#include "ppu.h"

#include <stdbool.h>
#include <string.h>

#include "gba_mem.h"
#include "port.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t s16;
typedef int32_t s32;

#define H GBA_HEIGHT
#define IO16(a) (*(u16 *)(gbaIo + (a)))
#define PAL_BG ((const u16 *)gbaPltt)
#define PAL_OBJ ((const u16 *)(gbaPltt + 0x200))
#define HBLANK_IRQ ((IO16(4) & 0x10) && (IO16(0x200) & 2) && gPpuHblank)

// Set in a layer line where the layer has no pixel.
#define CLEAR 0x8000

// Layer ids; 1 << id is the layer's bit in window masks and BLDCNT. L_SEMI marks semi-transparent sprites.
enum { L_BG0, L_BG1, L_BG2, L_BG3, L_OBJ, L_BD, L_SEMI };
#define WIN_FX 0x20

struct Sprite {
    s16 x, y0, y1; // y1 is exclusive
    u16 a0, a1, a2;
    u8 w, h, bw, bh;
};

static u16 sBgLine[4][PPU_MAX_WIDTH];
static u16 sObjColor[PPU_MAX_WIDTH]; // CLEAR when empty
static u8 sObjPrio[PPU_MAX_WIDTH], sObjSemi[PPU_MAX_WIDTH], sObjWindow[PPU_MAX_WIDTH];
static u8 sWinMask[PPU_MAX_WIDTH];
static struct Sprite sSprites[128];
static int sSpriteCount;
static u8 sOnLine[H][128], sOnLineCount[H]; // the sprites of each line, in their order
static u32 sBgColors[2][256];               // the backgrounds' colours without bit 15, and with it
static int sObjFrom, sObjTo; // the columns that this line's sprites cover
static u32 sObjPrios;        // their priorities, one bit each
static s32 sAffX[2], sAffY[2]; // BG2 / BG3 internal reference points
static u32 sAffRegX[2], sAffRegY[2];

static struct {
    const u8 *src;
    u8 *dst;
    u32 bytes;
} sHdma;

void port_hdma_start(const void *src, void *dst, unsigned int bytes) {
    sHdma.src = src;
    sHdma.dst = dst;
    sHdma.bytes = bytes;
}

void port_hdma_stop(void) { sHdma.src = NULL; }

// Colours spread out to leave room between the fields: blue 25-21 is the GBA's green, 14-10 its blue, 4-0 its red.
#define SPREAD_MASK 0x03E07C1Fu
static inline u32 spread(u32 c) { return (c | c << 16) & SPREAD_MASK; }
static inline u32 pack(u32 s) { return (s | s >> 16) & 0x7FFF; }

static inline u32 blend_alpha(u32 a, u32 b, u32 eva, u32 evb) {
    u32 s = ((spread(a) * eva + spread(b) * evb) >> 4) & 0x07E0FC3Fu, over = s & 0x04008020u;
    return pack((s | (over - (over >> 5))) & SPREAD_MASK);
}

static inline u32 brighten(u32 a, u32 evy) {
    u32 s = spread(a);
    return pack(s + ((((SPREAD_MASK - s) * evy) >> 4) & SPREAD_MASK));
}

static inline u32 darken(u32 a, u32 evy) {
    u32 s = spread(a);
    return pack(s - (((s * evy) >> 4) & SPREAD_MASK));
}

static inline u32 reverse_nibbles(u32 v) {
    v = __builtin_bswap32(v);
    return ((v >> 4) & 0x0F0F0F0F) | ((v & 0x0F0F0F0F) << 4);
}

static inline void fill_line(u16 *line, int width, u32 color) { // the lines have room for an odd dot more
    u32 *p = (u32 *)line, *end = p + ((width + 1) >> 1);
    color |= color << 16;
    for (; p + 4 <= end; p += 4)
        p[0] = p[1] = p[2] = p[3] = color;
    while (p < end)
        *p++ = color;
}

static inline void clear_line(u16 *line, int width) { fill_line(line, width, CLEAR); }

// The first column from "from" on where a block of the mosaic begins. They are counted from the GBA screen's left edge. In
// whole blocks, because the 3DS has no instruction to divide with.
static inline int first_block(int from, int x0, int size) {
    int x = from + x0;
    return x <= 0 ? -x0 : from + (size - 1 - (x - 1) % size);
}

static void mosaic_line(u16 *line, int x0, int width, int size) {
    int start, c;
    if (size > 1)
        for (start = first_block(0, x0, size); start < width; start += size)
            for (c = start + 1; c < start + size && c < width; c++)
                line[c] = line[start];
}

// The line of a text background's map that is shown in the picture's line y.
static inline int text_line(int bg, int y) {
    u32 cnt = IO16(8 + bg * 2);
    if (cnt & 0x40)
        y -= y % (int)(((IO16(0x4C) >> 4) & 15) + 1);
    return (y + IO16(0x12 + bg * 4)) & ((cnt & 0x8000) ? 511 : 255);
}

static inline const u16 *text_row(u32 cnt, int row) {
    const u16 *map = (const u16 *)(gbaVram + ((cnt >> 8) & 0x1F) * 0x800);
    if (row >= 32) {
        row -= 32;
        map += (cnt >> 14 == 3) ? 0x800 : 0x400;
    }
    return map + row * 32;
}

static inline bool blank_tile(const u32 *t) { return !(t[0] | t[1] | t[2] | t[3] | t[4] | t[5] | t[6] | t[7]); }

// The colours of a background that is mixed with what is below it: spread out and multiplied already.
static u32 sMixColors[256];
static int sMixEva; // -1 = not made yet

static void take_mix_colors(int eva) {
    int i;
    if (sMixEva == eva)
        return;
    sMixEva = eva;
    for (i = 0; i < 256; i++)
        sMixColors[i] = spread(sBgColors[0][i]) * eva;
}

// The tiles of a text background's row that have something to show, for eight lines in a row.
struct Cell {
    const u8 *tile;
    short column, palette;     // of its first dot; the first of its colours
    u8 mirror, turn, from, to; // turn: changes a line's offset for a tile upside down; [from, to): the dots to draw
};
static struct Row {
    int row, count; // row -1 = unknown
    u32 cnt, hofs;
    struct Cell cells[PPU_MAX_WIDTH / 8 + 2];
} sRows[4];

static const struct Row *take_row(int bg, int row, int x0, int from, int to) {
    u32 cnt = IO16(8 + bg * 2), hofs = IO16(0x10 + bg * 4), last = 0x400;
    const u8 *tiles = gbaVram + ((cnt >> 2) & 3) * 0x4000;
    const u16 *map = text_row(cnt, row);
    int sx = (hofs + x0 + from) & 0x1FF, c = from - (sx & 7), wmask = (cnt & 0x4000) ? 63 : 31;
    struct Row *r = &sRows[bg];
    struct Cell *cell = r->cells;
    bool wide = cnt & 0x80, blank = false;

    if (r->row == row && r->cnt == cnt && r->hofs == hofs)
        return r;
    for (sx >>= 3; c < to; c += 8, sx++) {
        int col = sx & wmask;
        u32 e = map[(col & 31) + ((col & 32) << 5)];
        const u8 *tile = tiles + (e & 0x3FF) * (wide ? 64 : 32);

        if ((e & 0x3FF) != last) {
            last = e & 0x3FF;
            blank = blank_tile((const u32 *)tile) && (!wide || blank_tile((const u32 *)(tile + 32)));
        }
        if (blank)
            continue;
        cell->tile = tile;
        cell->column = c;
        cell->palette = wide ? 0 : (e >> 12) << 4;
        cell->mirror = (e & 0x400) != 0;
        cell->turn = e & 0x800 ? (wide ? 7 * 8 : 7 * 4) : 0;
        cell->from = c < from ? from - c : 0;
        cell->to = c + 8 > to ? to - c : 8;
        cell++;
    }
    r->row = row;
    r->cnt = cnt;
    r->hofs = hofs;
    r->count = cell - r->cells;
    return r;
}

// Draws the opaque pixels of line sy (0-7) of a row in these colours. mix: they come from sMixColors, and are mixed with
// evb parts of what is there, except where that has bit 15; there they are the usual ones. full: the sum can be too bright.
static inline __attribute__((always_inline)) void text_bg(const struct Row *row, int sy, u16 *out, const u32 *colors,
                                                          bool mix, bool full, u32 evb) {
    const struct Cell *cell = row->cells, *end = cell + row->count;
    u32 mark = colors[0] & CLEAR;

#define DOT(at, n)                                                                                                     \
    if (mix && !(o[at] & CLEAR)) {                                                                                     \
        u32 mixed = (sMixColors[n] + spread(o[at]) * evb) >> 4;                                                        \
        if (full) {                                                                                                    \
            u32 over = mixed & 0x04008020u;                                                                            \
            mixed = (mixed & 0x07E0FC3Fu) | (over - (over >> 5));                                                      \
        }                                                                                                              \
        o[at] = pack(mixed & SPREAD_MASK) | mark;                                                                      \
    } else {                                                                                                           \
        o[at] = colors[n];                                                                                             \
    }
    if (row->cnt & 0x80) {
        for (; cell < end; cell++) {
            const u8 *t = cell->tile + ((sy * 8) ^ cell->turn);
            u16 *o = out + cell->column;
            int flip = cell->mirror ? 7 : 0, i;
            for (i = cell->from; i < cell->to; i++) {
                u32 p = t[i ^ flip];
                if (p) {
                    DOT(i, p)
                }
            }
        }
        return;
    }
    for (sy *= 4; cell < end; cell++) {
        u32 bits = *(const u32 *)(cell->tile + (sy ^ cell->turn));
        u16 *o = out + cell->column;

        if (!bits)
            continue;
        if (cell->mirror)
            bits = reverse_nibbles(bits);
        if (!mix && cell->from == 0 && cell->to == 8) {
            const u8 *pal = (const u8 *)(colors + cell->palette);
            u32 p;
#define COLOR(at) *(const u32 *)(pal + (at))
            if (!((bits - 0x11111111u) & ~bits & 0x88888888u)) { // no clear dot among them
                o[0] = COLOR(bits << 2 & 60);
                o[1] = COLOR(bits >> 2 & 60);
                o[2] = COLOR(bits >> 6 & 60);
                o[3] = COLOR(bits >> 10 & 60);
                o[4] = COLOR(bits >> 14 & 60);
                o[5] = COLOR(bits >> 18 & 60);
                o[6] = COLOR(bits >> 22 & 60);
                o[7] = COLOR(bits >> 26 & 60);
                continue;
            }
#define PUT(i, at)                                                                                                     \
    if ((p = (at)&60))                                                                                                 \
        o[i] = COLOR(p);
            PUT(0, bits << 2) PUT(1, bits >> 2) PUT(2, bits >> 6) PUT(3, bits >> 10)
            PUT(4, bits >> 14) PUT(5, bits >> 18) PUT(6, bits >> 22) PUT(7, bits >> 26)
#undef PUT
#undef COLOR
        } else {
            int i = cell->from, to = cell->to;
            const u32 palette = cell->palette;
            for (bits >>= i * 4; i < to; i++, bits >>= 4) {
                u32 p = bits & 15;
                if (p) {
                    DOT(i, palette + p)
                }
            }
        }
    }
#undef DOT
}

static void draw_text_bg(const struct Row *row, int sy, u16 *out, const u32 *colors) {
    text_bg(row, sy, out, colors, false, false, 0);
}
static void draw_text_bg_mixed(const struct Row *row, int sy, u16 *out, const u32 *colors, u32 evb) {
    text_bg(row, sy, out, colors, true, false, evb);
}
static void draw_text_bg_bright(const struct Row *row, int sy, u16 *out, const u32 *colors, u32 evb) {
    text_bg(row, sy, out, colors, true, true, evb);
}

static void draw_affine_bg(int bg, u16 *out, int x0, int width) {
    u32 cnt = IO16(8 + bg * 2);
    const u8 *tiles = gbaVram + ((cnt >> 2) & 3) * 0x4000;
    const u8 *map = gbaVram + ((cnt >> 8) & 0x1F) * 0x800;
    int shift = 4 + (cnt >> 14), size = 8 << shift, c;
    s32 pa = (s16)IO16(bg * 16), pc = (s16)IO16(4 + bg * 16);
    s32 fx = sAffX[bg - 2] + pa * x0, fy = sAffY[bg - 2] + pc * x0;
    bool wrap = cnt & 0x2000;

    for (c = 0; c < width; c++, fx += pa, fy += pc) {
        s32 px = fx >> 8, py = fy >> 8;
        u32 p;
        if (wrap) {
            px &= size - 1;
            py &= size - 1;
        } else if ((u32)px >= (u32)size || (u32)py >= (u32)size) {
            continue;
        }
        p = tiles[map[((py >> 3) << shift) + (px >> 3)] * 64 + (py & 7) * 8 + (px & 7)];
        if (p)
            out[c] = sBgColors[0][p];
    }
}

static const u8 sObjW[4][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}, {8, 8, 8, 8}};
static const u8 sObjH[4][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}, {8, 8, 8, 8}};

static void collect_sprites(const struct PpuView *view) {
    const u16 *oam = (const u16 *)gbaOam;
    int n, line;

    sSpriteCount = 0;
    memset(sOnLineCount, 0, sizeof(sOnLineCount));
    if (!(IO16(0) & 0x1000))
        return;
    for (n = 0; n < 128; n++, oam += 4) {
        struct Sprite *s = &sSprites[sSpriteCount];
        u32 a0 = oam[0], a1 = oam[1];
        int y = a0 & 0xFF, x = a1 & 0x1FF;
        if ((a0 & 0x300) == 0x200 || ((a0 >> 10) & 3) == 3 || (view->hide_sprites && view->hide_sprites[n]))
            continue;
        s->w = s->bw = sObjW[a0 >> 14][a1 >> 14];
        s->h = s->bh = sObjH[a0 >> 14][a1 >> 14];
        if ((a0 & 0x300) == 0x300) {
            s->bw *= 2;
            s->bh *= 2;
        }
        if (y + s->bh > 256)
            y -= 256;
        if (y >= H || y + s->bh <= 0)
            continue;
        if (x >= 512 - 128)
            x -= 512;
        if (x - view->x0 + s->bw <= 0 || x - view->x0 >= view->width)
            continue;
        s->x = x;
        s->y0 = y;
        s->y1 = y + s->bh;
        s->a0 = a0;
        s->a1 = a1;
        s->a2 = oam[2];
        for (line = y < 0 ? 0 : y; line < s->y1 && line < H; line++)
            sOnLine[line][sOnLineCount[line]++] = sSpriteCount;
        sSpriteCount++;
    }
}

// Draws the sprites of a line, front to back. Returns bit 0 if there are any, bit 1 if any are
// semi-transparent, bit 2 if any belong to the sprite window.
static int draw_sprites(int y, u32 dispcnt, const struct PpuView *view) {
    const u8 *base = gbaVram + 0x10000;
    int n, c, width = view->width, result = 0;

    sObjFrom = width;
    sObjTo = 0;
    sObjPrios = 0;
    for (n = 0; n < sOnLineCount[y]; n++) {
        const struct Sprite *s = &sSprites[sOnLine[y][n]];
        u32 a0, a1, tile, prio, mode;
        int w, h, ox, dy, from, to, rowStep, line = y;
        const u16 *pal;
        bool c8, semi;

        ox = s->x - view->x0;
        a0 = s->a0;
        a1 = s->a1;
        w = s->w;
        h = s->h;
        mode = (a0 >> 10) & 3;
        c8 = a0 & 0x2000;
        semi = mode == 1;
        if (a0 & 0x1000) {
            line -= line % (int)(((IO16(0x4C) >> 12) & 15) + 1);
            if (line < s->y0)
                line = s->y0;
        }
        dy = line - s->y0;
        tile = s->a2 & 0x3FF;
        prio = (s->a2 >> 10) & 3;
        pal = c8 ? PAL_OBJ : PAL_OBJ + ((s->a2 >> 12) << 4);
        rowStep = (dispcnt & 0x40) ? (w >> 3) << (c8 ? 1 : 0) : 32;
        from = ox < 0 ? 0 : ox;
        to = ox + s->bw > width ? width : ox + s->bw;
        result |= mode == 2 ? 4 : semi ? 3 : 1;
        if (from < sObjFrom)
            sObjFrom = from;
        if (to > sObjTo)
            sObjTo = to;
        sObjPrios |= 1 << prio;

#define PUT(p)                                                                                                         \
    if (p) {                                                                                                           \
        if (mode == 2) {                                                                                               \
            sObjWindow[c] = 1;                                                                                         \
        } else if (sObjColor[c] == CLEAR || prio < sObjPrio[c]) {                                                      \
            sObjColor[c] = pal[p] & 0x7FFF;                                                                            \
            sObjPrio[c] = prio;                                                                                        \
            sObjSemi[c] = semi;                                                                                        \
        }                                                                                                              \
    }

        if (!(a0 & 0x100)) {
            u32 row;
            bool flip = a1 & 0x1000;
            if (a1 & 0x2000)
                dy = h - 1 - dy;
            row = (tile + (dy >> 3) * rowStep) * 32 + (dy & 7) * (c8 ? 8 : 4);
            if (c8) {
                for (c = from; c < to; c++) {
                    int dx = flip ? w - 1 - (c - ox) : c - ox;
                    u32 p = base[(row + (dx >> 3) * 64 + (dx & 7)) & 0x7FFF];
                    PUT(p)
                }
            } else {
                int t;
                for (t = 0; t < w; t += 8) {
                    int first = ox + t, i, a, b;
                    u32 bits;
                    if (first + 8 <= from || first >= to)
                        continue;
                    bits = *(const u32 *)(base + ((row + ((flip ? w - 8 - t : t) >> 3) * 32) & 0x7FFF));
                    if (!bits)
                        continue;
                    if (flip)
                        bits = reverse_nibbles(bits);
                    a = first < from ? from - first : 0;
                    b = first + 8 > to ? to - first : 8;
                    bits >>= a * 4;
                    for (i = a; i < b && bits; i++, bits >>= 4) {
                        u32 p = bits & 15;
                        c = first + i;
                        PUT(p)
                    }
                }
            }
        } else {
            const s16 *m = (const s16 *)gbaOam + ((a1 >> 9) & 31) * 16 + 3;
            s32 pa = m[0], pb = m[4], pc = m[8], pd = m[12];
            s32 cx = from - ox - s->bw / 2, cy = dy - s->bh / 2;
            s32 fx = pa * cx + pb * cy + (w << 7), fy = pc * cx + pd * cy + (h << 7);
            for (c = from; c < to; c++, fx += pa, fy += pc) {
                s32 tx = fx >> 8, ty = fy >> 8;
                u32 p, t;
                if ((u32)tx >= (u32)w || (u32)ty >= (u32)h)
                    continue;
                t = (tile + (ty >> 3) * rowStep) * 32;
                if (c8) {
                    p = base[(t + (tx >> 3) * 64 + (ty & 7) * 8 + (tx & 7)) & 0x7FFF];
                } else {
                    p = base[(t + (tx >> 3) * 32 + (ty & 7) * 4 + ((tx & 7) >> 1)) & 0x7FFF];
                    p = (tx & 1) ? p >> 4 : p & 15;
                }
                PUT(p)
            }
        }
#undef PUT
        if ((a0 & 0x1000) && mode != 2) {
            int size = ((IO16(0x4C) >> 8) & 15) + 1;
            int start;
            if (size > 1)
                for (start = first_block(from, view->x0, size); start < to; start += size)
                    for (c = start + 1; c < start + size && c < to; c++) {
                        sObjColor[c] = sObjColor[start];
                        sObjPrio[c] = sObjPrio[start];
                        sObjSemi[c] = sObjSemi[start];
                    }
        }
    }
    return result;
}

static void window_span(int y, u32 h, u32 v, u8 mask, int x0, int width) {
    int x1 = h >> 8, x2 = h & 0xFF, y1 = v >> 8, y2 = v & 0xFF;

    if (y1 <= y2 ? (y < y1 || y >= y2) : (y < y1 && y >= y2))
        return;
    // A window that reaches the edge of the GBA screen also covers what a wide view shows beyond it.
    if (x1 > x2) {
        x1 = x1 >= GBA_WIDTH ? width : x1 - x0;
        x2 = x2 >= GBA_WIDTH ? width : x2 - x0;
        if (x2 > 0)
            memset(sWinMask, mask, x2);
        if (x1 < width)
            memset(sWinMask + x1, mask, width - x1);
        return;
    }
    x1 = x1 == 0 ? 0 : x1 - x0;
    x2 = x2 >= GBA_WIDTH ? width : x2 - x0;
    if (x1 < 0)
        x1 = 0;
    if (x2 > width)
        x2 = width;
    if (x1 < x2)
        memset(sWinMask + x1, mask, x2 - x1);
}

struct Line {
    int order[4], prio[4], count; // the backgrounds to draw, back to front, with their priorities
    int sprites;                  // draw_sprites' result
    u32 bldcnt, eva, evb, evy;
    u32 backdrop;
};

// Paints columns [a, b) back to front without effects.
static void paint_plain(const struct Line *line, u16 *out, int a, int b, u32 mask) {
    int i = 0, prio, c;
    u32 fill = line->backdrop;
    bool sprites = (line->sprites & 1) && (mask & (1 << L_OBJ));

    for (c = a; c < b; c++)
        out[c] = fill;
    for (prio = 3; prio >= 0; prio--) {
        for (; i < line->count && line->prio[i] == prio; i++) {
            const u16 *l = sBgLine[line->order[i]];
            if (!(mask & (1 << line->order[i])))
                continue;
            for (c = a; c < b; c++)
                if (!(l[c] & CLEAR))
                    out[c] = l[c];
        }
        if (sprites)
            for (c = a; c < b; c++)
                if (sObjPrio[c] == prio && !(sObjColor[c] & CLEAR))
                    out[c] = sObjColor[c];
    }
}

// Paints columns [a, b) keeping the two topmost layers of each pixel, then applies the blending.
static void paint_effects(const struct Line *line, u16 *out, int a, int b, u32 mask) {
    static u32 top[PPU_MAX_WIDTH], bottom[PPU_MAX_WIDTH]; // colour | layer id << 16
    int i = 0, prio, c, id;
    u32 bldcnt = line->bldcnt, fx = (mask & WIN_FX) ? (bldcnt >> 6) & 3 : 0, eva = line->eva, evb = line->evb;
    u32 evy = line->evy, fill = line->backdrop | L_BD << 16, second = bldcnt >> 8;
    u8 action[8];
    bool sprites = (line->sprites & 1) && (mask & (1 << L_OBJ));

    for (id = 0; id < 6; id++)
        action[id] = (bldcnt & (1 << id)) ? fx : 0;
    action[L_SEMI] = 4;
    for (c = a; c < b; c++)
        top[c] = bottom[c] = fill;
    for (prio = 3; prio >= 0; prio--) {
        for (; i < line->count && line->prio[i] == prio; i++) {
            u32 bg = line->order[i], tag = bg << 16;
            const u16 *l = sBgLine[bg];
            if (!(mask & (1 << bg)))
                continue;
            for (c = a; c < b; c++)
                if (!(l[c] & CLEAR)) {
                    bottom[c] = top[c];
                    top[c] = l[c] | tag;
                }
        }
        if (sprites)
            for (c = a; c < b; c++)
                if (sObjPrio[c] == prio && !(sObjColor[c] & CLEAR)) {
                    bottom[c] = top[c];
                    top[c] = sObjColor[c] | (sObjSemi[c] ? L_SEMI : L_OBJ) << 16;
                }
    }
    for (c = a; c < b; c++) {
        u32 t = top[c], under = bottom[c];
        switch (action[t >> 16]) {
        case 4:
            if (second >> (under >> 16 == L_SEMI ? L_OBJ : under >> 16) & 1) {
                t = blend_alpha(t & 0x7FFF, under & 0x7FFF, eva, evb);
                break;
            }
            // Without a layer to blend with, the sprite is treated as an ordinary first target.
            if (fx < 2 || !(bldcnt & (1 << L_OBJ)))
                break;
            t = fx == 2 ? brighten(t & 0x7FFF, evy) : darken(t & 0x7FFF, evy);
            break;
        case 1:
            if (second >> (under >> 16 == L_SEMI ? L_OBJ : under >> 16) & 1)
                t = blend_alpha(t & 0x7FFF, under & 0x7FFF, eva, evb);
            break;
        case 2:
            t = brighten(t & 0x7FFF, evy);
            break;
        case 3:
            t = darken(t & 0x7FFF, evy);
            break;
        }
        out[c] = t;
    }
}

// The picture's own columns of a text background: BG0 (messages) keeps its place in a wider view.
static void text_columns(int bg, const struct PpuView *view, int *x0, int *from, int *to) {
    *x0 = view->x0;
    *from = 0;
    *to = view->width;
    if (bg == 0 && *x0) {
        int left = -*x0 + view->text_shift;
        *x0 = -left;
        *from = left < 0 ? 0 : left;
        if (*to > left + GBA_WIDTH)
            *to = left + GBA_WIDTH;
    }
}

// mark: bit 15 of the dots. evb: mixes them with that much of what is there, see text_bg; -1 = no.
static void draw_layer(int bg, int y, u16 *out, const struct PpuView *view, bool affine, bool mark, int evb) {
    int from, to, x0, line;
    const struct Row *row;

    if (affine) {
        draw_affine_bg(bg, out, view->x0, view->width);
        return;
    }
    text_columns(bg, view, &x0, &from, &to);
    line = text_line(bg, y);
    row = take_row(bg, line >> 3, x0, from, to);
    if (!row->count)
        return;
    line &= 7;
    if (evb < 0)
        draw_text_bg(row, line, out, sBgColors[mark]);
    else if (sMixEva + evb > 16)
        draw_text_bg_bright(row, line, out, sBgColors[mark], evb);
    else
        draw_text_bg_mixed(row, line, out, sBgColors[mark], evb);
}

// A background's line in sBgLine, with its mosaic. The lines of one block of it are the same, and drawn once.
static struct {
    int line; // of the map, -1 = something else is in sBgLine
    u32 cnt, hofs, mosaic;
} sMosaic[4];

static u16 *take_layer(int bg, int y, const struct PpuView *view, bool affine) {
    u32 cnt = IO16(8 + bg * 2), hofs = IO16(0x10 + bg * 4), mosaic = IO16(0x4C);
    int line = affine || !(cnt & 0x40) ? -1 : text_line(bg, y);
    u16 *l = sBgLine[bg];

    if (line >= 0 && sMosaic[bg].line == line && sMosaic[bg].cnt == cnt && sMosaic[bg].hofs == hofs &&
        sMosaic[bg].mosaic == mosaic)
        return l;
    sMosaic[bg].line = line;
    sMosaic[bg].cnt = cnt;
    sMosaic[bg].hofs = hofs;
    sMosaic[bg].mosaic = mosaic;
    clear_line(l, view->width);
    draw_layer(bg, y, l, view, affine, false, -1);
    if (cnt & 0x40)
        mosaic_line(l, view->x0, view->width, (mosaic & 15) + 1);
    return l;
}

// The usual blending: some layers are mixed with what is below them, and none of those is itself below another
// one. Then the colours below are always unmixed, and one pass from back to front is enough. Bit 15 of a pixel
// says that it must not be mixed with; the output ignores that bit.
static void paint_blended(int y, const struct Line *line, u16 *out, const struct PpuView *view, u32 over, u32 mode) {
    u32 under = line->bldcnt >> 8, eva = line->eva, evb = line->evb, fill;
    int width = view->width, i = 0, prio, c;

    fill = line->backdrop | (under & (1 << L_BD) ? 0 : CLEAR);
    fill_line(out, width, fill);
    for (prio = 3; prio >= 0; prio--) {
        for (; i < line->count && line->prio[i] == prio; i++) {
            int bg = line->order[i];
            bool affine = mode && bg >= 2, mosaic = IO16(8 + bg * 2) & 0x40, mixed = over & (1 << bg);
            u32 mark = under & (1 << bg) ? 0 : CLEAR;
            const u16 *l;

            if (!affine && !mosaic) {
                if (mixed)
                    take_mix_colors(eva);
                draw_layer(bg, y, out, view, false, mark, mixed ? (int)evb : -1);
                continue;
            }
            l = take_layer(bg, y, view, affine);
            for (c = 0; c < width; c++) {
                u32 p = l[c];
                if (!(p & CLEAR))
                    out[c] = (mixed && !(out[c] & CLEAR) ? blend_alpha(p, out[c], eva, evb) : p) | mark;
            }
        }
        if ((line->sprites & 1) && (sObjPrios & (1 << prio))) {
            u32 mark = under & (1 << L_OBJ) ? 0 : CLEAR;
            bool all = (line->bldcnt & 0xD0) == 0x50; // every sprite is mixed, not only the semi-transparent ones
            for (c = sObjFrom; c < sObjTo; c++)
                if (sObjPrio[c] == prio && !(sObjColor[c] & CLEAR))
                    out[c] = ((all || sObjSemi[c]) && !(out[c] & CLEAR) ? blend_alpha(sObjColor[c], out[c], eva, evb)
                                                                        : sObjColor[c]) | mark;
        }
    }
}

static void render_line(int y, const struct PpuView *view) {
    u32 dispcnt = IO16(0) & ~(view->hide | (y < view->text_from ? 0x100 : 0)), mode = dispcnt & 7, fx, winmasks;
    u16 *out = view->out + y * view->stride;
    int width = view->width, x0 = view->x0, bg, p, c, i;
    bool windows = dispcnt & 0xE000, effects;
    struct Line line;

    if (IO16(0) & 0x80) { // forced blank
        for (c = 0; c < width; c++)
            out[c] = 0x7FFF;
        return;
    }
    line.bldcnt = IO16(0x50);
    line.eva = IO16(0x52) & 31;
    line.evb = (IO16(0x52) >> 8) & 31;
    line.evy = IO16(0x54) & 31;
    if (line.eva > 16)
        line.eva = 16;
    if (line.evb > 16)
        line.evb = 16;
    if (line.evy > 16)
        line.evy = 16;
    line.backdrop = PAL_BG[0] & 0x7FFF;
    line.sprites = 0;
    line.count = 0;

    if ((dispcnt & 0x1000) && sOnLineCount[y]) {
        clear_line(sObjColor, width);
        if (dispcnt & 0x8000)
            memset(sObjWindow, 0, width);
        line.sprites = draw_sprites(y, dispcnt, view);
    }
    for (p = 3; p >= 0; p--)
        for (bg = 3; bg >= 0; bg--)
            if ((dispcnt & (0x100 << bg)) && (IO16(8 + bg * 2) & 3) == p && mode <= 2 && !(mode == 1 && bg == 3) &&
                !(mode == 2 && bg < 2)) {
                line.order[line.count] = bg;
                line.prio[line.count++] = p;
            }

    fx = (line.bldcnt >> 6) & 3;
    effects = (line.sprites & 2) || (fx == 1 && (line.bldcnt & 0x3F)) || (fx >= 2 && line.evy && (line.bldcnt & 0x3F));

    if (!windows) {
        u32 over = (fx == 1 ? line.bldcnt & 0x3F : 0) | ((line.sprites & 2) ? 1 << L_OBJ : 0);
        u32 shown = 1 << L_BD | ((line.sprites & 1) ? 1 << L_OBJ : 0);
        bool fade = effects && fx >= 2 && !(line.sprites & 2);

        for (i = 0; i < line.count; i++)
            shown |= 1 << line.order[i];
        if (effects && fx < 2 && !(over & (line.bldcnt >> 8) & shown)) {
            paint_blended(y, &line, out, view, over, mode);
            return;
        }
        if (!effects || (fade && (shown & ~line.bldcnt) == 0)) {
            // No effects, or a fade of the whole picture: paint straight into it.
            int prio;
            fill_line(out, width, line.backdrop);
            for (prio = 3, i = 0; prio >= 0; prio--) {
                for (; i < line.count && line.prio[i] == prio; i++) {
                    bool affine;
                    bg = line.order[i];
                    affine = mode && bg >= 2;
                    if (!affine && (IO16(8 + bg * 2) & 0x40)) {
                        const u16 *l = take_layer(bg, y, view, false);
                        for (c = 0; c < width; c++)
                            if (!(l[c] & CLEAR))
                                out[c] = l[c];
                    } else {
                        draw_layer(bg, y, out, view, affine, false, -1);
                    }
                }
                if ((line.sprites & 1) && (sObjPrios & (1 << prio)))
                    for (c = sObjFrom; c < sObjTo; c++)
                        if (sObjPrio[c] == prio && !(sObjColor[c] & CLEAR))
                            out[c] = sObjColor[c];
            }
            if (fade && fx == 2)
                for (c = 0; c < width; c++)
                    out[c] = brighten(out[c], line.evy);
            else if (fade)
                for (c = 0; c < width; c++)
                    out[c] = darken(out[c], line.evy);
            return;
        }
    }

    for (i = 0; i < line.count; i++)
        take_layer(line.order[i], y, view, mode && line.order[i] >= 2);

    if (!windows) {
        paint_effects(&line, out, 0, width, 0x3F);
        return;
    }
    winmasks = IO16(0x48);
    memset(sWinMask, IO16(0x4A) & 0x3F, width);
    if ((dispcnt & 0x8000) && (line.sprites & 4))
        for (c = 0; c < width; c++)
            if (sObjWindow[c])
                sWinMask[c] = (IO16(0x4A) >> 8) & 0x3F;
    if (dispcnt & 0x4000)
        window_span(y, IO16(0x42), IO16(0x46), (winmasks >> 8) & 0x3F, x0, width);
    if (dispcnt & 0x2000)
        window_span(y, IO16(0x40), IO16(0x44), winmasks & 0x3F, x0, width);
    for (c = 0; c < width; c = i) {
        u32 mask = sWinMask[c];
        for (i = c + 1; i < width && sWinMask[i] == mask; i++)
            ;
        if ((line.sprites & 2) || (effects && (mask & WIN_FX)))
            paint_effects(&line, out, c, i, mask);
        else
            paint_plain(&line, out, c, i, mask);
    }
}

static s32 sign28(u32 v) { return (s32)(v << 4) >> 4; }

static void affine_latch(int i, bool force) {
    u32 rx = IO16(0x28 + i * 16) | IO16(0x2A + i * 16) << 16, ry = IO16(0x2C + i * 16) | IO16(0x2E + i * 16) << 16;

    if (force || rx != sAffRegX[i]) {
        sAffRegX[i] = rx;
        sAffX[i] = sign28(rx);
    }
    if (force || ry != sAffRegY[i]) {
        sAffRegY[i] = ry;
        sAffY[i] = sign28(ry);
    }
}

// ---- What is new -----------------------------------------------------------------------------------------------------
// Each line has a key made of all that it is drawn from: registers, tiles, colours and sprites. A line whose key is the
// same as last time still looks as it does in the picture. Most of the time only a few sprites move, or nothing at all.

static u32 sKeys[H];
static bool sKeysKnown;         // they belong to the picture that is in sKeysOf
static const u16 *sKeysOf;
static u8 sNew[H];              // the lines to draw
static u32 sColorKeys[32];      // of each palette of 16 colours: 16 for the backgrounds, 16 for the sprites
static u32 sSpriteKeys[128];
static u32 sRowKeys[4][64];     // of each row of tiles in a background, 0 = nothing to see
static bool sRowKnown[4][64];
static u32 sPicture;            // counts the pictures that were looked at
static u32 sScroll;             // where the backgrounds are, as a key
static int sMoving;             // pictures that are still to be drawn without looking, because all of it moves

static inline u32 key(u32 k, u32 value) {
    k = (k ^ value) * 0x9E3779B1u;
    return k ^ k >> 15;
}

static void take_colors(void) {
    const u32 *p = (const u32 *)gbaPltt;
    int i, k;

    sMixEva = -1;
    for (i = 0; i < 256; i++) {
        sBgColors[0][i] = PAL_BG[i] & 0x7FFF;
        sBgColors[1][i] = PAL_BG[i] | CLEAR;
    }
    for (i = 0; i < 32; i++)
        for (sColorKeys[i] = i < 16, k = 0; k < 8; k++)
            sColorKeys[i] = key(sColorKeys[i], *p++);
}

static u32 all_colors(int first) {
    u32 k = 0;
    int i;
    for (i = 0; i < 16; i++)
        k = key(k, sColorKeys[first + i]);
    return k;
}

// Of 32 bytes of a background's tiles; 0 = all clear. The same tiles come up again and again.
static u32 tile_key(const u8 *tile) {
    static struct {
        u32 picture, key;
    } known[0x20000 / 32]; // a map's entries can point that far
    u32 n = (tile - gbaVram) / 32, k = 1;
    const u32 *t = (const u32 *)tile;

    if (known[n].picture == sPicture)
        return known[n].key;
    if (blank_tile(t)) {
        k = 0;
    } else {
        k = key(k, t[0]);
        k = key(k, t[1]);
        k = key(k, t[2]);
        k = key(k, t[3]);
        k = key(k, t[4]);
        k = key(k, t[5]);
        k = key(k, t[6]);
        k = key(k, t[7]);
        k += !k;
    }
    known[n].picture = sPicture;
    return known[n].key = k;
}

static u32 row_key(int bg, int row, const struct PpuView *view) {
    u32 cnt = IO16(8 + bg * 2), k, any = 0, last = 0x10000, shown = 0;
    const u8 *tiles = gbaVram + ((cnt >> 2) & 3) * 0x4000;
    const u16 *map = text_row(cnt, row);
    int wmask = (cnt & 0x4000) ? 63 : 31, x0, from, to, sx, c;

    text_columns(bg, view, &x0, &from, &to);
    sx = (IO16(0x10 + bg * 4) + x0 + from) & 0x1FF;
    c = from - (sx & 7);
    k = cnt & 0x80 ? key(sx & 7, all_colors(0)) : sx & 7;
    for (sx >>= 3; c < to; c += 8, sx++) {
        int col = sx & wmask;
        u32 e = map[(col & 31) + ((col & 32) << 5)];

        if (e != last) {
            last = e;
            if (cnt & 0x80) {
                const u8 *tile = tiles + (e & 0x3FF) * 64;
                u32 upper = tile_key(tile), lower = tile_key(tile + 32);
                shown = upper | lower ? key(key(e & 0xC00, upper), lower) : 0;
            } else {
                shown = tile_key(tiles + (e & 0x3FF) * 32);
                shown = shown ? shown + sColorKeys[e >> 12] + (e & 0xC00) : 0;
            }
            any |= shown;
        }
        k = key(k, shown);
    }
    return any ? k | 1 : 0;
}

static u32 sprite_key(const struct Sprite *s, u32 dispcnt) {
    const u8 *base = gbaVram + 0x10000;
    bool c8 = s->a0 & 0x2000;
    int bytes = (s->w >> 3) * (c8 ? 64 : 32), step = (dispcnt & 0x40) ? bytes : 32 * 32, row, i;
    u32 at = (s->a2 & 0x3FF) * 32, k = key(key(s->a0 >> 8, s->a1), s->a2);

    k = key(k, c8 ? all_colors(16) : sColorKeys[16 + (s->a2 >> 12)]);
    if (s->a0 & 0x100) {
        const u16 *m = (const u16 *)gbaOam + ((s->a1 >> 9) & 31) * 16 + 3;
        k = key(key(k, m[0] | m[4] << 16), m[8] | m[12] << 16);
    }
    for (row = 0; row < s->h; row += 8, at += step)
        for (i = 0; i < bytes; i += 4)
            k = key(k, *(const u32 *)(base + ((at + i) & 0x7FFC)));
    return k;
}

// Finds the lines to draw, into sNew. Returns false if that cannot be told: then it is all of them.
static bool find_new(const struct PpuView *view) {
    u32 dispcnt = IO16(0) & ~view->hide, mode = dispcnt & 7, bldcnt = IO16(0x50), fx = (bldcnt >> 6) & 3, frame, scroll = 0;
    bool known = sKeysKnown && sKeysOf == view->out, semi = false;
    int shown[4], count = 0, bg, y, i, changed = 0;

    sKeysKnown = false;
    if (HBLANK_IRQ || sHdma.src)
        return false;
    frame = key(key(dispcnt, IO16(0x4C)), PAL_BG[0] & 0x7FFF);
    for (bg = 0; bg < 4 && mode <= 2; bg++) {
        if (!(dispcnt & (0x100 << bg)) || (mode == 1 && bg == 3) || (mode == 2 && bg < 2))
            continue;
        if (mode && bg >= 2)
            return false; // turned or enlarged: does not come in rows of tiles
        shown[count++] = bg;
        frame = key(frame, IO16(8 + bg * 2) & 0x43);
        scroll = key(scroll, IO16(0x10 + bg * 4) | IO16(0x12 + bg * 4) << 16);
    }
    if (scroll == sScroll)
        sMoving = 0;
    sScroll = scroll;
    if (sMoving > 0 && --sMoving > 0)
        return false;

    for (i = 0; i < sSpriteCount; i++) {
        semi |= ((sSprites[i].a0 >> 10) & 3) == 1;
        sSpriteKeys[i] = sprite_key(&sSprites[i], dispcnt);
    }
    frame = key(frame, bldcnt);
    frame = key(frame, (fx == 1 || semi ? IO16(0x52) : 0) | (fx >= 2 ? IO16(0x54) : 0) << 16);
    if (dispcnt & 0xE000)
        for (i = 0x40; i < 0x4C; i += 2)
            frame = key(frame, IO16(i));
    frame = key(key(frame, view->x0 << 16 | view->width), view->text_from << 16 | (view->text_shift & 0xFFFF));

    sPicture++;
    memset(sRowKnown, 0, sizeof(sRowKnown));
    for (y = 0; y < H; y++) {
        u32 k = frame;
        for (i = 0; i < count; i++) {
            int line = text_line(shown[i], y), row = line >> 3;

            bg = shown[i];
            if (!sRowKnown[bg][row]) {
                sRowKnown[bg][row] = true;
                sRowKeys[bg][row] = row_key(bg, row, view);
            }
            k = key(k, sRowKeys[bg][row] ? sRowKeys[bg][row] + (line & 7) * 2 : 0);
        }
        if (dispcnt & 0x1000)
            for (i = 0; i < sOnLineCount[y]; i++) {
                const struct Sprite *s = &sSprites[sOnLine[y][i]];
                k = key(key(k, sSpriteKeys[sOnLine[y][i]]), (y - s->y0) << 8 | (s->a0 & 0x1000 ? y : 0));
            }
        sNew[y] = !known || sKeys[y] != k;
        changed += sNew[y];
        sKeys[y] = k;
    }
    sKeysKnown = true;
    sKeysOf = view->out;
    // Two pictures in a row have to be looked at to know whether everything is still moving.
    if (known)
        sMoving = changed > H * 3 / 4 ? 15 : 0;
    return true;
}

struct PpuLines ppu_render(const struct PpuView *view) {
    struct PpuLines drawn = {0, 0};
    bool all = false;
    int y, i;

    affine_latch(0, true);
    affine_latch(1, true);
    if (view) {
        take_colors();
        for (i = 0; i < 4; i++)
            sRows[i].row = sMosaic[i].line = -1;
        collect_sprites(view);
        all = !find_new(view);
    }
    for (y = 0; y < H; y++) {
        bool force = false;
        if (view && (all || sNew[y])) {
            render_line(y, view);
            if (!drawn.to)
                drawn.from = y;
            drawn.to = y + 1;
        }
        for (i = 0; i < 2; i++) {
            sAffX[i] += (s16)IO16(0x22 + i * 16);
            sAffY[i] += (s16)IO16(0x26 + i * 16);
        }
        IO16(6) = y;
        if (HBLANK_IRQ)
            gPpuHblank();
        if (sHdma.src) {
            memcpy(sHdma.dst, sHdma.src, sHdma.bytes);
            sHdma.src += sHdma.bytes;
            force = sHdma.dst >= gbaIo + 0x20 && sHdma.dst < gbaIo + 0x30;
        }
        affine_latch(0, force);
        affine_latch(1, false);
    }
    // The per-frame VBlank handler starts HBlank DMA again for the next frame.
    sHdma.src = NULL;
    IO16(6) = H;
    return drawn;
}
