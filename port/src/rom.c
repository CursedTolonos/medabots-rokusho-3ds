// The game's ROM image: checked, then linked to the native code.
#include <string.h>

#include "gba_mem.h"
#include "port.h"
#include "rom_fixups.h"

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

#define ROM_CRC32 0xE144DED2 // Medabots - Rokusho Version (USA)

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

enum RomStatus rom_prepare(uint32_t size) {
    uint8_t *rom = (uint8_t *)(uintptr_t)GBA_ROM_BASE;
    uint32_t i, o;

    if (size != GBA_ROM_SIZE)
        return ROM_WRONG_SIZE;
    if (memcmp(rom + 0xA0, "MEDABOTSRKSVA9BE", 16) || rom[0xBC] != 0)
        return ROM_WRONG_GAME;
    if (crc32(rom, size) != ROM_CRC32)
        return ROM_MODIFIED;
    for (i = 0; i < gRomFixupCount; i++)
        *(uint32_t *)(rom + gRomFixups[i].offset) = (uint32_t)(uintptr_t)gRomFixups[i].function;
    for (i = 0; i < sizeof(sAddressTables) / sizeof(sAddressTables[0]); i++)
        for (o = 0; o < sAddressTables[i].size; o += sAddressTables[i].step) {
            uint32_t *w = (uint32_t *)(rom + sAddressTables[i].offset + o);
            *w = (uint32_t)(uintptr_t)gba_translate(*w);
        }
    return ROM_OK;
}
