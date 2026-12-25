// The port's own interfaces: core (picture, sound, frame loop) and what a platform has to provide.
#ifndef GUARD_PORT_H
#define GUARD_PORT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GBA_WIDTH 240
#define GBA_HEIGHT 160

// ---- rom.c -------------------------------------------------------------------------------------------
enum RomStatus { ROM_OK, ROM_WRONG_SIZE, ROM_WRONG_GAME, ROM_MODIFIED };
// Checks the ROM image at GBA_ROM_BASE and points its code addresses at the native functions. A ROM with changed
// content is refused: the native code only fits the original's tables.
enum RomStatus rom_prepare(uint32_t size);

// ---- apu.c -------------------------------------------------------------------------------------------
#define APU_RATE 32768
void apu_reset(void);
// Produces `frames` stereo sample pairs from the sound registers and FIFOs.
void apu_render(int16_t *out, int frames);

// ---- save.c ------------------------------------------------------------------------------------------
#define SAVE_SIZE 0x2000
extern uint8_t gSaveImage[SAVE_SIZE]; // the cartridge EEPROM, in the byte order emulators use for .sav files
extern bool gSaveDirty;

// ---- save_slots.c ------------------------------------------------------------------------------------
#define SAVE_SLOTS 6
struct SaveInfo {
    bool used;
    uint8_t name[17]; // in the game's characters, ended by 0xFE
    unsigned minutes; // play time
};
extern int gSaveSlot;
void save_open(int slot); // makes it the cartridge's save
void save_store(void);    // writes the open slot if it has changed
const struct SaveInfo *save_info(int slot);

// ---- frame.c -----------------------------------------------------------------------------------------
struct TouchState {
    bool down;
    int x, y; // bottom-screen pixels
};

struct PortInput {
    uint16_t keys; // held buttons as GBA KEYINPUT bits, active high
    struct TouchState touch;
};

// Runs the game; returns when the platform asks to quit.
void port_run(void);

// For tests: the game's mode, state and sub-state, and the native address behind a GBA RAM address.
void port_get_state(int state[3]);
void port_set_state(int mode, int state, int substate);
void *port_gba_pointer(uint32_t address);

// ---- provided by the platform --------------------------------------------------------------------------
// The buffers to draw the next pictures into: RGB565, 400x240 and 320x240, stored column by column from the left,
// each column from the bottom up (the 3DS's framebuffer order). Returns false when this frame is not to be drawn
// (fast forward, or the console is behind).
bool platform_screens(uint16_t **top, uint16_t **bottom);
// Runs job on another processor core if there is one, else at once; platform_wait returns when it has ended.
void platform_run(void (*job)(void));
void platform_wait(void);
// Shows the screens that changed, waits for the display, and returns the input for the next frame.
// Returns false to quit.
bool platform_frame(bool top_changed, bool bottom_changed, struct PortInput *input);
// Sample pairs wanted for this frame.
int platform_audio_frames(void);
void platform_audio_submit(const int16_t *samples, int frames);
// A slot without a file reads as 0xFF, like an unused cartridge.
void platform_save_read(int slot, uint8_t *data, int size);
void platform_save_write(int slot, const uint8_t *data, int size);
void platform_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

#ifdef __cplusplus
}
#endif

#endif
