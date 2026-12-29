// The graphics chip's part: it makes the game's picture larger, moves the pattern behind the bottom screen's layer and
// puts the finished screens into the display's buffers.
//
// Making a picture larger takes two steps, first the columns and then the lines. Two dots become three, or three
// become four, in strips: within a strip the chip's own filter finds just the mixtures that ui/screen.c and ui/ui.c
// calculate, and dots at its edges stay as they are.
#include "gpu.h"

#include <3ds.h>
#include <citro3d.h>

#include <string.h>

#define GBA_W 240
#define GBA_H 160
#define FIELD_W 268 // the wide picture of the field
#define TOP_W 400
#define SCREEN_H 240
#define TEX_W 512
#define TEX_H 256

extern const u8 flat_shbin[];
extern const u32 flat_shbin_size;

struct Vertex {
    float x, y, u, v;
};
struct Range { // of vertices
    int first, count;
};
struct Place { // what is drawn on
    float w, h;
    bool screen; // the display's buffers lie on their side
};

static const struct Place sBetweenPlace = {TEX_W, TEX_H, false}, sTopPlace = {TOP_W, SCREEN_H, true},
                          sBottomPlace = {PORT_BOTTOM_W, PORT_BOTTOM_H, true};

static bool sRuns;
static DVLB_s *sShaderFile;
static shaderProgram_s sShader;
static C3D_RenderTarget *sTopTarget, *sBottomTarget, *sBetweenTarget;
static C3D_Tex sView, sBetween, sLayer;
static u16 *sViewUpload[2], *sLayerUpload; // the pictures as the chip can read them: top, bottom
static struct Pattern {
    const uint16_t *px;
    C3D_Tex tex;
} sPatterns[2];

// ---- Memory ----------------------------------------------------------------------------------------------------------
// The chip does not see what is only in the processor's cache. The library would empty the whole cache after each picture,
// and the processor would have to fetch everything again. So here just what the chip reads is written back: the command
// lists, the vertices and the uploads. The rest of the linear memory is only ever touched by the chip.

static bool sFlushAll = true; // for the first picture, and when something new was made
static u32 *sCommands;        // where this picture's command lists begin

static void flush(const void *from, const void *to) {
    if (!sFlushAll && from < to)
        GSPGPU_FlushDataCache(from, (const u8 *)to - (const u8 *)from);
}

// ---- Shapes ----------------------------------------------------------------------------------------------------------

#define STRIPS (2 * (FIELD_W + GBA_H) / 2 + (GBA_W + GBA_H) / 3 + 2)
#define QUADS (STRIPS + 256) // the rest is for each picture's own ones

static struct Vertex *sVertices;
static int sUsed, sFixed; // vertices; the first sFixed ones never change
static struct Range sColumns[2], sLines[2]; // [wide]
static struct Range sMenuColumns, sMenuLines;

// Dots, from the upper left corner; u and v are those of a texture of tw x th.
static void quad(const struct Place *p, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, int tw, int th) {
    struct Vertex c[4], *out = sVertices + sUsed;
    int i;

    if (sUsed + 6 > QUADS * 6)
        return;
    for (i = 0; i < 4; i++) {
        float x = (i & 1 ? x1 : x0) / p->w, y = (i & 2 ? y1 : y0) / p->h;
        c[i].x = p->screen ? 1 - 2 * y : 2 * x - 1;
        c[i].y = p->screen ? 1 - 2 * x : 1 - 2 * y;
        c[i].u = (i & 1 ? u1 : u0) / tw;
        c[i].v = 1 - (i & 2 ? v1 : v0) / th;
    }
    out[0] = c[0], out[1] = c[1], out[2] = c[2];
    out[3] = c[2], out[4] = c[1], out[5] = c[3];
    sUsed += 6;
}

// `from` dots become from + 1. The first and the last one are hit in their middle.
static float strip_edge(int from, bool end) {
    float step = (float)(from - 1) / from;
    return end ? from - 0.5f + step / 2 : 0.5f - step / 2;
}

static struct Range columns(int width, int height, int from) { // from the picture to the one in between
    struct Range r = {sUsed, 0};
    int i;
    for (i = 0; i < width / from; i++)
        quad(&sBetweenPlace, i * (from + 1), 0, (i + 1) * (from + 1), height, i * from + strip_edge(from, false), 0,
             i * from + strip_edge(from, true), height, TEX_W, TEX_H);
    r.count = sUsed - r.first;
    return r;
}

static struct Range lines(const struct Place *p, int width, int height, int from) { // from there to the screen
    struct Range r = {sUsed, 0};
    int left = ((int)p->w - width) / 2, x0 = left < 0 ? 0 : left, x1 = left + width > p->w ? p->w : left + width, i;
    for (i = 0; i < height / from; i++)
        quad(p, x0, i * (from + 1), x1, (i + 1) * (from + 1), x0 - left, i * from + strip_edge(from, false), x1 - left,
             i * from + strip_edge(from, true), TEX_W, TEX_H);
    if (height % from) // the last line is alone
        quad(p, x0, i * (from + 1), x1, i * (from + 1) + 1, x0 - left, i * from, x1 - left, i * from + 1, TEX_W, TEX_H);
    r.count = sUsed - r.first;
    return r;
}

static void draw(struct Range r) { C3D_DrawArrays(GPU_TRIANGLES, r.first, r.count); }

static struct Range since(int first) { return (struct Range){first, sUsed - first}; }

// ---- Colours ---------------------------------------------------------------------------------------------------------

static u32 channel(u32 c) { return c << 3 | c >> 2; }

static C3D_TexEnv *stage(int n) {
    C3D_TexEnv *e = C3D_GetTexEnv(n);
    C3D_TexEnvInit(e);
    return e;
}

static void use_texture(C3D_Tex *tex) {
    C3D_TexEnvSrc(stage(0), C3D_Both, GPU_TEXTURE0, 0, 0);
    stage(1);
    stage(2);
    C3D_TexBind(0, tex);
}

// Pictures of the game have red and blue the other way round than the chip.
static void use_game_texture(C3D_Tex *tex) {
    static const GPU_TEVOP_RGB from[3] = {GPU_TEVOP_RGB_SRC_R, GPU_TEVOP_RGB_SRC_G, GPU_TEVOP_RGB_SRC_B};
    static const u32 to[3] = {0xFFFF0000, 0xFF00FF00, 0xFF0000FF};
    int i;
    for (i = 0; i < 3; i++) {
        C3D_TexEnv *e = stage(i);
        C3D_TexEnvSrc(e, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
        C3D_TexEnvSrc(e, C3D_Alpha, GPU_TEXTURE0, 0, 0);
        C3D_TexEnvOpRgb(e, from[i], GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
        C3D_TexEnvFunc(e, C3D_RGB, i ? GPU_MULTIPLY_ADD : GPU_MODULATE);
        C3D_TexEnvColor(e, to[i]);
    }
    C3D_TexBind(0, tex);
}

static void use_color(const struct PortShade *s) {
    C3D_TexEnv *e = stage(0);
    C3D_TexEnvSrc(e, C3D_Both, GPU_CONSTANT, 0, 0);
    C3D_TexEnvColor(e, channel(s->color & 31) | channel(s->color >> 5 & 31) << 8 | channel(s->color >> 10 & 31) << 16 |
                           (s->alpha * 255 + 8) / 16 << 24);
    stage(1);
    stage(2);
}

static void see_through(bool on) {
    if (on)
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ZERO);
    else
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
}

// ---- Pictures for the chip ---------------------------------------------------------------------------------------------

#define TO_TEXTURE                                                                                                     \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |                                    \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB5A1) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB5A1) |                   \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))
#define TO_SCREEN                                                                                                      \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |                                    \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565) |                   \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

// Bit 15 set (clear dots) becomes bit 0 not set. Two dots at once; x and w are even.
static void convert(u16 *to, int to_stride, const u16 *from, int from_stride, int w, int h) {
    for (; h > 0; h--, to += to_stride, from += from_stride) {
        const u32 *in = (const u32 *)from, *end = (const u32 *)(from + w);
        u32 *out = (u32 *)to;
        while (in < end) {
            u32 c = *in++;
            *out++ = (c << 1 & 0xFFFEFFFE) | (~c >> 15 & 0x00010001);
        }
    }
}

static void to_texture(C3D_Tex *tex, u16 *upload, int w, int h) {
    C3D_SyncDisplayTransfer((u32 *)upload, GX_BUFFER_DIM(w, h), (u32 *)tex->data, GX_BUFFER_DIM(w, h), TO_TEXTURE);
}

// The same for a picture without clear dots: nothing looks at bit 0. In groups of 8 dots, which the stride has room for.
// The lines outside [from, to) are there already.
static void upload_picture(int which, const uint16_t *px, int stride, int width, int from, int to) {
    u32 *out = (u32 *)(sViewUpload[which] + from * TEX_W);
    int x, y;

    px += from * stride;
    for (y = from; y < to; y++, px += stride, out += TEX_W / 2) {
        const u32 *in = (const u32 *)px;
        for (x = 0; x < width / 2; x += 4) {
            u32 a = in[x], b = in[x + 1], c = in[x + 2], d = in[x + 3];
            out[x] = a << 1;
            out[x + 1] = b << 1;
            out[x + 2] = c << 1;
            out[x + 3] = d << 1;
        }
    }
    flush(sViewUpload[which] + from * TEX_W, sViewUpload[which] + to * TEX_W);
    to_texture(&sView, sViewUpload[which], TEX_W, GBA_H);
}

static int power(int n) {
    int p = 64;
    while (p < n)
        p *= 2;
    return p;
}

// Is uploaded the first time it is needed. There are two: the Medawatch's and the one of the Robattles.
static struct Pattern *pattern(const struct PortBottom *b) {
    int w = power(b->pattern_w), h = power(b->pattern_h), i;
    struct Pattern *p = NULL;
    u16 *upload;

    for (i = 0; i < 2 && !p; i++)
        if (!sPatterns[i].px || sPatterns[i].px == b->pattern)
            p = &sPatterns[i];
    if (!p || p->px)
        return p;
    upload = linearAlloc(w * h * 2); // stays: the chip reads it later
    if (!upload || !C3D_TexInit(&p->tex, w, h, GPU_RGBA5551))
        return NULL;
    memset(upload, 0, w * h * 2);
    convert(upload, w, b->pattern, b->pattern_w, b->pattern_w, b->pattern_h);
    C3D_TexSetFilter(&p->tex, GPU_NEAREST, GPU_NEAREST);
    to_texture(&p->tex, upload, w, h);
    sFlushAll = true;
    p->px = b->pattern;
    return p;
}

// ---- The screens -------------------------------------------------------------------------------------------------------

static void enlarge(C3D_RenderTarget *target, struct Range across, struct Range down) {
    C3D_FrameDrawOn(sBetweenTarget);
    use_game_texture(&sView);
    draw(across);
    C3D_FrameDrawOn(target);
    use_texture(&sBetween);
    draw(down);
}

static void draw_top(const struct PortTop *top) {
    bool wide = top->width == FIELD_W;

    upload_picture(0, top->picture, top->stride, top->width, top->from, top->to);
    if (!wide)
        C3D_RenderTargetClear(sTopTarget, C3D_CLEAR_COLOR, 0, 0);
    enlarge(sTopTarget, sColumns[wide], sLines[wide]);
}

static void draw_pattern(const struct PortBottom *b) {
    struct Pattern *p = pattern(b);
    int first = sUsed, w = b->pattern_w, h = b->pattern_h, x, y;

    if (!p)
        return;
    for (y = -b->pattern_y; y < PORT_BOTTOM_H; y += h)
        for (x = -b->pattern_x; x < PORT_BOTTOM_W; x += w) {
            int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
            int x1 = x + w > PORT_BOTTOM_W ? PORT_BOTTOM_W : x + w, y1 = y + h > PORT_BOTTOM_H ? PORT_BOTTOM_H : y + h;
            quad(&sBottomPlace, x0, y0, x1, y1, x0 - x, y0 - y, x1 - x, y1 - y, p->tex.width, p->tex.height);
        }
    use_game_texture(&p->tex);
    draw(since(first));
}

static void draw_shades(const struct PortBottom *b) {
    int i;

    see_through(true);
    for (i = 0; i < b->shade_count; i++) {
        const struct PortArea *a = &b->shades[i].area;
        int first = sUsed;
        quad(&sBottomPlace, a->x, a->y, a->x + a->w, a->y + a->h, 0, 0, 0, 0, 1, 1);
        use_color(&b->shades[i]);
        draw(since(first));
    }
    see_through(false);
}

static void upload_layer(const struct PortBottom *b) {
    int i;

    for (i = 0; i < b->change_count; i++) {
        const struct PortArea *a = &b->changed[i];
        int x = a->x & ~1, w = (a->x + a->w - x + 1) & ~1;
        convert(sLayerUpload + a->y * TEX_W + x, TEX_W, b->layer + a->y * PORT_BOTTOM_W + x, PORT_BOTTOM_W, w, a->h);
        flush(sLayerUpload + a->y * TEX_W, sLayerUpload + (a->y + a->h) * TEX_W);
    }
    if (b->change_count)
        to_texture(&sLayer, sLayerUpload, TEX_W, TEX_H);
}

static void draw_bottom(const struct PortBottom *b) {
    int first;

    upload_layer(b);
    if (b->picture) {
        upload_picture(1, b->picture, b->stride, GBA_W, b->from, b->to);
        enlarge(sBottomTarget, sMenuColumns, sMenuLines);
    } else {
        C3D_FrameDrawOn(sBottomTarget);
        if (b->pattern)
            draw_pattern(b);
    }
    if (b->shade_count)
        draw_shades(b);
    first = sUsed;
    quad(&sBottomPlace, 0, 0, PORT_BOTTOM_W, PORT_BOTTOM_H, 0, 0, PORT_BOTTOM_W, PORT_BOTTOM_H, TEX_W, TEX_H);
    use_game_texture(&sLayer);
    C3D_AlphaTest(true, GPU_GREATER, 127);
    draw(since(first));
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
}

void gpu_wait(void) {
    C3D_FrameBegin(0);
    GPUCMD_GetBuffer(&sCommands, NULL, NULL);
}

void gpu_draw(const struct PortTop *top, const struct PortBottom *bottom) {
    sUsed = sFixed;
    if (top)
        draw_top(top);
    if (bottom)
        draw_bottom(bottom);
    if (sFlushAll) {
        C3D_FrameEnd(0);
        sFlushAll = false;
    } else {
        // Each upload has ended a command list and begun the next one behind it. The library takes care of the last.
        u32 *last;
        GPUCMD_GetBuffer(&last, NULL, NULL);
        flush(sCommands, last);
        flush(sVertices + sFixed, sVertices + sUsed);
        C3D_FrameEnd(GX_CMDLIST_FLUSH);
    }
}

void gpu_finish(uint16_t *const shown[2]) {
    int screen, i;
    // The buffers are exchanged as soon as the chip has filled them.
    for (screen = 0; screen < 2; screen++) {
        for (i = 0; i < 1000 && (uint16_t *)gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL) == shown[screen]; i++)
            svcSleepThread(100000);
        if (shown[screen])
            GSPGPU_InvalidateDataCache(shown[screen], (screen == GFX_TOP ? TOP_W : PORT_BOTTOM_W) * SCREEN_H * 2);
    }
}

// ---- Start and end -----------------------------------------------------------------------------------------------------

bool gpu_runs(void) { return sRuns; }

static bool make_pictures(void) {
    int i;

    for (i = 0; i < 2; i++)
        if (!(sViewUpload[i] = linearAlloc(TEX_W * GBA_H * 2)))
            return false;
    sLayerUpload = linearAlloc(TEX_W * TEX_H * 2);
    sVertices = linearAlloc(QUADS * 6 * sizeof(struct Vertex));
    if (!sLayerUpload || !sVertices || !C3D_TexInitVRAM(&sView, TEX_W, TEX_H, GPU_RGBA5551) ||
        !C3D_TexInitVRAM(&sBetween, TEX_W, TEX_H, GPU_RGBA8) || !C3D_TexInit(&sLayer, TEX_W, TEX_H, GPU_RGBA5551))
        return false;
    memset(sLayerUpload, 0, TEX_W * TEX_H * 2);
    C3D_TexSetFilter(&sView, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilter(&sBetween, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilter(&sLayer, GPU_NEAREST, GPU_NEAREST);
    sTopTarget = C3D_RenderTargetCreate(SCREEN_H, TOP_W, GPU_RB_RGB565, -1);
    sBottomTarget = C3D_RenderTargetCreate(SCREEN_H, PORT_BOTTOM_W, GPU_RB_RGB565, -1);
    sBetweenTarget = C3D_RenderTargetCreateFromTex(&sBetween, GPU_TEXFACE_2D, 0, -1);
    return sTopTarget && sBottomTarget && sBetweenTarget;
}

bool gpu_start(void) {
    C3D_AttrInfo *attributes;
    C3D_BufInfo *buffers;
    int wide;

    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE))
        return false;
    sShaderFile = DVLB_ParseFile((u32 *)flat_shbin, flat_shbin_size);
    if (!make_pictures() || !sShaderFile) {
        C3D_Fini();
        return false;
    }
    shaderProgramInit(&sShader);
    shaderProgramSetVsh(&sShader, &sShaderFile->DVLE[0]);
    C3D_BindProgram(&sShader);
    C3D_RenderTargetSetOutput(sTopTarget, GFX_TOP, GFX_LEFT, TO_SCREEN);
    C3D_RenderTargetSetOutput(sBottomTarget, GFX_BOTTOM, GFX_LEFT, TO_SCREEN);

    for (wide = 0; wide < 2; wide++) {
        int width = wide ? FIELD_W : GBA_W;
        sColumns[wide] = columns(width, GBA_H, 2);
        sLines[wide] = lines(&sTopPlace, width / 2 * 3, GBA_H, 2);
    }
    sMenuColumns = columns(GBA_W, GBA_H, 3);
    sMenuLines = lines(&sBottomPlace, PORT_BOTTOM_W, GBA_H, 3);
    sFixed = sUsed;

    attributes = C3D_GetAttrInfo();
    AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 2);
    AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 2);
    buffers = C3D_GetBufInfo();
    BufInfo_Init(buffers);
    BufInfo_Add(buffers, sVertices, sizeof(struct Vertex), 2, 0x10);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    see_through(false);
    return sRuns = true;
}

void gpu_stop(void) {
    if (!sRuns)
        return;
    sRuns = false;
    shaderProgramFree(&sShader);
    DVLB_Free(sShaderFile);
    C3D_Fini();
}
