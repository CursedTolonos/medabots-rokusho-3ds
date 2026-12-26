// Words of the ROM image that hold addresses (generated: port/generated/rom_fixups.c, rom_pointers.c).
#ifndef GUARD_ROM_FIXUPS_H
#define GUARD_ROM_FIXUPS_H

struct RomFixup { // the address of a game function
    unsigned int offset; // in the ROM image
    void (*function)(void);
};

extern const struct RomFixup gRomFixups[];
extern const unsigned int gRomFixupCount;

struct RomPointers { // addresses of the ROM's own data, `step` bytes from one to the next
    unsigned int offset;
    unsigned short count, step;
};

extern const struct RomPointers gRomPointers[];
extern const unsigned int gRomPointersCount;

#endif
