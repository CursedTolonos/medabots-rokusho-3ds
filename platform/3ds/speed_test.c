// Speed test (make SPEED=1): runs a New 3DS like an old one, with the slow clock and without second-level cache and
// extra core, and writes how long the parts of a frame take to speed-test.txt in the game's folder.
#include <3ds.h>

#include <stdio.h>
#include <string.h>

#include "speed.h"
#include "speed_test.h"

#define SCENES 4
#define STEPS 600 // of a quarter millisecond
#define MS(ticks) ((double)(ticks) / CPU_TICKS_PER_MSEC)

struct Spread { // how long something took, and how often
    unsigned count, steps[STEPS];
    u64 sum, longest;
};

static struct {
    unsigned frames, times[SPEED_PARTS];
    u64 parts[SPEED_PARTS], rest, passed;
    struct Spread every, picture;
} sScenes[SCENES];
static u64 sParts[SPEED_PARTS]; // of the frame that is running
static u64 sFrameEnded, sWaited, sLoading;
static int sScene;
static u64 sFast[2], sSlow[2]; // the two pieces of work below at the full speed, and as the game runs
static unsigned sChecks, sNotSlow;

// ---- The console's speed ----------------------------------------------------------------------------------------

static __attribute__((noinline)) void calculate(void) {
    u32 i, x = 1;
    for (i = 0; i < 100000; i++) {
        x = x * 1664525 + 1013904223;
        __asm__ volatile("" : "+r"(x));
    }
}

static __attribute__((noinline)) void read_memory(void) { // more than the first-level cache holds, less than the second
    const volatile u32 *p = (const volatile u32 *)&sScenes;
    u32 i;
    for (i = 0; i < sizeof(sScenes) / 4; i += 8)
        (void)p[i];
    p = (const volatile u32 *)0x08000000; // the ROM image
    for (i = 0; i < 0x40000 / 4; i += 8)
        (void)p[i];
}

static void measure(u64 took[2]) {
    static void (*const work[2])(void) = {calculate, read_memory};
    int i, k;

    for (k = 0; k < 2; k++)
        for (took[k] = ~0ull, i = 0; i < 6; i++) {
            u64 since = svcGetSystemTick(), t;
            work[k]();
            t = svcGetSystemTick() - since;
            if (t < took[k])
                took[k] = t;
        }
}

void speed_slow_down(void) {
    osSetSpeedupEnable(true);
    svcSleepThread(20000000);
    measure(sFast);
    osSetSpeedupEnable(false);
    svcSleepThread(20000000);
    measure(sSlow);
}

void speed_stay_slow(void) {
    osSetSpeedupEnable(false);
    sFrameEnded = 0; // the pause does not count
}
void speed_loaded(uint64_t since) { sLoading = svcGetSystemTick() - since; }
double speed_times_slower(int kind) { return (double)sSlow[kind] / sFast[kind]; }

// ---- Frames --------------------------------------------------------------------------------------------------------

uint64_t speed_now(void) { return svcGetSystemTick(); }
void speed_scene(int layout) { sScene = layout; }

void speed_add(enum SpeedPart part, uint64_t since) { sParts[part] += svcGetSystemTick() - since; }

void speed_waited(uint64_t since) { sWaited += svcGetSystemTick() - since; }

static void note(struct Spread *s, u64 took) {
    unsigned step = took * 4 / (u64)CPU_TICKS_PER_MSEC;

    s->steps[step < STEPS ? step : STEPS - 1]++;
    s->count++;
    s->sum += took;
    if (took > s->longest)
        s->longest = took;
}

void speed_frame(uint64_t busy, bool drawn, bool count) {
    u64 now = svcGetSystemTick(), all = 0, picture = 0, every;
    int i;

    for (i = 0; i < SPEED_PARTS; i++) {
        all += sParts[i];
        if (i >= SPEED_PICTURE)
            picture += sParts[i];
    }
    busy -= sWaited < busy ? sWaited : busy;
    if (busy < all)
        busy = all;
    every = busy - picture;
    if (count && sFrameEnded) { // not the first one, or the first after a stop (the HOME Menu, the file below)
        sScenes[sScene].frames++;
        sScenes[sScene].passed += now - sFrameEnded;
        sScenes[sScene].rest += busy - all;
        for (i = 0; i < SPEED_PARTS; i++) {
            sScenes[sScene].parts[i] += sParts[i];
            sScenes[sScene].times[i] += sParts[i] != 0;
        }
        note(&sScenes[sScene].every, every);
        if (drawn)
            note(&sScenes[sScene].picture, picture);
    }
    memset(sParts, 0, sizeof(sParts));
    sWaited = 0;
    sFrameEnded = now;
}

// ---- The file ---------------------------------------------------------------------------------------------------------

static double most(const struct Spread *s) { // 95 of 100 took less
    unsigned n = 0;
    int i;
    for (i = 0; i < STEPS - 1 && (n += s->steps[i]) < s->count * 0.95; i++)
        ;
    return (i + 1) / 4.0;
}

static void write_spread(FILE *f, const char *what, const struct Spread *s) {
    fprintf(f, "  %s: %.1f ms, 95 of 100 below %.2f, longest %.1f\n", what, MS(s->sum) / s->count, most(s), MS(s->longest));
}

void speed_write(const char *path, const char *version, unsigned sound_gaps) {
    static const char *const scenes[SCENES] = {"scenes and title", "walking and home screen", "Robattles", "menus"}; // enum Layout
    static const char *const parts[SPEED_PARTS] = {
        "game", "music", "sound", "top drawn", "top enlarged", "menu enlarged", "bottom drawn", "bottom copied", "shown",
    };
    u64 now[2];
    FILE *f;
    int s, i;

    measure(now);
    sChecks++;
    sNotSlow += now[0] * 10 < sFast[0] * 22;
    f = fopen(path, "w");
    if (!f)
        return;
    fprintf(f, "speed test, version %s\n", version);
    fprintf(f, "slower than this console can be: calculating %.2f times, memory %.2f times\n", speed_times_slower(0),
            speed_times_slower(1));
    fprintf(f, "checked while playing: %u times, not slow %u times, now %.2f and %.2f\n", sChecks, sNotSlow,
            (double)now[0] / sFast[0], (double)now[1] / sFast[1]);
    fprintf(f, "loading the ROM: %.1f s\nsound gaps: %u\n", MS(sLoading) / 1000, sound_gaps);
    for (s = 0; s < SCENES; s++) {
        unsigned frames = sScenes[s].frames, pictures = sScenes[s].picture.count;
        double seconds = MS(sScenes[s].passed) / 1000;
        if (!frames)
            continue;
        fprintf(f, "\n%s: %u frames in %.1f s\n", scenes[s], frames, seconds);
        fprintf(f, "  speed %.0f of 100, %.1f pictures a second\n", frames / seconds / 59.83 * 100, pictures / seconds);
        write_spread(f, "every frame", &sScenes[s].every);
        for (i = 0; i < SPEED_PICTURE; i++)
            fprintf(f, "    %s %.2f\n", parts[i], MS(sScenes[s].parts[i]) / frames);
        fprintf(f, "    rest %.2f\n", MS(sScenes[s].rest) / frames);
        if (!pictures)
            continue;
        write_spread(f, "each picture", &sScenes[s].picture);
        for (i = SPEED_PICTURE; i < SPEED_PARTS; i++)
            if (sScenes[s].times[i])
                fprintf(f, "    %s %.2f, in %u of them\n", parts[i], MS(sScenes[s].parts[i]) / sScenes[s].times[i], sScenes[s].times[i]);
    }
    fclose(f);
    sFrameEnded = 0;
}
