// The port's own interfaces: core (picture, sound, frame loop) and what a platform has to provide.
#ifndef GUARD_PORT_H
#define GUARD_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "version.h"

#define PORT_VERSION "1.5"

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
#define ROM_START 0xC0
enum GameVersion rom_version(const uint8_t *start); // the game a file is, from its first ROM_START bytes

// ---- ui/choose.c -------------------------------------------------------------------------------------
// Asks a player who has both games which one to play. One of them has to be prepared: each has the pictures of both.
// Returns GAME_VERSIONS if the platform asks to quit.
enum GameVersion choose_game(enum GameVersion first);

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
void port_quit(void) __attribute__((noreturn)); // from inside port_run

// For tests: the game's mode, state and sub-state, and the native address behind a GBA RAM address.
void port_get_state(int state[3]);
void port_set_state(int mode, int state, int substate);
void *port_gba_pointer(uint32_t address);

// ---- provided by the platform --------------------------------------------------------------------------
// The buffers to draw the next pictures into: RGB565, 400x240 and 320x240, stored column by column from the left,
// each column from the bottom up (the 3DS's framebuffer order). NULL if a graphics chip does that (platform_compose).
// Returns false when this frame is not to be drawn (fast forward, or the console is behind).
bool platform_screens(uint16_t **top, uint16_t **bottom);

// What a graphics chip puts together. Pictures are BGR555.
#define PORT_BOTTOM_W 320
#define PORT_BOTTOM_H 240
#define PORT_AREAS 4
#define PORT_SHADES 64
struct PortArea {
    short x, y, w, h;
};
struct PortShade {
    struct PortArea area;
    uint16_t color;
    uint8_t alpha; // of 16
};
struct PortTop { // 1 1/2 times the size, in the middle; bit 15 has no meaning
    const uint16_t *picture;
    int stride, width; // width: even; the height is GBA_HEIGHT
    int from, to;      // the lines [from, to) of this picture are not the same as last time
};
struct PortBottom {
    // Behind the layer: the game's picture, 320x213 from the upper left corner, or a pattern that repeats itself.
    const uint16_t *picture; // or NULL
    int stride, from, to;    // as in struct PortTop
    const uint16_t *pattern;
    int pattern_w, pattern_h, pattern_x, pattern_y; // x, y: its dot in the upper left corner
    struct PortShade shades[PORT_SHADES];           // one after the other, only on what is behind the layer
    int shade_count;
    const uint16_t *layer; // PORT_BOTTOM_W x PORT_BOTTOM_H; dots with bit 15 are clear
    struct PortArea changed[PORT_AREAS]; // since the last time
    int change_count;
};
// NULL for a screen that stays as it is. Only used if platform_screens gives no buffers.
void platform_compose(const struct PortTop *top, const struct PortBottom *bottom);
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
// Link play: a connection to one other console with the same port. Datagrams may get lost, doubled or reordered.
enum LinkWay { LINK_NEARBY, LINK_INTERNET }; // the console's local wireless; or codes, see below
enum PlatformLink {
    PLATFORM_LINK_SEARCHING,
    PLATFORM_LINK_CONNECTED,
    PLATFORM_LINK_LOST,       // it was connected
    PLATFORM_LINK_UNAVAILABLE // the console's wireless is off, or there is none
};
void platform_link_start(enum LinkWay way); // looks for the other console in the background
void platform_link_stop(void);
enum PlatformLink platform_link_state(int *player); // player: 0 or 1, once connected
void platform_link_send(const void *data, int size);
int platform_link_receive(void *data, int size); // the size of the next datagram, 0 if there is none
// The other console is late: rests for a moment. Returns false to quit.
bool platform_link_wait(void);
uint32_t platform_milliseconds(void); // since any moment
// Play over the internet (platform/net/internet.c). Each console has a code that says how to reach it.
#define PLATFORM_CODE 12
#define PLATFORM_CODE_LETTERS "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"
enum PlatformInternet {
    PLATFORM_INTERNET_ASKING, // for the own address
    PLATFORM_INTERNET_READY,  // the code is there
    PLATFORM_INTERNET_SILENT, // no answer so far, still asking
    PLATFORM_INTERNET_NONE    // the console is not online
};
enum PlatformFriend { PLATFORM_FRIEND_FINE, PLATFORM_FRIEND_WRONG, PLATFORM_FRIEND_OWN };
void platform_internet_open(void);  // gets the own code in the background and keeps it valid
void platform_internet_rest(void);  // no code is needed for now; the next one is the same if possible
void platform_internet_close(void); // and forgets it
enum PlatformInternet platform_internet_state(void); // to be called every frame while a code is needed
const char *platform_internet_code(void);            // "" if there is none yet
bool platform_internet_hard(void); // the router gives each connection another port, so the other side can't find it
enum PlatformFriend platform_internet_friend(const char *code); // the console that platform_link_start looks for
void platform_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

#ifdef __cplusplus
}
#endif

#endif
