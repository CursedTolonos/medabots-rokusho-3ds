#include "gba_mem.h"

#include <stddef.h>

// Padding after each region catches the few reads that run past the end on a GBA (where memory mirrors).
// The PC test build makes it pages of its own that fault (see platform/host/main.c).
#ifdef PORT_GUARD_PAGES
#define REGION(name, size, pad) unsigned char name[(((size) + 0xFFF) & ~0xFFF) + PORT_GUARD_SIZE] __attribute__((aligned(4096)))
#else
#define REGION(name, size, pad) unsigned char name[(size) + (pad)] __attribute__((aligned(32)))
#endif
REGION(gbaEwram, 0x40000, 0x1000);
REGION(gbaIwram, 0x8000, 0x100);
REGION(gbaIo, 0x400, 0x40);
REGION(gbaPltt, 0x400, 0x40);
REGION(gbaVram, 0x18000, 0x8000);
REGION(gbaOam, 0x400, 0x40);

void *gba_translate(unsigned int address) {
    switch (address >> 24) {
    case 2:
        return gbaEwram + (address & 0x3FFFF);
    case 3:
        return gbaIwram + (address & 0x7FFF);
    case 4:
        return gbaIo + (address & 0x3FF);
    case 5:
        return gbaPltt + (address & 0x3FF);
    case 6:
        return gbaVram + (address & 0x1FFFF);
    case 7:
        return gbaOam + (address & 0x3FF);
    }
    return (void *)(size_t)address;
}
