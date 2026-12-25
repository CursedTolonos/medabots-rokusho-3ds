// LZ decompression for the game's compressed graphics ("Le" header): lz_decompress_dispatch picks the VRAM-safe
// 16-bit-write variant or the byte-wise one by destination address. Used by all graphics loaders.

#include "global.h"

// Byte-wise LZ decoder for WRAM destinations.
static u32 lz_decompress_bytes(const u8 *src, u8 *dst, u32 size);

u32 lz_decompress_dispatch(const u8 *src, void *dst) {
    // PORT: a null pointer reads as something else than this header on the GBA; here it must not be read.
    if (!src || src[0] != 'L' || src[1] != 'e')
        return 0;
    // PORT: VRAM is ordinary memory here, so the byte-wise decoder serves every destination.
    return lz_decompress_bytes(src, dst, src[2] | (src[3] << 8) | (src[4] << 16));
}

static u32 lz_decompress_bytes(const u8 *src, u8 *dst, u32 size) {
    u32 left = size;
    u8 *out = dst;
    const u8 *in = src + 6;
    u8 flags;
    u32 n;
    u32 token;
    u8 *back_ref;

    while (left != 0) {
        flags = *in++;
        for (n = 0; n < 4 && left != 0; n++, flags >>= 2) {
            switch (flags & 3) {
            case 0:
                token = in[0] + (in[1] << 8);
                in += 2;
                back_ref = out - ((token & 0xFFF) + 5);
                token = (token >> 12) + 3;
                left -= token;
                while (token--)
                    *out++ = *back_ref++;
                break;
            case 1:
                token = *in++;
                back_ref = out - ((token & 3) + 1);
                token = (token >> 2) + 2;
                left -= token;
                while (token--)
                    *out++ = *back_ref++;
                break;
            case 3:
                *out++ = *in++;
                *out++ = *in++;
                *out++ = *in++;
                left -= 3;
                break;
            case 2:
                *out++ = *in++;
                left--;
                break;
            }
        }
    }
    return size;
}
