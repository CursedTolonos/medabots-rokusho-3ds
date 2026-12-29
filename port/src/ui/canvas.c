#include "global.h"

#include <string.h>

#include "canvas.h"

uint16_t gUi[UI_W * UI_H];
struct PortBottom gUiBottom;

#define SPREAD_MASK 0x03E07C1Fu

static inline u32 mix(u32 under, u32 over, u32 alpha) {
    u32 a = (under | under << 16) & SPREAD_MASK, b = (over | over << 16) & SPREAD_MASK;
    u32 s = ((a * (16 - alpha) + b * alpha) >> 4) & SPREAD_MASK;
    return (s | s >> 16) & 0x7FFF;
}

// ---- Steps ---------------------------------------------------------------------------------------------------------
// What a dot of the layer looks like only depends on the steps that cover it and on their order. So where all steps
// are the same as last time nothing has to be drawn.

#define STEPS 256

struct Area { // x1 and y1 are exclusive
    short x0, y0, x1, y1;
};

static const struct Area sWhole = {0, 0, UI_W, UI_H};
static struct {
    struct Area area;
    u32 key;
} sSteps[2][STEPS];
static int sCount[2], sNow; // sSteps[sNow] are the ones of this picture
static bool sNoting;
static struct Area sClip;

static struct Area common(struct Area a, struct Area b) {
    if (a.x0 < b.x0)
        a.x0 = b.x0;
    if (a.y0 < b.y0)
        a.y0 = b.y0;
    if (a.x1 > b.x1)
        a.x1 = b.x1;
    if (a.y1 > b.y1)
        a.y1 = b.y1;
    return a;
}

static bool empty(struct Area a) { return a.x0 >= a.x1 || a.y0 >= a.y1; }

static struct Area both(struct Area a, struct Area b) {
    if (b.x0 < a.x0)
        a.x0 = b.x0;
    if (b.y0 < a.y0)
        a.y0 = b.y0;
    if (b.x1 > a.x1)
        a.x1 = b.x1;
    if (b.y1 > a.y1)
        a.y1 = b.y1;
    return a;
}

static int size(struct Area a) { return (a.x1 - a.x0) * (a.y1 - a.y0); }

uint32_t ui_key(uint32_t key, uint32_t value) {
    key = (key ^ value) * 0x9E3779B1u;
    return key ^ key >> 15;
}

// The part of a step that is to be drawn now; false if there is none.
static bool step(int x, int y, int w, int h, u32 key, struct Area *part) {
    struct Area area = common((struct Area){x, y, x + w, y + h}, sNoting ? sWhole : sClip);

    if (empty(area))
        return false;
    if (!sNoting) {
        *part = area;
        return true;
    }
    if (sCount[sNow] < STEPS) {
        sSteps[sNow][sCount[sNow]].area = area;
        sSteps[sNow][sCount[sNow]].key = ui_key(ui_key(ui_key(key, x), y), w << 16 | h);
    }
    sCount[sNow]++;
    return false;
}

static void change(struct Area area) {
    struct PortArea *c = gUiBottom.changed;
    int i, best = 0, least = 0x7FFFFFFF;

    for (i = 0; i < gUiBottom.change_count; i++) {
        struct Area old = {c[i].x, c[i].y, c[i].x + c[i].w, c[i].y + c[i].h};
        int more = size(both(old, area)) - size(old);
        if (more < least) {
            least = more;
            best = i;
        }
    }
    // Into one that is there already, unless a lot would be drawn in vain.
    if (gUiBottom.change_count && (least < size(area) + 400 || gUiBottom.change_count == PORT_AREAS))
        area = both((struct Area){c[best].x, c[best].y, c[best].x + c[best].w, c[best].y + c[best].h}, area);
    else
        best = gUiBottom.change_count++;
    c[best] = (struct PortArea){area.x0, area.y0, area.x1 - area.x0, area.y1 - area.y0};
}

static bool same(int now, int before) {
    return sSteps[sNow][now].key == sSteps[!sNow][before].key &&
           memcmp(&sSteps[sNow][now].area, &sSteps[!sNow][before].area, sizeof(struct Area)) == 0;
}

static void compare(void) {
    int now = sCount[sNow], before = sCount[!sNow], first = 0, i;

    if (now > STEPS || before > STEPS) {
        change(sWhole);
        return;
    }
    if (now == before) {
        for (i = 0; i < now; i++)
            if (!same(i, i)) {
                change(sSteps[!sNow][i].area);
                change(sSteps[sNow][i].area);
            }
        return;
    }
    while (first < now && first < before && same(first, first)) // some steps in between are new or gone
        first++;
    while (now > first && before > first && same(now - 1, before - 1))
        now--, before--;
    for (i = first; i < before; i++)
        change(sSteps[!sNow][i].area);
    for (i = first; i < now; i++)
        change(sSteps[sNow][i].area);
}

static u32 behind_key(void) {
    const struct PortBottom *b = &gUiBottom;
    u32 key = ui_key(b->shade_count, (u32)(uintptr_t)b->pattern);
    int i;

    if (b->pattern)
        key = ui_key(key, b->pattern_x << 16 | b->pattern_y);
    for (i = 0; i < b->shade_count; i++) {
        const struct PortShade *s = &b->shades[i];
        key = ui_key(ui_key(key, s->area.x << 16 | (s->area.y & 0xFFFF)), s->area.w << 16 | (s->area.h & 0xFFFF));
        key = ui_key(key, s->color << 16 | s->alpha);
    }
    return key;
}

static u32 sBehind;
static bool sChanged;

bool ui_changed(void) { return sChanged; }

void ui_update(void (*draw)(void), bool all) {
    u32 before = sBehind;
    int i, y;

    sNow = !sNow;
    sCount[sNow] = 0;
    gUiBottom.layer = gUi;
    gUiBottom.pattern = NULL;
    gUiBottom.shade_count = gUiBottom.change_count = 0;
    sNoting = true;
    draw();
    sNoting = false;
    if (all)
        change(sWhole);
    else
        compare();
    sBehind = behind_key();
    sChanged = gUiBottom.change_count || sBehind != before;
    for (i = 0; i < gUiBottom.change_count; i++) {
        const struct PortArea *c = &gUiBottom.changed[i];
        int x;
        sClip = (struct Area){c->x, c->y, c->x + c->w, c->y + c->h};
        for (y = sClip.y0; y < sClip.y1; y++)
            for (x = sClip.x0; x < sClip.x1; x++)
                gUi[y * UI_W + x] = ART_CLEAR;
        draw();
    }
}

void ui_everywhere(void) { sClip = sWhole; }

bool ui_step(int x, int y, int w, int h, uint32_t key) {
    struct Area part;
    return step(x, y, w, h, ui_key('d', key), &part);
}

static inline void put(int x, int y, u32 c) {
    if (!(c & ART_CLEAR) && x >= sClip.x0 && x < sClip.x1 && y >= sClip.y0 && y < sClip.y1)
        gUi[y * UI_W + x] = c;
}

void ui_dot(int x, int y, int color) { put(x, y, color); }

// ---- The steps -------------------------------------------------------------------------------------------------------

static u32 sheet_key(u32 kind, const struct Sheet *s, int sx, int sy) {
    return ui_key(ui_key(kind, s - gArt), sx << 16 | sy);
}

void ui_pattern(const struct Sheet *s, int ox, int oy) {
    gUiBottom.pattern = s->px;
    gUiBottom.pattern_w = s->w;
    gUiBottom.pattern_h = s->h;
    gUiBottom.pattern_x = (u32)ox % s->w;
    gUiBottom.pattern_y = (u32)oy % s->h;
}

void ui_fill(int x, int y, int w, int h, int color) {
    struct Area a;
    int i;
    if (step(x, y, w, h, ui_key('f', color), &a))
        for (; a.y0 < a.y1; a.y0++)
            for (i = a.x0; i < a.x1; i++)
                gUi[a.y0 * UI_W + i] = color;
}

void ui_shade(int x, int y, int w, int h, int color, int alpha) {
    struct Area a;
    int i;
    // What is behind the layer gets its shade when the screen is put together.
    if (sNoting && gUiBottom.shade_count < PORT_SHADES)
        gUiBottom.shades[gUiBottom.shade_count++] = (struct PortShade){{x, y, w, h}, color, alpha};
    if (step(x, y, w, h, ui_key(ui_key('s', color), alpha), &a))
        for (; a.y0 < a.y1; a.y0++)
            for (i = a.x0; i < a.x1; i++) {
                u16 *p = &gUi[a.y0 * UI_W + i];
                if (!(*p & ART_CLEAR))
                    *p = mix(*p, color, alpha);
            }
}

void ui_sheet(const struct Sheet *s, int sx, int sy, int w, int h, int x, int y) {
    struct Area a;
    int i, j;
    if (step(x, y, w, h, sheet_key('p', s, sx, sy), &a))
        for (j = a.y0; j < a.y1; j++)
            for (i = a.x0; i < a.x1; i++) {
                u32 c = s->px[(sy + j - y) * s->w + sx + i - x];
                if (!(c & ART_CLEAR))
                    gUi[j * UI_W + i] = c;
            }
}

void ui_sheet_double(const struct Sheet *s, int sx, int sy, int w, int h, int x, int y) {
    struct Area a;
    int i, j;
    if (step(x, y, w * 2, h * 2, sheet_key('2', s, sx, sy), &a))
        for (j = a.y0; j < a.y1; j++)
            for (i = a.x0; i < a.x1; i++) {
                u32 c = s->px[(sy + (j - y) / 2) * s->w + sx + (i - x) / 2];
                if (!(c & ART_CLEAR))
                    gUi[j * UI_W + i] = c;
            }
}

void ui_picture(const uint16_t *px, int stride, int pw, int ph, int left, int top, int x, int y, int w, int h, int version) {
    struct Area a, in;
    int i, j;
    if (!step(x, y, w, h, ui_key(ui_key('m', version), left << 16 | (top & 0xFFFF)), &a))
        return;
    in = common(a, (struct Area){x - left, y - top, x - left + pw, y - top + ph});
    for (j = a.y0; j < a.y1; j++) {
        u16 *out = gUi + j * UI_W;
        if (empty(in) || j < in.y0 || j >= in.y1) {
            for (i = a.x0; i < a.x1; i++)
                out[i] = 0;
            continue;
        }
        for (i = a.x0; i < in.x0; i++)
            out[i] = 0;
        memcpy(out + in.x0, px + (top + j - y) * stride + left + in.x0 - x, (in.x1 - in.x0) * 2);
        for (i = in.x1; i < a.x1; i++)
            out[i] = 0;
    }
}

static inline int slice(int i, int size, int src, int edge) {
    if (i < edge)
        return i;
    if (i >= size - edge)
        return src - (size - i);
    return src / 2;
}

static void stretched_row(const u16 *row, const u8 *columns, struct Area a, int x, int y) {
    u16 *out = gUi + y * UI_W;
    int i;
    for (i = a.x0; i < a.x1; i++) {
        u32 c = row[columns[i - x]];
        if (!(c & ART_CLEAR))
            out[i] = c;
    }
}

static void slice_columns(u8 *columns, int w, int src, int edge) {
    int i;
    for (i = 0; i < w && i < UI_W; i++)
        columns[i] = slice(i, w, src, edge);
}

void ui_box(const struct Sheet *s, int sx, int sy, int sw, int sh, int edge_x, int edge_y, int x, int y, int w, int h) {
    static u8 columns[UI_W];
    struct Area a;
    int j;
    if (!step(x, y, w, h, ui_key(ui_key(sheet_key('b', s, sx, sy), sw << 16 | sh), edge_x << 16 | edge_y), &a))
        return;
    slice_columns(columns, w, sw, edge_x);
    for (j = a.y0; j < a.y1; j++)
        stretched_row(s->px + (sy + slice(j - y, h, sh, edge_y)) * s->w + sx, columns, a, x, j);
}

void ui_window(int x, int y, int w, int h) {
    // The message window has an ornament in the middle of its sides; keep it there in taller windows.
    static u8 columns[UI_W];
    const struct Sheet *s = &gArt[ART_WINDOW];
    int n, mid = (h - 16) / 2;
    struct Area a;
    if (!step(x, y, w, h, 'w', &a))
        return;
    slice_columns(columns, w, 240, 26);
    for (n = a.y0; n < a.y1; n++) {
        int j = n - y;
        int r = j < 12 ? j : j >= h - 12 ? 48 - (h - j) : (h >= 48 && j >= mid && j < mid + 16) ? 16 + j - mid : 11;
        stretched_row(s->px + r * s->w, columns, a, x, n);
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
    int width = ui_text_width(text), end = x + width, n;
    u32 key = ui_key(ui_key('t', color), shadow);
    struct Area a;

    for (n = 0; text[n] < 0xF0; n++)
        key = ui_key(key, text[n]);
    if (!step(x, y, width + 1, 17, key, &a)) // with the shadow
        return end;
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
    return end;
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

void ui_about(bool notice) {
    static const char *const lines[] = {"Version " PORT_VERSION " - github.com/CursedTolonos",
                                        "Free fan-made port, not connected with the",
                                        "owners of Medabots. Use your own ROM."};
    int count = notice ? 3 : 1, y = notice ? 182 : 4, i;

    ui_shade(0, y, UI_W, count * 17 + 4, RGB(0, 0, 0), 8);
    for (i = 0; i < count; i++)
        ui_label(lines[i], 0, y + 2 + i * 17, UI_W, ALIGN_CENTER, i ? INK_LIGHT : INK_YELLOW, RGB(0, 6, 2));
}

// ---- Without a graphics chip -----------------------------------------------------------------------------------------

void ui_compose(uint16_t *out, bool picture) {
    const struct PortBottom *b = &gUiBottom;
    int x, y, i, n;

    for (y = 0; y < UI_H && b->pattern && !picture; y++) {
        const u16 *row = b->pattern + (y + b->pattern_y) % b->pattern_h * b->pattern_w;
        for (x = 0; x < UI_W; x += n) {
            int from = x ? 0 : b->pattern_x;
            n = b->pattern_w - from < UI_W - x ? b->pattern_w - from : UI_W - x;
            memcpy(out + y * UI_W + x, row + from, n * 2);
        }
    }
    for (i = 0; i < b->shade_count; i++) {
        const struct PortShade *s = &b->shades[i];
        struct Area a = common((struct Area){s->area.x, s->area.y, s->area.x + s->area.w, s->area.y + s->area.h}, sWhole);
        for (y = a.y0; y < a.y1; y++)
            for (x = a.x0; x < a.x1; x++)
                if (gUi[y * UI_W + x] & ART_CLEAR)
                    out[y * UI_W + x] = mix(out[y * UI_W + x], s->color, s->alpha);
    }
    for (i = 0; i < UI_W * UI_H; i++)
        if (!(gUi[i] & ART_CLEAR))
            out[i] = gUi[i];
}
