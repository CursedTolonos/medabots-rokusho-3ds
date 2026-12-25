// BIOS calls and library functions of the GBA SDK the game links against, in C.
#include <stdint.h>
#include <string.h>

#include "gba_mem.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t s16;
typedef int32_t s32;

// The BIOS functions do nothing when the source is in the BIOS itself. The game relies on it: some of its tables
// have a null pointer where there is nothing to load (the animations of the Silver Locket's effect, for one).
static int in_bios(const void *src) { return (uintptr_t)src < 0x4000; }

void CpuSet(const void *src, void *dst, unsigned int control) {
    u32 count = control & 0x1FFFFF, i;

    if (in_bios(src))
        return;
    if (control & (1u << 26)) {
        const u32 *s = (const u32 *)((uintptr_t)src & ~3u);
        u32 *d = (u32 *)((uintptr_t)dst & ~3u);
        if (control & (1u << 24)) {
            u32 v = *s;
            for (i = 0; i < count; i++)
                d[i] = v;
        } else {
            for (i = 0; i < count; i++)
                d[i] = s[i];
        }
    } else {
        const u16 *s = (const u16 *)((uintptr_t)src & ~1u);
        u16 *d = (u16 *)((uintptr_t)dst & ~1u);
        if (control & (1u << 24)) {
            u16 v = *s;
            for (i = 0; i < count; i++)
                d[i] = v;
        } else {
            for (i = 0; i < count; i++)
                d[i] = s[i];
        }
    }
}

void CpuFastSet(const void *src, void *dst, unsigned int control) {
    u32 words = ((control & 0x1FFFFF) + 7) & ~7u;
    CpuSet(src, dst, words | (control & (1u << 24)) | (1u << 26));
}

s32 Div(s32 num, s32 den) { return den ? num / den : 0; }
s32 DivArm(s32 den, s32 num) { return den ? num / den : 0; }
s32 Mod(s32 num, s32 den) { return den ? num % den : 0; }

u32 Sqrt(u32 n) {
    u32 root = 0, bit = 1u << 30;

    while (bit > n)
        bit >>= 2;
    while (bit) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

static void lz77(const u8 *src, u8 *dst) {
    u32 size, done = 0;

    if (in_bios(src))
        return;
    size = src[1] | (src[2] << 8) | (src[3] << 16);
    src += 4;
    while (done < size) {
        u32 flags = *src++, i;
        for (i = 0; i < 8 && done < size; i++, flags <<= 1) {
            if (flags & 0x80) {
                u32 len = (src[0] >> 4) + 3, back = (((src[0] & 15) << 8) | src[1]) + 1;
                src += 2;
                while (len-- && done < size) {
                    dst[done] = done >= back ? dst[done - back] : 0;
                    done++;
                }
            } else {
                dst[done++] = *src++;
            }
        }
    }
}

void LZ77UnCompWram(const void *src, void *dst) { lz77(src, dst); }
void LZ77UnCompVram(const void *src, void *dst) { lz77(src, dst); }

struct ObjAffineSrc {
    s16 sx, sy;
    u16 angle, pad;
};

// Quarter-wave sine in 2.14 fixed point, one entry per 1/256 turn, rounded as the BIOS table.
static const s16 sQuarterSine[65] = {
    0,     402,   804,   1205,  1606,  2006,  2404,  2801,  3196,  3590,  3981,  4370,  4756,
    5139,  5520,  5897,  6270,  6639,  7005,  7366,  7723,  8076,  8423,  8765,  9102,  9434,
    9760,  10080, 10394, 10702, 11003, 11297, 11585, 11866, 12140, 12406, 12665, 12916, 13160,
    13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978, 15137, 15286, 15426, 15557,
    15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379, 16384};

static s32 bios_sin(u32 a) {
    a &= 0xFF;
    if (a < 0x40)
        return sQuarterSine[a];
    if (a < 0x80)
        return sQuarterSine[0x80 - a];
    if (a < 0xC0)
        return -sQuarterSine[a - 0x80];
    return -sQuarterSine[0x100 - a];
}

void ObjAffineSet(const void *src_, void *dst_, s32 count, s32 offset) {
    const struct ObjAffineSrc *src = src_;
    u8 *dst = dst_;

    while (count-- > 0) {
        s32 s = bios_sin(src->angle >> 8), c = bios_sin((src->angle >> 8) + 0x40);
        *(s16 *)(dst) = (src->sx * c) >> 14;
        *(s16 *)(dst + offset) = -((src->sx * s) >> 14);
        *(s16 *)(dst + offset * 2) = (src->sy * s) >> 14;
        *(s16 *)(dst + offset * 3) = (src->sy * c) >> 14;
        dst += offset * 4;
        src++;
    }
}

void *memcpy_optimized(void *dst, const void *src, unsigned int n) { return memcpy(dst, src, n); }
void *custom_memset(void *dst, int c, unsigned int n) { return memset(dst, c, n); }

void port_dma_run(const void *src_, void *dst_, unsigned int control) {
    u32 count = control & 0xFFFF, cnt = control >> 16, i;
    const u8 *src = src_;
    u8 *dst = dst_;
    int size = (cnt & 0x400) ? 4 : 2;
    int ds = ((cnt >> 5) & 3) == 1 ? -size : ((cnt >> 5) & 3) == 2 ? 0 : size;
    int ss = ((cnt >> 7) & 3) == 1 ? -size : ((cnt >> 7) & 3) == 2 ? 0 : size;

    if (!(cnt & 0x8000) || in_bios(src))
        return;
    if (!count)
        count = 0x10000;
    src = (const u8 *)((uintptr_t)src & ~(uintptr_t)(size - 1));
    dst = (u8 *)((uintptr_t)dst & ~(uintptr_t)(size - 1));
    if (size == 4) {
        for (i = 0; i < count; i++, src += ss, dst += ds)
            *(u32 *)dst = *(const u32 *)src;
    } else {
        for (i = 0; i < count; i++, src += ss, dst += ds)
            *(u16 *)dst = *(const u16 *)src;
    }
}

// Referenced by data tables and dead code only; interrupts are plain calls in this port.
void irq_dispatch_arm(void) {}
void link_buffer_swap_arm(void) {}
