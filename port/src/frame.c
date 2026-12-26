// The frame loop: the game's main loop waits for VBlank here, and the port shows the picture, reads the
// input, runs the game's interrupt handlers and produces the frame's sound.
#include <setjmp.h>
#include <string.h>

#include "global.h"

#include "apu.h"
#include "link.h"
#include "port.h"
#include "ppu.h"
#include "speed.h"
#include "ui/screen.h"
#include "ui/touch.h"

#define AUDIO_MAX 1024

void AgbMain(void);
void dma1_irq_sound(void);
void dma2_irq_sound(void);

void (*gPpuHblank)(void) = hblank_irq;
void (*const gApuFifoIrq[2])(void) = {dma1_irq_sound, dma2_irq_sound};

static struct PortInput sInput;
static jmp_buf sQuit;
static int sSaveDelay;

void port_quit(void) {
    save_store();
    longjmp(sQuit, 1);
}

void VBlankIntrWait(void) {
    static int16_t samples[AUDIO_MAX * 2];
    uint16_t *top, *bottom;
    bool top_changed = false, bottom_changed = false;
    int frames;
#ifdef SPEED_TEST
    static uint64_t left;

    speed_add(SPEED_GAME, left ? left : speed_now());
    speed_scene(screen_layout());
#endif

    if (platform_screens(&top, &bottom))
        screen_draw(top, bottom, &top_changed, &bottom_changed);
    else
        screen_skip();
    if (!platform_frame(top_changed, bottom_changed, &sInput))
        port_quit();
    REG_KEYINPUT = ~touch_update(&sInput.touch, sInput.keys) & KEYS_MASK;

    if (REG_IME && (REG_IE & 1))
        TIMED(SPEED_MUSIC, vblank_irq());

    frames = platform_audio_frames();
    if (frames > AUDIO_MAX)
        frames = AUDIO_MAX;
    TIMED(SPEED_SOUND, apu_render(samples, frames));
    platform_audio_submit(samples, frames);

    // The game writes its save a unit at a time; store the file once it has settled.
    if (gSaveDirty && ++sSaveDelay == 10) {
        sSaveDelay = 0;
        save_store();
    }
#ifdef SPEED_TEST
    left = speed_now();
#endif
}

void port_run(void) {
    apu_reset();
    REG_KEYINPUT = KEYS_MASK;
    if (!setjmp(sQuit))
        AgbMain();
    link_close();
}

void port_get_state(int state[3]) {
    state[0] = gGameMode;
    state[1] = gGameState;
    state[2] = gGameSubState;
}

void port_set_state(int mode, int state, int substate) {
    gGameMode = mode;
    gGameState = state;
    gGameSubState = substate;
}

void *port_gba_pointer(uint32_t address) {
    switch (address >> 24) {
    case 2:
        return (u8 *)EWRAM + (address & 0x3FFFF);
    case 3:
        return (u8 *)IWRAM + (address & 0x7FFF);
    case 5:
        return (u8 *)PLTT + (address & 0x3FF);
    case 6:
        return (u8 *)VRAM + (address & 0x1FFFF);
    default:
        return (void *)address;
    }
}
