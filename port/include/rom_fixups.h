// Words of the ROM image that hold the address of a game function (generated: port/generated/rom_fixups.c).
#ifndef GUARD_ROM_FIXUPS_H
#define GUARD_ROM_FIXUPS_H

struct RomFixup {
    unsigned int offset; // in the ROM image
    void (*function)(void);
};

extern const struct RomFixup gRomFixups[];
extern const unsigned int gRomFixupCount;

#endif
