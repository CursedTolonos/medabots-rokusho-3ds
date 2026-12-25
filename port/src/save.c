// The cartridge EEPROM (8 KiB) behind the game's save code. The image keeps each 8-byte unit in the order the
// bits travel on the cartridge bus, which is how emulators store .sav files, so saves can be exchanged.
#include "port.h"

uint8_t gSaveImage[SAVE_SIZE];
bool gSaveDirty;

unsigned short ReadEepromDword(unsigned short address, unsigned short *data) {
    int i;
    if (address >= SAVE_SIZE / 8)
        return 0x80FF;
    for (i = 0; i < 8; i++)
        ((uint8_t *)data)[i] = gSaveImage[address * 8 + 7 - i];
    return 0;
}

unsigned int ProgramEepromDwordEx(unsigned short address, unsigned short *data) {
    int i;
    if (address >= SAVE_SIZE / 8)
        return 0x80FF;
    for (i = 0; i < 8; i++)
        gSaveImage[address * 8 + 7 - i] = ((uint8_t *)data)[i];
    gSaveDirty = true;
    return 0;
}

unsigned short ProgramEepromDword(unsigned short address, unsigned short *data) {
    return ProgramEepromDwordEx(address, data);
}

// EEPROM type and timer set-up: nothing to do here.
unsigned short sub_0807C740(unsigned short kbits) { return kbits == 4 || kbits == 0x40 ? 0 : 1; }
unsigned short sub_0807C7A8(unsigned char timer, void *slot) { return timer > 3; }
void sub_0807C784(void) {} // the EEPROM timer's interrupt handler
