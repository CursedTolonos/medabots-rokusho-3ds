// Scanline renderer for the GBA picture: modes 0-2 (text and affine backgrounds), sprites, windows, mosaic,
// blending, and per-line register changes from the HBlank handler and HBlank DMA.
//
// Columns are counted from the left edge of a view; screen x = column + view->x0.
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

// Set in a layer line where the layer has no pixel.
#define CLEAR 0x8000

// Layer ids; 1 << id is the layer's bit in window masks and BLDCNT. L_SEMI marks semi-transparent sprites.
enum { L_BG0, L_BG1, L_BG2, L_BG3, L_OBJ, L_BD, L_SEMI };
#define WIN_FX 0x20

struct Sprite {
    s16 x, y0, y1; // y1 is exclusive
    u16 a0, a1, a2;
    u8 w, h, bw, bh;
    u8 index;
};

static u16 sBgLine[4][PPU_MAX_WIDTH];
static u16 sObjColor[PPU_MAX_WIDTH]; // CLEAR when empty
static u8 sObjPrio[PPU_MAX_WIDTH], sObjSemi[PPU_MAX_WIDTH], sObjWindow[PPU_MAX_WIDTH];
static u8 sWinMask[PPU_MAX_WIDTH];
static struct Sprite sSprites[128];
static int sSpriteCount;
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

static inline u32 reverse_nibbles(u32 v) {
    v = __builtin_bswap32(v);
    return ((v >> 4) & 0x0F0F0F0F) | ((v & 0x0F0F0F0F) << 4);
}

static inline void clear_line(u16 *line, int width) {
    u32 *p = (u32 *)line;
    int i;
    for (i = 0; i < (width + 1) >> 1; i++)
        p[i] = CLEAR * 0x10001u;
}

static void mosaic_line(u16 *line, int x0, int width, int size) {
    int c;
    if (size > 1)
        for (c = 0; c < width; c++) {
            int x = c + x0;
            if (x > 0 && x % size && c >= x % size)
                line[c] = line[c - x % size];
        }
}

// Draws the opaque pixels of a text background over columns [from, to). Bit 15 of what it writes is `mark`.
static inline __attribute__((always_inline)) void text_bg(int bg, int y, u16 *out, int x0, int from, int to, u32 mark) {
    u32 cnt = IO16(8 + bg * 2);
    int vofs = IO16(0x12 + bg * 4) & 0x1FF;
    const u8 *tiles = gbaVram + ((cnt >> 2) & 3) * 0x4000;
    const u16 *map = (const u16 *)(gbaVram + ((cnt >> 8) & 0x1F) * 0x800);
    int size = cnt >> 14, c, sx, sy, row, wmask = (size & 1) ? 63 : 31;

    if (cnt & 0x40)
        y -= y % (int)(((IO16(0x4C) >> 4) & 15) + 1);
    sy = (y + vofs) & ((size & 2) ? 511 : 255);
    row = sy >> 3;
    if (row >= 32) {
        row -= 32;
        map += (size == 3) ? 0x800 : 0x400;
    }
    map += row * 32;
    sy &= 7;
    sx = (IO16(0x10 + bg * 4) + x0 + from) & 0x1FF;
    c = from - (sx & 7);
    for (sx >>= 3; c < to; c += 8, sx++) {
        int col = sx & wmask, i;
        u32 e = map[(col & 31) + ((col & 32) << 5)];
        int ty = (e & 0x800) ? 7 - sy : sy;
        u16 *o = out + c;

        if (cnt & 0x80) {
            const u8 *t = tiles + (e & 0x3FF) * 64 + ty * 8;
            int a = c < from ? from - c : 0, b = c + 8 > to ? to - c : 8, flip = (e & 0x400) ? 7 : 0;
            if (!(((const u32 *)t)[0] | ((const u32 *)t)[1]))
                continue;
            for (i = a; i < b; i++) {
                u32 p = t[i ^ flip];
                if (p)
                    o[i] = mark ? PAL_BG[p] | mark : PAL_BG[p] & 0x7FFF;
            }
        } else {
            u32 bits = *(const u32 *)(tiles + (e & 0x3FF) * 32 + ty * 4), p;
            const u16 *pal;
            if (!bits)
                continue;
            if (e & 0x400)
                bits = reverse_nibbles(bits);
            pal = PAL_BG + ((e >> 12) << 4);
            if (c >= from && c + 8 <= to) {
#define DOT(i)                                                                                                         \
    p = (bits >> ((i) * 4)) & 15;                                                                                      \
    if (p)                                                                                                             \
        o[i] = mark ? pal[p] | mark : pal[p] & 0x7FFF;
                DOT(0) DOT(1) DOT(2) DOT(3) DOT(4) DOT(5) DOT(6) DOT(7)
#undef DOT
            } else {
                for (i = 0; i < 8; i++) {
                    p = (bits >> (i * 4)) & 15;
                    if (p && c + i >= from && c + i < to)
                        o[i] = mark ? pal[p] | mark : pal[p] & 0x7FFF;
                }
            }
        }
    }
}

static void draw_text_bg(int bg, int y, u16 *out, int x0, int from, int to) { text_bg(bg, y, out, x0, from, to, 0); }
static void draw_text_bg_marked(int bg, int y, u16 *out, int x0, int from, int to) {
    text_bg(bg, y, out, x0, from, to, CLEAR);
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
            out[c] = PAL_BG[p] & 0x7FFF;
    }
}

static const u8 sObjW[4][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}, {8, 8, 8, 8}};
static const u8 sObjH[4][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}, {8, 8, 8, 8}};

static void collect_sprites(void) {
    const u16 *oam = (const u16 *)gbaOam;
    int n;

    sSpriteCount = 0;
    if (!(IO16(0) & 0x1000))
        return;
    for (n = 0; n < 128; n++, oam += 4) {
        struct Sprite *s = &sSprites[sSpriteCount];
        u32 a0 = oam[0], a1 = oam[1];
        int y = a0 & 0xFF, x = a1 & 0x1FF;
        if ((a0 & 0x300) == 0x200 || ((a0 >> 10) & 3) == 3)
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
        s->x = x;
        s->y0 = y;
        s->y1 = y + s->bh;
        s->a0 = a0;
        s->a1 = a1;
        s->a2 = oam[2];
        s->index = n;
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
    for (n = 0; n < sSpriteCount; n++) {
        const struct Sprite *s = &sSprites[n];
        u32 a0, a1, tile, prio, mode;
        int w, h, ox, dy, from, to, rowStep, line = y;
        const u16 *pal;
        bool c8, semi;

        if (y < s->y0 || y >= s->y1)
            continue;
        ox = s->x - view->x0;
        if (ox + s->bw <= 0 || ox >= width || (view->hide_sprites && view->hide_sprites[s->index]))
            continue;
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
            if (size > 1)
                for (c = from; c < to; c++) {
                    int x = c + view->x0, back = x > 0 ? x % size : 0;
                    if (back && c - back >= from) {
                        sObjColor[c] = sObjColor[c - back];
                        sObjPrio[c] = sObjPrio[c - back];
                        sObjSemi[c] = sObjSemi[c - back];
                    }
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

// The picture's own columns of the text layer: BG0 (messages) keeps its place in a wider view.
static void draw_layer(int bg, int y, u16 *out, const struct PpuView *view, bool affine, bool marked) {
    int from = 0, to = view->width, x0 = view->x0;

    if (affine) {
        draw_affine_bg(bg, out, x0, to);
        return;
    }
    if (bg == 0 && x0) {
        int left = -x0 + view->text_shift;
        x0 = -left;
        from = left < 0 ? 0 : left;
        if (to > left + GBA_WIDTH)
            to = left + GBA_WIDTH;
    }
    if (marked)
        draw_text_bg_marked(bg, y, out, x0, from, to);
    else
        draw_text_bg(bg, y, out, x0, from, to);
}

// The usual blending: some layers are mixed with what is below them, and none of those is itself below another
// one. Then the colours below are always unmixed, and one pass from back to front is enough. Bit 15 of a pixel
// says that it must not be mixed with; the output ignores that bit.
static void paint_blended(int y, const struct Line *line, u16 *out, const struct PpuView *view, u32 over, u32 mode) {
    u32 under = line->bldcnt >> 8, eva = line->eva, evb = line->evb, fill;
    int width = view->width, i = 0, prio, c;

    fill = line->backdrop | (under & (1 << L_BD) ? 0 : CLEAR);
    for (c = 0; c < width; c++)
        out[c] = fill;
    for (prio = 3; prio >= 0; prio--) {
        for (; i < line->count && line->prio[i] == prio; i++) {
            int bg = line->order[i];
            bool affine = mode && bg >= 2, mosaic = IO16(8 + bg * 2) & 0x40, mixed = over & (1 << bg);
            u32 mark = under & (1 << bg) ? 0 : CLEAR;
            u16 *l = sBgLine[bg];

            if (!mixed && !affine && !mosaic) {
                draw_layer(bg, y, out, view, false, mark);
                continue;
            }
            clear_line(l, width);
            draw_layer(bg, y, l, view, affine, false);
            if (mosaic)
                mosaic_line(l, view->x0, width, (IO16(0x4C) & 15) + 1);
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

    if ((dispcnt & 0x1000) && sSpriteCount) {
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
            u32 fill = line.backdrop;
            for (c = 0; c < width; c++)
                out[c] = fill;
            for (prio = 3, i = 0; prio >= 0; prio--) {
                for (; i < line.count && line.prio[i] == prio; i++) {
                    bool affine;
                    bg = line.order[i];
                    affine = mode && bg >= 2;
                    if (!affine && (IO16(8 + bg * 2) & 0x40)) {
                        u16 *l = sBgLine[bg];
                        clear_line(l, width);
                        draw_layer(bg, y, l, view, false, false);
                        mosaic_line(l, x0, width, (IO16(0x4C) & 15) + 1);
                        for (c = 0; c < width; c++)
                            if (!(l[c] & CLEAR))
                                out[c] = l[c];
                    } else {
                        draw_layer(bg, y, out, view, affine, false);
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

    for (i = 0; i < line.count; i++) {
        bg = line.order[i];
        clear_line(sBgLine[bg], width);
        draw_layer(bg, y, sBgLine[bg], view, mode && bg >= 2, false);
        if (IO16(8 + bg * 2) & 0x40)
            mosaic_line(sBgLine[bg], x0, width, (IO16(0x4C) & 15) + 1);
    }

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

void ppu_render(const struct PpuView *views, int count) {
    int y, i;

    affine_latch(0, true);
    affine_latch(1, true);
    collect_sprites();
    for (y = 0; y < H; y++) {
        bool force = false;
        for (i = 0; i < count; i++)
            render_line(y, &views[i]);
        for (i = 0; i < 2; i++) {
            sAffX[i] += (s16)IO16(0x22 + i * 16);
            sAffY[i] += (s16)IO16(0x26 + i * 16);
        }
        IO16(6) = y;
        if ((IO16(4) & 0x10) && (IO16(0x200) & 2) && gPpuHblank)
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
}
