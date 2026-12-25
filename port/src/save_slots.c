// Several saves for the one the cartridge had. The game reads its save when the title menu opens, so a slot
// chosen on the title screen simply becomes the cartridge's content.
#include "global.h"

#include <string.h>

#include "port.h"

int gSaveSlot;

static struct SaveInfo sInfo[SAVE_SLOTS];
static bool sKnown[SAVE_SLOTS];

// The first bytes of the save block, put back in the order the game uses (see save.c).
static void read_info(const u8 *image, struct SaveInfo *info) {
    struct GBA_ALIGN {
        u8 magic[16];
        struct PlayerRecord player;
    } head;
    u32 i;

    for (i = 0; i < sizeof(head); i++)
        ((u8 *)&head)[i] = image[i ^ 7];
    memset(info, 0, sizeof(*info));
    if (memcmp(head.magic, gSaveMagic, 16))
        return;
    info->used = true;
    memcpy(info->name, head.player.name, 16);
    info->name[16] = 0xFE;
    info->minutes = head.player.playTime / 3600;
}

const struct SaveInfo *save_info(int slot) {
    if (!sKnown[slot]) {
        static u8 image[SAVE_SIZE];
        if (slot == gSaveSlot) {
            read_info(gSaveImage, &sInfo[slot]);
        } else {
            platform_save_read(slot, image, SAVE_SIZE);
            read_info(image, &sInfo[slot]);
        }
        sKnown[slot] = true;
    }
    return &sInfo[slot];
}

void save_open(int slot) {
    if (slot < 0 || slot >= SAVE_SLOTS)
        slot = 0;
    save_store(); // anything the open slot still has to write
    gSaveSlot = slot;
    platform_save_read(slot, gSaveImage, SAVE_SIZE);
}

void save_store(void) {
    if (gSaveDirty) {
        gSaveDirty = false;
        sKnown[gSaveSlot] = false;
        platform_save_write(gSaveSlot, gSaveImage, SAVE_SIZE);
    }
}
