// The Nintendo 3DS side: memory, screens, buttons and stylus, sound, files.
#include <3ds.h>

#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "folder.h"
#include "gba_mem.h"
#include "gpu.h"
#include "link.h"
#include "port.h"
#include "speed.h"
#include "speed_test.h"

#define OLD_FOLDER "sdmc:/3ds/medabots-rokusho" // up to version 1.2, which only had that game
#define FAST_FORWARD 4 // times the normal speed

#ifdef TEST_BUILD // plays a script, at full speed unless there is a file test/paced.txt (test_run.c)
#define TESTING 1
bool test_paced(void);
#define UNPACED (!test_paced())
void test_draw_begins(void);
bool test_frame_ends(uint16_t *const shown[2], struct PortInput *input);
void test_sound(const int16_t *samples, int frames);
bool test_save_thread(void);
void test_card(void);
#else
#define TESTING 0
#define UNPACED 0
#define test_draw_begins()
#define test_frame_ends(shown, input) true
#define test_sound(samples, frames)
#define test_save_thread() true
#define test_card()
#endif

void screen_refresh(void); // port/src/ui/screen.h

// ---- Memory ---------------------------------------------------------------------------------------------------
// The ROM's data is full of absolute addresses, so the image has to be at 0x08000000 as on the GBA. That is
// where a 3DS program's heap begins: the image takes its first 8 MiB, malloc gets the rest.

#define HEAP_SIZE (GBA_ROM_SIZE + 0x1000000u)
#define LINEAR_SIZE 0x600000u // picture and sound buffers

u32 __stacksize__ = 0x40000;
extern u32 __ctru_heap, __ctru_heap_size, __ctru_linear_heap, __ctru_linear_heap_size;
extern char *fake_heap_start, *fake_heap_end;

void __system_allocateHeaps(void) { // instead of libctru's
    __ctru_heap_size = HEAP_SIZE;
    __ctru_linear_heap_size = LINEAR_SIZE;
    if (R_FAILED(svcControlMemory(&__ctru_heap, GBA_ROM_BASE, 0, HEAP_SIZE, MEMOP_ALLOC, MEMPERM_READWRITE)))
        svcBreak(USERBREAK_PANIC);
    if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, LINEAR_SIZE, MEMOP_ALLOC_LINEAR, MEMPERM_READWRITE)))
        svcBreak(USERBREAK_PANIC);
    mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);
    fake_heap_start = (char *)__ctru_heap + GBA_ROM_SIZE;
    fake_heap_end = (char *)__ctru_heap + HEAP_SIZE;
}

static bool helper_runs(void);

// ---- Screens ----------------------------------------------------------------------------------------------------
// One game frame per refresh of the display. When the console is late, up to three pictures in a row are left
// out so that the game and its music keep their speed.

static volatile u32 sRefreshes; // counted by the display's interrupt
static u32 sDue;                // the refresh at which the next game frame starts
static u32 sSwapped;            // the refresh during which buffers were last exchanged
static int sLeftOut;
static bool sFast, sFastLocked, sDrawn;
static unsigned sWritten;       // frames since the speed test's file was written
static uint16_t *sShown[2]; // the buffers last sent to the display
#define MOMENTS 8
struct Moment { // a frame and the game's state before and after it
    unsigned frame;
    u64 work;
    int from[3], to[3];
};
static struct Stats { // for speed.txt, without fast forward
    // frames and busy: at the slow clock, at the fast one; late_waiting: late without much work
    unsigned frames[2], left_out, late, late_waiting, sound_gaps;
    u64 began, waited, busy[2], longest;
    struct Moment slow[MOMENTS], gaps[MOMENTS]; // the longest frames, the longest one first; the first gaps
} sStats;
static struct Moment sMoment; // the last frame

static void waited(u64 since) { // for the display or the graphics chip: not work
    sStats.waited += svcGetSystemTick() - since;
    speed_waited(since);
}

// ---- The clock ----------------------------------------------------------------------------------------------------
// A New 3DS can run three times as fast as an old one, but it gets warm and empties its battery. Most of the game does
// not need that. So the clock is slow, with the second-level cache on, unless there is a lot to do.

#define CLOCK_SLOW 2 // for PTMSYSM_ConfigureNew3DSCPU: the second-level cache
#define CLOCK_FAST 3 // that, and 804 instead of 268 MHz
#define MS(n) ((u64)((n) * CPU_TICKS_PER_MSEC))
#define SPIKE 90    // frames that the clock stays fast after a single long one
#define STRAIN 600  // and after several
#define PLENTY MS(4.0)     // of work at the fast clock: surely fits into a frame at the slow one
#define TIGHT MS(13.5)     // at the slow clock

static bool sClocks;          // there are two
static volatile bool sQuick;  // the clock is fast
static volatile bool sBusy;   // the frame's work is not done yet
static volatile int sHold;    // light frames until the clock may be slow
static int sStrain;

static void set_clock(bool fast) {
    if (sClocks && sQuick != fast && R_SUCCEEDED(PTMSYSM_ConfigureNew3DSCPU(fast ? CLOCK_FAST : CLOCK_SLOW)))
        sQuick = fast;
}

static void hurry(int frames) {
    if (sHold < frames)
        sHold = frames;
    set_clock(true);
}

// Loading is over; libctru has set the clock to the fast one.
static void clock_start(void) {
    bool new3ds = false;

    sQuick = true;
    APT_CheckNew3DS(&new3ds);
    sClocks = new3ds && !SPEED_TESTING && R_SUCCEEDED(ptmSysmInit());
    sHold = SPIKE;
}

static void clock_stop(void) {
    if (!sClocks)
        return;
    set_clock(true);
    sClocks = false;
    ptmSysmExit();
}

static void clock_frame(u64 work) {
    if (!sClocks)
        return;
    if (sFast || link_wanted()) { // the other console waits for this one
        hurry(SPIKE);
        return;
    }
    if (sQuick) {
        sStrain = 0;
        if (work < PLENTY && --sHold <= 0)
            set_clock(false);
        return;
    }
    if (work > TIGHT)
        sStrain += 20;
    else if (sStrain)
        sStrain--;
    if (sStrain >= 60)
        hurry(STRAIN);
}

static void on_refresh(void *arg) {
    (void)arg;
    sRefreshes++;
    // This frame should be done by now. What is left of it, a new area for example, goes faster.
    if (sBusy && !sQuick && (s32)(sRefreshes - sDue) > 0)
        hurry(SPIKE);
}

// ---- Pictures -----------------------------------------------------------------------------------------------------

static uint16_t *back_buffer(gfxScreen_t screen) { return (uint16_t *)gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL); }

bool platform_screens(uint16_t **top, uint16_t **bottom) {
    if (UNPACED)
        sDrawn = true;
    else if (sFast)
        sDrawn = sLeftOut >= FAST_FORWARD - 1;
    else
        sDrawn = (s32)(sRefreshes - sDue) <= 0 || sLeftOut >= 3;
    if (!sDrawn) {
        sLeftOut++;
        sStats.left_out += !sFast;
        return false;
    }
    sLeftOut = 0;
    *top = *bottom = NULL;
    test_draw_begins();
    if (gpu_runs())
        return true;
    while (!UNPACED && sRefreshes == sSwapped) { // the old buffers are still being shown
        u64 since = svcGetSystemTick();
        gspWaitForVBlank();
        waited(since);
    }
    *top = back_buffer(GFX_TOP);
    *bottom = back_buffer(GFX_BOTTOM);
    return true;
}

static bool still_shown(bool top, bool bottom) {
    return (top && gspIsPresentPending(GSP_SCREEN_TOP)) || (bottom && gspIsPresentPending(GSP_SCREEN_BOTTOM));
}

void platform_compose(const struct PortTop *top, const struct PortBottom *bottom) {
    u64 since = svcGetSystemTick();
    int i;

    if (!top && !bottom)
        return;
    sBusy = false; // a faster clock would not end these waits any sooner
    gpu_wait();
    // The buffers that are to be filled may still be shown. Each screen changes to its new picture at its own refresh, and the
    // bottom one's comes later than the top one's. Waiting for the top one's again would take a whole frame too long.
    for (i = 0; i < 200 && !UNPACED && still_shown(top, bottom); i++)
        svcSleepThread(250000);
    waited(since);
    sBusy = true;
    if (top)
        sShown[GFX_TOP] = back_buffer(GFX_TOP);
    if (bottom)
        sShown[GFX_BOTTOM] = back_buffer(GFX_BOTTOM);
    TIMED(SPEED_SHOW, gpu_draw(top, bottom));
}

static void show(gfxScreen_t screen, u32 size) {
    sShown[screen] = back_buffer(screen);
    GSPGPU_FlushDataCache(sShown[screen], size);
    gfxScreenSwapBuffers(screen, false);
    sSwapped = sRefreshes;
}

static void note_moment(u64 work) {
    int i;

    memcpy(sMoment.from, sMoment.to, sizeof(sMoment.from));
    port_get_state(sMoment.to);
    sMoment.frame = sStats.frames[0] + sStats.frames[1];
    sMoment.work = work;
    if (work <= sStats.slow[MOMENTS - 1].work)
        return;
    for (i = MOMENTS - 1; i > 0 && sStats.slow[i - 1].work < work; i--)
        sStats.slow[i] = sStats.slow[i - 1];
    sStats.slow[i] = sMoment;
}

static void wait_for_turn(void) {
    u64 busy = svcGetSystemTick() - sStats.began;

    sBusy = false;
    speed_frame(busy, sDrawn, !sFast && sStats.began);
    busy -= sStats.waited < busy ? sStats.waited : busy;
    if (sFast && !sDrawn)
        return;
    sDue++;
    if (!sFast && sStats.began) {
        sStats.frames[sQuick]++;
        sStats.busy[sQuick] += busy;
        if (busy > sStats.longest)
            sStats.longest = busy;
        note_moment(busy);
        if ((s32)(sRefreshes - sDue) > 0) {
            sStats.late++;
            sStats.late_waiting += busy < TIGHT;
        }
    }
    if (sStats.began)
        clock_frame(busy);
    if (SPEED_TESTING && ++sWritten >= 30 * 60) { // half a minute; it may be switched off at any time
        sWritten = 0;
        speed_write(FOLDER "/speed-test.txt", PORT_VERSION, sStats.sound_gaps);
        sDue = sRefreshes;
    }
    if ((s32)(sRefreshes - sDue) > 6) // after a pause or a long load: start afresh
        sDue = sRefreshes;
    while ((s32)(sRefreshes - sDue) < 0)
        gspWaitForVBlank();
}

static void write_moment(FILE *f, const struct Moment *m) {
    fprintf(f, "  %.1f ms, state %d.%d.%d to %d.%d.%d, frame %u\n", m->work / CPU_TICKS_PER_MSEC, m->from[0], m->from[1], m->from[2],
            m->to[0], m->to[1], m->to[2], m->frame);
}

static void write_stats(const struct Stats *stats) {
    static const char *const clocks[2] = {"slow clock", "fast clock"};
    unsigned frames = stats->frames[0] + stats->frames[1], gap;
    FILE *f = SPEED_TESTING ? NULL : frames ? fopen(FOLDER "/speed.txt", "w") : NULL;
    int i;

    if (!f)
        return;
    fprintf(f, "version: " PORT_VERSION "\nframes: %u\npictures left out: %u\nlate frames: %u, %u of them with little work\nsound gaps: %u\n",
            frames, stats->left_out, stats->late, stats->late_waiting, stats->sound_gaps);
    for (i = 0; i < 2; i++)
        if (sClocks && stats->frames[i])
            fprintf(f, "%s: %.1f of 100 frames, work %.1f ms of 16.7\n", clocks[i], stats->frames[i] * 100.0 / frames,
                    stats->busy[i] / stats->frames[i] / CPU_TICKS_PER_MSEC);
    fprintf(f, "work per frame: %.1f ms of 16.7, longest %.1f ms\nsecond core: %s\n",
            (stats->busy[0] + stats->busy[1]) / frames / CPU_TICKS_PER_MSEC, stats->longest / CPU_TICKS_PER_MSEC, helper_runs() ? "yes" : "no");
    fprintf(f, "longest frames:\n");
    for (i = 0; i < MOMENTS && stats->slow[i].work; i++)
        write_moment(f, &stats->slow[i]);
    if (stats->sound_gaps)
        fprintf(f, "sound gaps after:\n");
    for (gap = 0; gap < MOMENTS && gap < stats->sound_gaps; gap++)
        write_moment(f, &stats->gaps[gap]);
    fclose(f);
}

// ---- The second processor core -----------------------------------------------------------------------------------
// A New 3DS lets programs use one more core; it draws the bottom screen while this one draws the top.

static Thread sHelper;
static LightEvent sWork, sDone;
static void (*volatile sJob)(void);

static void helper_main(void *arg) {
    (void)arg;
    for (;;) {
        LightEvent_Wait(&sWork);
        if (!sJob)
            return;
        sJob();
        LightEvent_Signal(&sDone);
    }
}

static void helper_start(void) {
    bool new3ds = false;
    s32 priority = 0x30;

    APT_CheckNew3DS(&new3ds);
    if (!new3ds || SPEED_TESTING)
        return;
    LightEvent_Init(&sWork, RESET_ONESHOT);
    LightEvent_Init(&sDone, RESET_ONESHOT);
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    sHelper = threadCreate(helper_main, NULL, 0x8000, priority, 2, false);
}

static void helper_stop(void) {
    if (!sHelper)
        return;
    sJob = NULL;
    LightEvent_Signal(&sWork);
    threadJoin(sHelper, U64_MAX);
    threadFree(sHelper);
}

static bool helper_runs(void) { return sHelper != NULL; }

void platform_run(void (*job)(void)) {
    if (!sHelper) {
        job();
        return;
    }
    sJob = job;
    LightEvent_Signal(&sWork);
}

void platform_wait(void) {
    if (sHelper)
        LightEvent_Wait(&sDone);
}

// ---- Sound --------------------------------------------------------------------------------------------------------

#define BUFFERS 8
#define BUFFER_FRAMES 1024
#define WANTED_QUEUE 1900 // sample pairs waiting to be played: about 3 1/2 game frames

static ndspWaveBuf sWave[BUFFERS];
static int16_t *sSamples;
static int sNextBuffer;

static bool sound_start(void) {
    float mix[12] = {1.0f, 1.0f};
    int i;

    if (R_FAILED(ndspInit()))
        return false;
    sSamples = linearAlloc(BUFFERS * BUFFER_FRAMES * 4);
    if (!sSamples) {
        ndspExit();
        return false;
    }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, APU_RATE);
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetMix(0, mix);
    for (i = 0; i < BUFFERS; i++)
        sWave[i].data_pcm16 = sSamples + i * BUFFER_FRAMES * 2;
    return true;
}

static void sound_stop(void) {
    if (!sSamples)
        return;
    ndspChnWaveBufClear(0);
    ndspExit();
    linearFree(sSamples);
    sSamples = NULL;
}

static int queued_frames(void) {
    int i, n = 0;
    for (i = 0; i < BUFFERS; i++)
        if (sWave[i].status == NDSP_WBUF_QUEUED || sWave[i].status == NDSP_WBUF_PLAYING)
            n += sWave[i].nsamples;
    return n;
}

static void queue_samples(const int16_t *samples, int frames) {
    ndspWaveBuf *w = &sWave[sNextBuffer];

    if (frames <= 0 || w->status == NDSP_WBUF_QUEUED || w->status == NDSP_WBUF_PLAYING)
        return;
    if (samples)
        memcpy(w->data_pcm16, samples, frames * 4);
    else
        memset(w->data_pcm16, 0, frames * 4);
    DSP_FlushDataCache(w->data_pcm16, frames * 4);
    w->nsamples = frames;
    ndspChnWaveBufAdd(0, w);
    sNextBuffer = (sNextBuffer + 1) % BUFFERS;
}

int platform_audio_frames(void) {
    int queued;
    if (!sSamples || sFast || UNPACED)
        return APU_RATE / 60;
    // The display and the sound chip run on different clocks: a few samples more or less keep the queue even.
    queued = queued_frames();
    return APU_RATE / 60 + (queued < WANTED_QUEUE - 300 ? 8 : queued > WANTED_QUEUE + 300 ? -6 : 2);
}

void platform_audio_submit(const int16_t *samples, int frames) {
    static bool playing; // at the normal speed

    test_sound(samples, frames);
    if (!sSamples)
        return;
    if (sFast) { // the sound goes faster too: one output sample from every four
        static int16_t fast[BUFFER_FRAMES * 2];
        static int count;
        int i, k;
        playing = false;
        for (i = 0; i + FAST_FORWARD <= frames && count < BUFFER_FRAMES; i += FAST_FORWARD, count++) {
            int l = 0, r = 0;
            for (k = 0; k < FAST_FORWARD; k++) {
                l += samples[(i + k) * 2];
                r += samples[(i + k) * 2 + 1];
            }
            fast[count * 2] = l / FAST_FORWARD;
            fast[count * 2 + 1] = r / FAST_FORWARD;
        }
        if (count >= 512) {
            queue_samples(fast, count);
            count = 0;
        }
        return;
    }
    if (queued_frames() == 0) { // starting, or the queue ran dry
        queue_samples(NULL, BUFFER_FRAMES);
        if (playing) {
            if (sStats.sound_gaps < MOMENTS)
                sStats.gaps[sStats.sound_gaps] = sMoment;
            sStats.sound_gaps++;
        }
    }
    playing = sStats.frames[0] + sStats.frames[1] > 60; // the first second has no sound yet
    queue_samples(samples, frames);
}

// ---- Input and the frame ---------------------------------------------------------------------------------------------

void files_free(void);
static void look_at_save(void);

static aptHookCookie sAptHook;
static bool sBack;

static void on_apt(APT_HookType type, void *arg) {
    (void)arg;
    if (type == APTHOOK_ONSUSPEND || type == APTHOOK_ONSLEEP || type == APTHOOK_ONEXIT)
        files_free(); // the console may be switched off now
    if (type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP) {
        screen_refresh();
        speed_stay_slow();
        sBack = true;
    }
}

static void count_refreshes(void) { gspSetEventCallback(GSPGPU_EVENT_VBlank0, on_refresh, NULL, false); }

static bool main_loop(void) { // the HOME Menu and sleep happen in here
    bool goes_on = aptMainLoop();
    if (sBack) { // citro3d took the display's interrupt for itself, and it does so after on_apt; libctru set the clock
        count_refreshes();
        sQuick = false;
        hurry(SPIKE);
    }
    sBack = false;
    return goes_on;
}

static void read_input(struct PortInput *input) {
    static const struct {
        u32 key;
        u16 gba;
    } keys[] = {{KEY_A, 1}, {KEY_B, 2}, {KEY_SELECT, 4}, {KEY_START, 8}, {KEY_RIGHT, 0x10}, {KEY_LEFT, 0x20},
                {KEY_UP, 0x40}, {KEY_DOWN, 0x80}, {KEY_R, 0x100}, {KEY_L, 0x200}}; // the directions include the Circle Pad
    touchPosition touch;
    u32 held;
    unsigned i;

    hidScanInput();
    held = hidKeysHeld();
    input->keys = 0;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (held & keys[i].key)
            input->keys |= keys[i].gba;
    // The Circle Pad can point at both ends of an axis together with the +Control Pad.
    if ((input->keys & 0x30) == 0x30)
        input->keys &= ~0x30;
    if ((input->keys & 0xC0) == 0xC0)
        input->keys &= ~0xC0;
    input->touch.down = held & KEY_TOUCH;
    if (input->touch.down) {
        hidTouchRead(&touch);
        input->touch.x = touch.px;
        input->touch.y = touch.py;
    }
    if (hidKeysDown() & KEY_ZL)
        sFastLocked = !sFastLocked;
    if (link_wanted()) // two games that run in step cannot go faster
        sFastLocked = false;
    sFast = !link_wanted() && (sFastLocked || (held & KEY_ZR));
}

bool platform_frame(bool top_changed, bool bottom_changed, struct PortInput *input) {
    if (top_changed && !gpu_runs())
        TIMED(SPEED_SHOW, show(GFX_TOP, 400 * 240 * 2));
    if (bottom_changed && !gpu_runs())
        TIMED(SPEED_SHOW, show(GFX_BOTTOM, 320 * 240 * 2));
    if (!UNPACED)
        wait_for_turn();
    look_at_save();
    if (!main_loop())
        return false;
    sStats.began = svcGetSystemTick();
    sStats.waited = 0;
    sBusy = true;
    if (TESTING)
        return test_frame_ends(sShown, input);
    read_input(input);
    return true;
}

// Within a frame: the other console's packet is late.
bool platform_link_wait(void) {
    static u32 looked;
    u32 now = platform_milliseconds();

    svcSleepThread(500000);
    if (now - looked >= 16) {
        looked = now;
        if (!main_loop())
            return false;
    }
    if (!UNPACED && (s32)(sRefreshes - sDue) > 0) // this is not lost time that has to be caught up with
        sDue = sRefreshes;
    return true;
}

// ---- Files --------------------------------------------------------------------------------------------------------------
// To write a save takes the SD card longer than the sound that is queued lasts. A thread does it, so the game and its music go
// on. Only one thread at a time may use files, because libctru has one buffer for their paths: what needs a file while a save
// is being written waits for it in files_free.

static struct { // the save that is being written
    int slot;
    uint8_t data[SAVE_SIZE];
    struct Stats stats;
    volatile bool failed;
} sSave;
static Thread sWriter;
static LightEvent sWriteSave, sSaveWritten;
static volatile bool sWriterEnds;

void files_free(void) {
    if (sWriter && threadGetCurrent() != sWriter)
        LightEvent_Wait(&sSaveWritten);
}

static const char *const sGames[GAME_VERSIONS] = {[GAME_ROKUSHO] = "rokusho", [GAME_METABEE] = "metabee"};

static void save_path(char *path, size_t size, int slot, const char *extension) {
    const char *game = sGames[gGameVersion];
    if (slot == 0)
        snprintf(path, size, FOLDER "/%s.%s", game, extension);
    else
        snprintf(path, size, FOLDER "/%s-%d.%s", game, slot + 1, extension);
}

static bool read_file(const char *path, void *data, size_t size) { // in one piece: small reads are slow
    int file = open(path, O_RDONLY);
    size_t done = 0;
    ssize_t n = 1;

    if (file < 0)
        return false;
    while (done < size && (n = read(file, (char *)data + done, size - done)) > 0)
        done += n;
    close(file);
    return done == size;
}

void platform_save_read(int slot, uint8_t *data, int size) {
    char path[96];

    files_free();
    save_path(path, sizeof(path), slot, "sav");
    if (read_file(path, data, size))
        return;
    save_path(path, sizeof(path), slot, "tmp"); // the console was switched off between the two steps below
    if (!read_file(path, data, size))
        memset(data, 0xFF, size);
}

static void write_slot(int slot);

static void write_save(void) {
    char path[96], temporary[96];
    bool written = false;
    FILE *f;

    save_path(path, sizeof(path), sSave.slot, "sav");
    save_path(temporary, sizeof(temporary), sSave.slot, "tmp");
    f = fopen(temporary, "wb");
    if (f) {
        written = fwrite(sSave.data, 1, SAVE_SIZE, f) == SAVE_SIZE;
        written = fclose(f) == 0 && written;
    }
    test_card();
    if (!written) {
        sSave.failed = true;
        return;
    }
    remove(path);
    test_card();
    rename(temporary, path);
    test_card();
    write_slot(sSave.slot);
    test_card();
    write_stats(&sSave.stats);
    test_card();
}

static void writer_main(void *arg) {
    (void)arg;
    for (;;) {
        LightEvent_Wait(&sWriteSave);
        if (sWriterEnds)
            return;
        write_save();
        LightEvent_Signal(&sSaveWritten);
    }
}

static void writer_start(void) {
    s32 priority = 0x30;

    if (!test_save_thread())
        return;
    LightEvent_Init(&sWriteSave, RESET_ONESHOT);
    LightEvent_Init(&sSaveWritten, RESET_STICKY);
    LightEvent_Signal(&sSaveWritten);
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    sWriter = threadCreate(writer_main, NULL, 0x8000, priority - 1, -2, false); // ahead of the game, but it mostly waits
}

static void writer_stop(void) {
    if (!sWriter)
        return;
    files_free();
    sWriterEnds = true;
    LightEvent_Signal(&sWriteSave);
    threadJoin(sWriter, U64_MAX);
    threadFree(sWriter);
    sWriter = NULL;
}

void platform_save_write(int slot, const uint8_t *data, int size) {
    if (SPEED_TESTING) // leaves the player's saves alone
        return;
    files_free();
    sSave.slot = slot;
    memcpy(sSave.data, data, size < SAVE_SIZE ? size : SAVE_SIZE);
    sSave.stats = sStats;
    if (!sWriter) {
        write_save();
        return;
    }
    LightEvent_Clear(&sSaveWritten);
    LightEvent_Signal(&sWriteSave);
}

static void look_at_save(void) { // whether it could be written
    if (!sSave.failed)
        return;
    sSave.failed = false;
    platform_log("save %d could not be written", sSave.slot + 1);
}

void platform_log(const char *format, ...) {
    static bool begun;
    FILE *f;
    va_list args;

    files_free();
    f = fopen(FOLDER "/log.txt", "a");
    if (!f)
        return;
    if (!begun)
        fputs("version " PORT_VERSION "\n", f);
    begun = true;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

static const char *slot_path(void) { // the file that says which slot of this game was used last
    return METABEE ? FOLDER "/slot-metabee.txt" : FOLDER "/slot.txt";
}

static void write_slot(int slot) {
    FILE *f = SPEED_TESTING ? NULL : fopen(slot_path(), "w");
    if (!f)
        return;
    fprintf(f, "%d\n", slot + 1);
    fclose(f);
}

static void open_last_slot(void) {
    char text[8] = "";
    FILE *f = fopen(slot_path(), "r");
    int i;

    if (f) {
        if (!fgets(text, sizeof(text), f))
            text[0] = 0;
        fclose(f);
    }
    save_open(atoi(text) - 1);
    for (i = 0; i < SAVE_SLOTS; i++) // now, and not when the title menu shows them and its music plays
        save_info(i);
}

// ROMs, saves and notes in the folder of the older versions move over, so that nobody has to look for them. A file that is
// there already is never replaced: the other one stays where it is.
static void move_old_files(void) {
    static const char *const kinds[] = {".gba", ".sav", ".tmp", ".txt"};
    static char names[64][256];
    char from[320], to[320];
    int count = 0, i;
    size_t kind;
    struct dirent *entry;
    struct stat st;
    DIR *dir = opendir(OLD_FOLDER);

    if (!dir)
        return;
    while (count < 64 && (entry = readdir(dir))) { // first the names: the folder must not change while it is read
        const char *dot = strrchr(entry->d_name, '.');
        for (kind = 0; dot && kind < sizeof(kinds) / sizeof(kinds[0]); kind++)
            if (!strcasecmp(dot, kinds[kind]) && strlen(entry->d_name) < sizeof(names[0]))
                strcpy(names[count++], entry->d_name);
    }
    closedir(dir);
    for (i = 0; i < count; i++) {
        snprintf(from, sizeof(from), OLD_FOLDER "/%.255s", names[i]);
        snprintf(to, sizeof(to), FOLDER "/%.255s", names[i]);
        if (!stat(from, &st) && S_ISREG(st.st_mode) && stat(to, &st)) // rename would replace it
            rename(from, to);
    }
}

// Any file name will do: the first .gba file in the folder that is an original ROM of this game. look = only tells whether
// there is a file that seems to be one.
static enum RomStatus load_rom(enum GameVersion game, bool look) {
    enum RomStatus status = ROM_WRONG_SIZE;
    DIR *dir = opendir(FOLDER);
    struct dirent *entry;
    char path[512];
    struct stat st;

    while (dir && status != ROM_OK && (entry = readdir(dir))) {
        static uint8_t start[ROM_START];
        const char *dot = strrchr(entry->d_name, '.');
        if (!dot || strcasecmp(dot, ".gba") || entry->d_name[0] == '.')
            continue;
        if (snprintf(path, sizeof(path), FOLDER "/%s", entry->d_name) >= (int)sizeof(path))
            continue;
        if (stat(path, &st) || st.st_size != GBA_ROM_SIZE || !read_file(path, start, sizeof(start)))
            continue;
        if (rom_version(start) != game) {
            if (status == ROM_WRONG_SIZE)
                status = ROM_WRONG_GAME;
            continue;
        }
        if (look)
            status = ROM_OK;
        else if (read_file(path, (void *)GBA_ROM_BASE, GBA_ROM_SIZE))
            status = rom_prepare(GBA_ROM_SIZE);
    }
    if (dir)
        closedir(dir);
    return status;
}

static enum GameVersion last_game(void) {
    char text[16] = "";
    FILE *f = fopen(FOLDER "/game.txt", "r");
    if (f) {
        if (!fgets(text, sizeof(text), f))
            text[0] = 0;
        fclose(f);
    }
    return strncmp(text, sGames[GAME_METABEE], strlen(sGames[GAME_METABEE])) ? GAME_ROKUSHO : GAME_METABEE;
}

static void remember_game(void) {
    FILE *f = SPEED_TESTING ? NULL : fopen(FOLDER "/game.txt", "w");
    if (f) {
        fprintf(f, "%s\n", sGames[gGameVersion]);
        fclose(f);
    }
}

// ---- Start ------------------------------------------------------------------------------------------------------------------

static void message(const char *text, const char *button) {
    consoleInit(GFX_TOP, NULL);
    printf("\n  Medabots\n\n%s\n\n  %s\n", text, button);
    while (aptMainLoop()) {
        gspWaitForVBlank();
        hidScanInput();
        if (hidKeysDown() & (KEY_A | KEY_START | KEY_TOUCH))
            break;
    }
}

static void speed_message(void) {
    static char text[640];
    double slower = speed_times_slower(0);

    snprintf(text, sizeof(text), "  SPEED TEST: as fast as an old 3DS\n\n%s"
             "  Calculating is %.1f times slower now.\n\n"
             "  Choppy pictures and sound are expected.\n  Your saves are read, but never changed:\n"
             "  whatever you save here is lost at the end.\n\n"
             "  Please walk around, open the menus and have\n  a Robattle, for about five minutes.\n"
             "  Then send speed-test.txt from the folder\n  /3ds/medabotsRM/ on the SD card.",
             slower < 2.2 ? "  !! This console did not slow down, so the\n  !! numbers will not be right.\n\n" : "", slower);
    message(text, "Press A to start.");
}

int main(void) {
    static const char *const errors[] = {
        [ROM_WRONG_SIZE] = "  Your copy of the game was not found.\n\n"
                           "  Put the ROM of\n  Medabots - Rokusho Version (USA) or\n  Medabots - Metabee Version (USA), or both,\n"
                           "  into this folder of the SD card:\n\n"
                           "  /3ds/medabotsRM/\n\n  The file name must end in .gba",
        [ROM_WRONG_GAME] = "  The .gba file in /3ds/medabotsRM/\n  is another game or another version.\n\n"
                           "  It has to be\n  Medabots - Rokusho Version (USA) or\n  Medabots - Metabee Version (USA)",
        [ROM_MODIFIED] = "  A ROM in /3ds/medabotsRM/ has\n  been changed (a patch or a bad copy).\n\n"
                         "  This port needs the original\n  Medabots - Rokusho Version (USA) or\n  Medabots - Metabee Version (USA)",
    };
    enum RomStatus status, other;
    enum GameVersion game;
    bool sound, both;
    u64 began;

    if (SPEED_TESTING)
        speed_slow_down();
    else
        osSetSpeedupEnable(true);
    gfxInitDefault();
    mkdir("sdmc:/3ds", 0777);
    mkdir(FOLDER, 0777);
    move_old_files();
    began = speed_now();
    game = last_game();
    status = load_rom(game, false);
    other = load_rom(!game, status == ROM_OK);
    both = status == ROM_OK && other == ROM_OK;
    speed_loaded(began);
    if (status != ROM_OK && other != ROM_OK) {
        message(errors[status > other ? status : other], "Press A to close.");
        gfxExit();
        return 0;
    }
    if (status == ROM_MODIFIED)
        message(errors[status], "Press A to play the other game.");
    if (SPEED_TESTING && !TESTING)
        speed_message();
    sound = sound_start();
    if (!sound)
        message("  There will be no sound: the file\n  /3ds/dspfirm.cdc is missing.\n\n"
                "  Luma3DS can create it: hold L + Down\n  and press Select, then choose\n"
                "  Miscellaneous options, Dump DSP firmware.", "Press A to play without sound.");
    gfxExit();
    gfxInit(GSP_RGB565_OES, GSP_RGB565_OES, false);
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    gfxSet3D(false);
    if (!gpu_start())
        platform_log("the graphics chip is not used");
    aptHook(&sAptHook, on_apt, NULL);
    count_refreshes(); // after gpu_start, which takes the interrupt too
    helper_start();
    writer_start();
    clock_start();

    game = both ? choose_game(gGameVersion) : gGameVersion;
    status = game == gGameVersion || game == GAME_VERSIONS ? ROM_OK : load_rom(game, false);
    if (status == ROM_OK && game != GAME_VERSIONS) {
        remember_game();
        open_last_slot();
        port_run();
        link_exit();
        files_free();
        look_at_save();
        write_slot(gSaveSlot);
        write_stats(&sStats);
        speed_write(FOLDER "/speed-test.txt", PORT_VERSION, sStats.sound_gaps);
    }
    writer_stop();
    helper_stop();
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, NULL, NULL, false);
    clock_stop();
    aptUnhook(&sAptHook);
    sound_stop();
    gpu_stop();
    gfxExit();
    if (status != ROM_OK) {
        gfxInitDefault();
        message(errors[status], "Press A to close.");
        gfxExit();
    }
    return 0;
}
