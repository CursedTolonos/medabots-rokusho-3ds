// The game's ROM image: checked, then linked to the native code.
//
// The code is the one of the Rokusho version. The Metabee version has the same code and data but for a few constants
// (METABEE in version.h) and texts, only its data lies 32 or 36 bytes further up. So its ROM image is rearranged here to
// have everything where the Rokusho version has it, and both run with the same tables of addresses.
#include <string.h>

#include "gba_mem.h"
#include "port.h"
#include "rom_fixups.h"
#include "version.h"

enum GameVersion gGameVersion;

// Tables in the ROM whose words are RAM, VRAM or register addresses: {offset, bytes, bytes between words}.
static const struct {
    uint32_t offset, size, step;
} sAddressTables[] = {
    {0x0ABBFC, 0x10, 4},  // gTextBufferPtrs: the 4 text buffers
    {0x0AEA04, 0xBF8, 16}, // gSpriteAnimGfx: VRAM destination of each animated sprite sheet
    {0x3D1C04, 0x10, 4},  // gMedabotSpriteNodeDescs: the 4 part layers
    {0x3D6070, 0x6C, 4},  // gFieldDebugEventValues, MessageValues, SoundValues
    {0x4873B8, 0x18, 4},  // gSoundFifoAddrs, gSoundTimerRegs, gSoundFifoDmaCnt
};

static const struct {
    char header[17]; // title, code and maker; the revision is 0
    uint32_t crc32;
} sGames[GAME_VERSIONS] = {
    [GAME_ROKUSHO] = {"MEDABOTSRKSVA9BE", 0xE144DED2}, // Medabots - Rokusho Version (USA)
    [GAME_METABEE] = {"MEDABOTSMTBVA8BE", 0x59F208FC}, // Medabots - Metabee Version (USA)
};

// The parts of the ROM's data: where they are in the Rokusho version, and how much further up in the Metabee version.
// What lies between two parts is padding or, before the first one, code.
static const struct {
    uint32_t from, to, up;
} sParts[] = {
    {0x0750E0, 0x0AFFB4, 32}, // graphics and tables, up to gWeeklyLectureSfxScript, which is 4 bytes shorter
    {0x0AFFB8, 0x0B1860, 36}, // from gSongTable to the end of a sound effect with 4 more bytes of padding
    {0x0B1860, 0x4872D8, 32}, // to the end of gStoryIntroTexts, whose texts are 4 bytes shorter
    {0x4872DC, 0x7F3270, 36},
};
#define PARTS (sizeof(sParts) / sizeof(sParts[0]))

static void rearrange(uint8_t *rom) {
    uint32_t i, n, value;
    int part;

    for (part = PARTS - 1; part >= 0; part--) // from the end on, as they all move down
        memmove(rom + sParts[part].from, rom + sParts[part].from - sParts[part].up, sParts[part].to - sParts[part].from);
    for (i = 0; i < gRomPointersCount; i++)
        for (n = 0; n < gRomPointers[i].count; n++) {
            uint8_t *p = rom + gRomPointers[i].offset + n * gRomPointers[i].step; // in the music they are not aligned
            memcpy(&value, p, 4);
            for (part = PARTS - 1; part > 0 && value - GBA_ROM_BASE < sParts[part].from - sParts[part].up; part--)
                ;
            value += sParts[part].up;
            memcpy(p, &value, 4);
        }
}

static uint32_t crc32(const uint8_t *p, uint32_t size) {
    static uint32_t table[256];
    uint32_t c, i, k;

    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++)
            c = (c & 1) ? c >> 1 ^ 0xEDB88320 : c >> 1;
        table[i] = c;
    }
    for (c = 0xFFFFFFFF; size; size--)
        c = c >> 8 ^ table[(c ^ *p++) & 0xFF];
    return ~c;
}

enum GameVersion rom_version(const uint8_t *start) {
    int version;

    for (version = 0; version < GAME_VERSIONS; version++)
        if (!memcmp(start + 0xA0, sGames[version].header, 16) && start[0xBC] == 0)
            break;
    return version;
}

enum RomStatus rom_prepare(uint32_t size) {
    uint8_t *rom = (uint8_t *)(uintptr_t)GBA_ROM_BASE;
    uint32_t i, o;

    if (size != GBA_ROM_SIZE)
        return ROM_WRONG_SIZE;
    gGameVersion = rom_version(rom);
    if (gGameVersion == GAME_VERSIONS)
        return ROM_WRONG_GAME;
    if (crc32(rom, size) != sGames[gGameVersion].crc32)
        return ROM_MODIFIED;
    if (METABEE)
        rearrange(rom);
    for (i = 0; i < gRomFixupCount; i++)
        *(uint32_t *)(rom + gRomFixups[i].offset) = (uint32_t)(uintptr_t)gRomFixups[i].function;
    for (i = 0; i < sizeof(sAddressTables) / sizeof(sAddressTables[0]); i++)
        for (o = 0; o < sAddressTables[i].size; o += sAddressTables[i].step) {
            uint32_t *w = (uint32_t *)(rom + sAddressTables[i].offset + o);
            *w = (uint32_t)(uintptr_t)gba_translate(*w);
        }
    return ROM_OK;
}
