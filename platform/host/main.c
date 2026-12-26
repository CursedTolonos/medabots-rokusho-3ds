// PC test build: runs the game without a window, plays a script of button presses, and writes pictures.
//
//   host ROM [-s SAVE] [-k SCRIPT] [-o DIR] [-n FRAMES] [-e EVERY] [-w WAV] [-g OTHER ROM]
//
// ROM is that of either game. With -g the player is asked which one to play.
// The SCRIPT is described in platform/test/script.c.
// -t 1 prints every change of the game state, -d N draws only every Nth frame.
// -c OWN,OTHER,PLAYER links two copies, see link.c.
// -r PIPE lets another program play, see remote.c. -l 1 checks that the bottom screen is up to date, see live.c.
#define _GNU_SOURCE
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

#include "gba_mem.h"
#include "port.h"
#include "../test/script.h"
#include "remote.h"
#include "link.h"
#include "../net/internet.h"
#include "live.h"

#include "../../port/src/link.h"
#include "../../port/src/ui/art.h"

static int sFrame, sLimit = 600, sEvery, sTrace, sLive, sDrawEvery = 1;
static const char *sOut = ".", *sSave;
static FILE *sWav;
static unsigned sWavBytes;

static void write_ppm(const char *name, const uint16_t *p, int w, int h) {
    char path[512];
    FILE *f;
    int i;
    snprintf(path, sizeof(path), "%s/%s.ppm", sOut, name);
    f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (i = 0; i < w * h; i++) {
        int c = p[i];
        unsigned char rgb[3] = {(c & 31) * 255 / 31, ((c >> 5) & 31) * 255 / 31, ((c >> 10) & 31) * 255 / 31};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

// Both screens as on the console: the last picture shown on each, the bottom one centred below the top one.
static uint16_t sTop[2][400 * 240], sBottom[2][320 * 240];
static int sTopShown, sBottomShown;

bool platform_screens(uint16_t **top, uint16_t **bottom) {
    *top = sTop[!sTopShown];
    *bottom = sBottom[!sBottomShown];
    if (sLive)
        return live_draws(sFrame);
    return remote_active() ? remote_draws() : sFrame % sDrawEvery == 0;
}

void platform_compose(const struct PortTop *top, const struct PortBottom *bottom) {} // there are buffers

void platform_run(void (*job)(void)) { job(); }
void platform_wait(void) {}

static void write_screens(const char *name) {
    static uint16_t both[400 * 480];
    int x, y;
    for (y = 0; y < 480; y++)
        for (x = 0; x < 400; x++) {
            unsigned c = 0x2104;
            if (y < 240)
                c = sTop[sTopShown][x * 240 + 239 - y];
            else if (x >= 40 && x < 360)
                c = sBottom[sBottomShown][(x - 40) * 240 + 479 - y];
            both[y * 400 + x] = c >> 11 | (c >> 6 & 31) << 5 | (c & 31) << 10;
        }
    write_ppm(name, both, 400, 480);
}

bool platform_frame(bool top_changed, bool bottom_changed, struct PortInput *input) {
    char name[64];

    sTopShown ^= top_changed;
    sBottomShown ^= bottom_changed;
    if (sLive)
        live_frame(sFrame, sBottom[sBottomShown]);
    if (sTrace) {
        static int last[3] = {-1, -1, -1};
        int now[3];
        port_get_state(now);
        if (memcmp(now, last, sizeof(now)))
            printf("frame %d: state %d.%d.%d\n", sFrame, now[0], now[1], now[2]);
        memcpy(last, now, sizeof(now));
    }
    if (sEvery && sFrame % sEvery == 0) {
        snprintf(name, sizeof(name), "f%06d", sFrame);
        write_screens(name);
    }
    if (remote_active())
        remote_frame(sFrame, input, write_screens);
    else
        script_frame(sFrame, input, write_screens);
    if (!link_pace(link_active()))
        return false;
    return (++sFrame < sLimit && !test_link_over()) || remote_active();
}

int platform_audio_frames(void) { return APU_RATE / 60; }

void platform_audio_submit(const int16_t *samples, int frames) {
    script_sound(samples, frames);
    if (sWav) {
        fwrite(samples, 4, frames, sWav);
        sWavBytes += frames * 4;
    }
}

static FILE *open_save(int slot, const char *mode) {
    char path[512];
    snprintf(path, sizeof(path), slot ? "%s.%d" : "%s", sSave ? sSave : "", slot + 1);
    return sSave ? fopen(path, mode) : NULL;
}

void platform_save_read(int slot, uint8_t *data, int size) {
    FILE *f = open_save(slot, "rb");
    memset(data, 0xFF, size);
    if (f) {
        if (fread(data, 1, size, f) == 0)
            platform_log("empty save %d", slot + 1);
        fclose(f);
    }
}

void platform_save_write(int slot, const uint8_t *data, int size) {
    FILE *f = open_save(slot, "wb");
    if (f) {
        fwrite(data, 1, size, f);
        fclose(f);
        printf("frame %d: save %d written\n", sFrame, slot + 1);
    }
}

void test_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

void platform_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    putchar('\n');
}

// The GBA's division routines return 0 when dividing by zero, and the game relies on it. An x86 div / idiv
// faults instead: give it that result and step over the instruction.
static int skip_division(ucontext_t *c) {
    const unsigned char *ip = (const unsigned char *)c->uc_mcontext.gregs[REG_EIP], *p = ip;
    int mod, rm;
    if (*p == 0x66)
        p++;
    if ((*p != 0xF7 && *p != 0xF6) || (p[1] >> 3 & 7) < 6)
        return 0;
    p++;
    mod = *p >> 6;
    rm = *p++ & 7;
    if (mod != 3) {
        if (rm == 4 && (*p++ & 7) == 5 && mod == 0)
            p += 4;
        else if (rm == 5 && mod == 0)
            p += 4;
        p += mod == 1 ? 1 : mod == 2 ? 4 : 0;
    }
    c->uc_mcontext.gregs[REG_EAX] = 0;
    c->uc_mcontext.gregs[REG_EDX] = 0;
    c->uc_mcontext.gregs[REG_EIP] = (int)p;
    return 1;
}

// Writes the bottom screen's art as pictures (-a 1), transparent parts in pink.
static void dump_art(void) {
    int id, i;
    art_load();
    for (id = 0; id < ART_SHEETS; id++) {
        struct Sheet *s = &gArt[id];
        char name[32];
        for (i = 0; i < s->w * s->h; i++)
            if (s->px[i] & ART_CLEAR)
                s->px[i] = 0x7C1F;
        snprintf(name, sizeof(name), "art%02d", id);
        write_ppm(name, s->px, s->w, s->h);
    }
}

static void on_fault(int sig, siginfo_t *info, void *context) {
    ucontext_t *c = context;
    unsigned *bp = (unsigned *)c->uc_mcontext.gregs[REG_EBP];
    int i;
    if (sig == SIGFPE && skip_division(c))
        return;
    fprintf(stderr, "signal %d at frame %d: eip %08x address %p\n", sig, sFrame,
            (unsigned)c->uc_mcontext.gregs[REG_EIP], info->si_addr);
    for (i = 0; i < 12 && (unsigned)bp > 0x1000; i++) {
        fprintf(stderr, "  called from %08x\n", bp[1]);
        if (bp[0] <= (unsigned)bp)
            break;
        bp = (unsigned *)bp[0];
    }
    _exit(3);
}

static bool load_rom(const char *path) {
    FILE *f = fopen(path, "rb");
    size_t n;

    if (!f) {
        perror(path);
        return false;
    }
    n = fread((void *)GBA_ROM_BASE, 1, GBA_ROM_SIZE, f);
    fclose(f);
    if (rom_prepare(n) != ROM_OK) {
        fprintf(stderr, "not a supported ROM\n");
        return false;
    }
    return true;
}

int main(int argc, char **argv, char **envp) {
    static char stack[65536];
    struct sigaction sa;
    stack_t ss = {.ss_sp = stack, .ss_size = sizeof(stack)};
    const char *wav = NULL, *other = NULL;
    bool art = false;
    int i;

    (void)envp;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2)
        return 2;
    for (i = 2; i + 1 < argc; i += 2) {
        switch (argv[i][1]) {
        case 's':
            sSave = argv[i + 1];
            break;
        case 'k':
            if (!script_load(argv[i + 1])) {
                perror(argv[i + 1]);
                return 1;
            }
            break;
        case 'o':
            sOut = argv[i + 1];
            break;
        case 'n':
            sLimit = atoi(argv[i + 1]);
            break;
        case 'e':
            sEvery = atoi(argv[i + 1]);
            break;
        case 'd':
            sDrawEvery = atoi(argv[i + 1]);
            break;
        case 'a':
            art = true;
            break;
        case 't':
            sTrace = atoi(argv[i + 1]);
            break;
        case 'l':
            sLive = atoi(argv[i + 1]);
            break;
        case 'r':
            if (!remote_open(argv[i + 1])) {
                perror(argv[i + 1]);
                return 1;
            }
            break;
        case 'c':
            link_option(argv[i + 1]);
            break;
        case 'w':
            wav = argv[i + 1];
            break;
        case 'g':
            other = argv[i + 1];
            break;
        }
    }
    sigaltstack(&ss, NULL);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);

    // Pages that fault after each GBA memory region show writes that run out of it.
    mprotect(gbaEwram + 0x40000, PORT_GUARD_SIZE, PROT_NONE);
    mprotect(gbaIwram + 0x8000, PORT_GUARD_SIZE, PROT_NONE);
    mprotect(gbaIo + 0x1000, PORT_GUARD_SIZE, PROT_NONE);
    mprotect(gbaPltt + 0x1000, PORT_GUARD_SIZE, PROT_NONE);
    mprotect(gbaVram + 0x18000, PORT_GUARD_SIZE, PROT_NONE);
    mprotect(gbaOam + 0x1000, PORT_GUARD_SIZE, PROT_NONE);

    if (mmap((void *)GBA_ROM_BASE, GBA_ROM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1,
             0) == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    if (!load_rom(argv[1]))
        return 1;
    if (art) {
        dump_art();
        return 0;
    }
    if (other) {
        enum GameVersion loaded = gGameVersion, chosen = choose_game(loaded);
        printf("frame %d: game %d of %d\n", sFrame, chosen, loaded);
        if (chosen == GAME_VERSIONS || (chosen != loaded && !load_rom(other)))
            return 1;
    }
    save_open(0);
    if (wav && (sWav = fopen(wav, "wb")))
        fseek(sWav, 44, SEEK_SET);
    port_run();
    internet_exit();
    if (sWav) {
        unsigned h[11] = {0x46464952, 36 + sWavBytes, 0x45564157, 0x20746D66, 16, 0x00020001, APU_RATE, APU_RATE * 4,
                          0x00100004, 0x61746164, sWavBytes};
        fseek(sWav, 0, SEEK_SET);
        fwrite(h, 4, 11, sWav);
        fclose(sWav);
    }
    if (sLive)
        live_report();
    if (gLinkCounts.sent)
        printf("link: %u sent, %u lost, %u refused, %u waits\n", gLinkCounts.sent, gLinkCounts.lost, gLinkCounts.refused,
               gLinkCounts.waits);
    if (gLinkCounts.frames)
        printf("link: %u frames at %.1f a second\n", gLinkCounts.frames,
               gLinkCounts.frames * 1e6 / (gLinkCounts.ended - gLinkCounts.began));
    printf("ran %d frames, sound %08x\n", sFrame, script_sound(NULL, 0));
    return 0;
}
