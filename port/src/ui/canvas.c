#include "global.h"

#include <string.h>

#include "canvas.h"

uint16_t gUi[UI_W * UI_H];

#define SPREAD_MASK 0x03E07C1Fu

static inline u32 mix(u32 under, u32 over, u32 alpha) {
    u32 a = (under | under << 16) & SPREAD_MASK, b = (over | over << 16) & SPREAD_MASK;
    u32 s = ((a * (16 - alpha) + b * alpha) >> 4) & SPREAD_MASK;
    return (s | s >> 16) & 0x7FFF;
}

static int clip(int *x, int *y, int *w, int *h) {
    if (*x < 0) {
        *w += *x;
        *x = 0;
    }
    if (*y < 0) {
        *h += *y;
        *y = 0;
    }
    if (*x + *w > UI_W)
        *w = UI_W - *x;
    if (*y + *h > UI_H)
        *h = UI_H - *y;
    return *w > 0 && *h > 0;
}

void ui_fill(int x, int y, int w, int h, int color) {
    int i, j;
    if (clip(&x, &y, &w, &h))
        for (j = 0; j < h; j++)
            for (i = 0; i < w; i++)
                gUi[(y + j) * UI_W + x + i] = color;
}

void ui_shade(int x, int y, int w, int h, int color, int alpha) {
    int i, j;
    if (clip(&x, &y, &w, &h))
        for (j = 0; j < h; j++)
            for (i = 0; i < w; i++) {
                u16 *p = &gUi[(y + j) * UI_W + x + i];
                *p = mix(*p, color, alpha);
            }
}

void ui_pattern(const struct Sheet *s, int ox, int oy) {
    int first = (u32)ox % s->w, x, y, n;
    for (y = 0; y < UI_H; y++) {
        const u16 *row = s->px + ((u32)(y + oy) % s->h) * s->w;
        for (x = 0; x < UI_W; x += n) {
            int from = x ? 0 : first;
            n = s->w - from < UI_W - x ? s->w - from : UI_W - x;
            memcpy(gUi + y * UI_W + x, row + from, n * 2);
        }
    }
}

static inline void put(int x, int y, u32 c) {
    if (!(c & ART_CLEAR) && (u32)x < UI_W && (u32)y < UI_H)
        gUi[y * UI_W + x] = c;
}

void ui_sheet(const struct Sheet *s, int sx, int sy, int w, int h, int x, int y) {
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            put(x + i, y + j, s->px[(sy + j) * s->w + sx + i]);
}

static inline int slice(int i, int size, int src, int edge) {
    if (i < edge)
        return i;
    if (i >= size - edge)
        return src - (size - i);
    return src / 2;
}

void ui_box(const struct Sheet *s, int sx, int sy, int sw, int sh, int edge_x, int edge_y, int x, int y, int w, int h) {
    int i, j;
    for (j = 0; j < h; j++) {
        const u16 *row = s->px + (sy + slice(j, h, sh, edge_y)) * s->w + sx;
        for (i = 0; i < w; i++)
            put(x + i, y + j, row[slice(i, w, sw, edge_x)]);
    }
}

void ui_window(int x, int y, int w, int h) {
    // The message window has an ornament in the middle of its sides; keep it there in taller windows.
    const struct Sheet *s = &gArt[ART_WINDOW];
    int i, j, mid = (h - 16) / 2;
    for (j = 0; j < h; j++) {
        int r = j < 12 ? j : j >= h - 12 ? 48 - (h - j) : (h >= 48 && j >= mid && j < mid + 16) ? 16 + j - mid : 11;
        for (i = 0; i < w; i++)
            put(x + i, y + j, s->px[r * s->w + slice(i, w, 240, 26)]);
    }
}

void ui_plate(int green, int x, int y, int w, int h) {
    ui_box(&gArt[ART_BOTS_2], 2, green ? 125 : 100, 92, 23, 12, 11, x, y, w, h);
}

int ui_text_width(const uint8_t *text) {
    int w = 0;
    for (; *text < 0xF0; text++)
        w += gFontWidths[*text][0];
    return w;
}

int ui_text(const uint8_t *text, int x, int y, int color, int shadow) {
    for (; *text < 0xF0; text++) {
        const u32 *rows = (const u32 *)(gFontGlyphs + *text * 64);
        int w = gFontWidths[*text][0], i, j;
        for (j = 0; j < 16; j++)
            for (i = 0; i < w; i++) {
                // The strokes use colours 8 and up, their soft edge 2-7, the paper 1.
                u32 p = (rows[j] >> (i * 4)) & 15;
                int px = x + i, py = y + j;
                if (p >= 8) {
                    if (shadow >= 0)
                        put(px + 1, py + 1, shadow);
                    put(px, py, color);
                }
            }
        x += w;
    }
    return x;
}

void ui_text_in(const uint8_t *text, int x, int y, int w, int align, int color, int shadow) {
    int width = ui_text_width(text);
    ui_text(text, x + (align == ALIGN_CENTER ? (w - width) / 2 : align == ALIGN_RIGHT ? w - width : 0), y, color, shadow);
}

const uint8_t *ui_encode(const char *ascii) {
    static u8 buffers[4][64];
    static int next;
    static const char marks[] = "-.,'~/:?!\"()";
    u8 *out = buffers[next++ & 3];
    int n = 0, i;

    for (; *ascii && n < 62; ascii++) {
        int c = *ascii, code = 0;
        if (c >= 'A' && c <= 'Z')
            code = c - 'A' + 1;
        else if (c >= 'a' && c <= 'z')
            code = c - 'a' + 0x1B;
        else if (c >= '0' && c <= '9')
            code = c - '0' + 0x35;
        else if (c == '$')
            code = 0x4C;
        else
            for (i = 0; marks[i]; i++)
                if (marks[i] == c)
                    code = 0x3F + i;
        out[n++] = code;
    }
    out[n] = 0xFE;
    return out;
}

void ui_label(const char *ascii, int x, int y, int w, int align, int color, int shadow) {
    ui_text_in(ui_encode(ascii), x, y, w, align, color, shadow);
}
