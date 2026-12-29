// The scanline renderer: draws the picture described by the GBA's registers and memory.
#ifndef GUARD_PPU_H
#define GUARD_PPU_H

#include <stdint.h>

#define PPU_MAX_WIDTH 272

struct PpuView {
    uint16_t *out; // BGR555 pixels
    int stride;    // pixels per output line
    int x0;        // GBA screen x of the first column; negative shows more than the GBA did
    int width;     // up to PPU_MAX_WIDTH
    int hide;      // DISPCNT layer bits (0x100 = BG0 ... 0x1000 = sprites) to leave out
    int text_from;                // the first line that shows BG0
    int text_shift;               // columns to move BG0 by, which keeps text windows centred in a wide view
    const uint8_t *hide_sprites; // one byte per OAM entry, nonzero = leave out; or NULL
};

struct PpuLines { // from is the first one, to is behind the last one
    int from, to;
};

// Draws the lines that may have changed since the last call; the others are still there in view->out, which nobody else
// writes to. Returns where the drawn ones are; from == to: the picture is the same. Without a view only the HBlank effects run.
struct PpuLines ppu_render(const struct PpuView *view);

// The game's HBlank interrupt handler.
extern void (*gPpuHblank)(void);

#endif
