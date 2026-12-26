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

#include "gba_mem.h"
#include "gpu.h"
#include "link.h"
#include "port.h"
#include "speed.h"
#include "speed_test.h"

#define FOLDER "sdmc:/3ds/medabots-rokusho"
#define FAST_FORWARD 4 // times the normal speed

#ifdef TEST_BUILD // plays a script, at full speed unless there is a file test/paced.txt (test_run.c)
#define TESTING 1
bool test_paced(void);
#define UNPACED (!test_paced())
void test_draw_begins(void);
bool test_frame_ends(uint16_t *const shown[2], struct PortInput *input);
void test_sound(const int16_t *samples, int frames);
#else
#define TESTING 0
#define UNPACED 0
#define test_draw_begins()
#define test_frame_ends(shown, input) true
#define test_sound(samples, frames)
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
static struct { // for speed.txt, without fast forward
    unsigned frames, left_out, late, sound_gaps;
    u64 began, busy, longest;
} sStats;

static void on_refresh(void *arg) {
    (void)arg;
    sRefreshes++;
}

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
        u64 since = speed_now();
        gspWaitForVBlank();
        speed_waited(since);
    }
    *top = back_buffer(GFX_TOP);
    *bottom = back_buffer(GFX_BOTTOM);
    return true;
}

void platform_compose(const struct PortTop *top, const struct PortBottom *bottom) {
    u64 since = speed_now();
    int i;

    if (!top && !bottom)
        return;
    gpu_wait();
    // The buffers that are to be filled may still be shown.
    for (i = 0; i < 3 && !UNPACED && ((top && gspIsPresentPending(GSP_SCREEN_TOP)) || (bottom && gspIsPresentPending(GSP_SCREEN_BOTTOM))); i++)
        gspWaitForVBlank();
    speed_waited(since);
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

static void wait_for_turn(void) {
    u64 busy = svcGetSystemTick() - sStats.began;

    speed_frame(busy, sDrawn, !sFast && sStats.began);
    if (sFast && !sDrawn)
        return;
    sDue++;
    if (!sFast && sStats.began) {
        sStats.frames++;
        sStats.busy += busy;
        if (busy > sStats.longest)
            sStats.longest = busy;
        sStats.late += (s32)(sRefreshes - sDue) > 0;
    }
    if (SPEED_TESTING && ++sWritten >= 30 * 60) { // half a minute; it may be switched off at any time
        sWritten = 0;
        speed_write(FOLDER "/speed-test.txt", VERSION, sStats.sound_gaps);
        sDue = sRefreshes;
    }
    if ((s32)(sRefreshes - sDue) > 6) // after a pause or a long load: start afresh
        sDue = sRefreshes;
    while ((s32)(sRefreshes - sDue) < 0)
        gspWaitForVBlank();
}

static void write_stats(void) {
    FILE *f = SPEED_TESTING ? NULL : sStats.frames ? fopen(FOLDER "/speed.txt", "w") : NULL;
    if (!f)
        return;
    fprintf(f, "version: " VERSION "\nframes: %u\npictures left out: %u\nlate frames: %u\nsound gaps: %u\n", sStats.frames, sStats.left_out,
            sStats.late, sStats.sound_gaps);
    fprintf(f, "work per frame: %.1f ms of 16.7, longest %.1f ms\nsecond core: %s\n",
            sStats.busy / sStats.frames / CPU_TICKS_PER_MSEC, sStats.longest / CPU_TICKS_PER_MSEC, helper_runs() ? "yes" : "no");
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
    test_sound(samples, frames);
    if (!sSamples)
        return;
    if (sFast) { // the sound goes faster too: one output sample from every four
        static int16_t fast[BUFFER_FRAMES * 2];
        static int count;
        int i, k;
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
        sStats.sound_gaps++;
    }
    queue_samples(samples, frames);
}

// ---- Input and the frame ---------------------------------------------------------------------------------------------

static aptHookCookie sAptHook;
static bool sBack;

static void on_apt(APT_HookType type, void *arg) {
    (void)arg;
    if (type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP) {
        screen_refresh();
        speed_stay_slow();
        sBack = true;
    }
}

static void count_refreshes(void) { gspSetEventCallback(GSPGPU_EVENT_VBlank0, on_refresh, NULL, false); }

static bool main_loop(void) { // the HOME Menu and sleep happen in here
    bool goes_on = aptMainLoop();
    if (sBack) // citro3d took the display's interrupt for itself, and it does so after on_apt
        count_refreshes();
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
    if (!main_loop())
        return false;
    sStats.began = svcGetSystemTick();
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

static void save_path(char *path, size_t size, int slot, const char *extension) {
    if (slot == 0)
        snprintf(path, size, FOLDER "/rokusho.%s", extension);
    else
        snprintf(path, size, FOLDER "/rokusho-%d.%s", slot + 1, extension);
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

    save_path(path, sizeof(path), slot, "sav");
    if (read_file(path, data, size))
        return;
    save_path(path, sizeof(path), slot, "tmp"); // the console was switched off between the two steps below
    if (!read_file(path, data, size))
        memset(data, 0xFF, size);
}

static void slot_file(bool write);

void platform_save_write(int slot, const uint8_t *data, int size) {
    char path[96], temporary[96];
    bool written = false;
    FILE *f;

    if (SPEED_TESTING) // leaves the player's saves alone
        return;
    save_path(path, sizeof(path), slot, "sav");
    save_path(temporary, sizeof(temporary), slot, "tmp");
    f = fopen(temporary, "wb");
    if (f) {
        written = fwrite(data, 1, size, f) == (size_t)size;
        written = fclose(f) == 0 && written;
    }
    if (!written) {
        platform_log("save %d could not be written", slot + 1);
        return;
    }
    remove(path);
    rename(temporary, path);
    slot_file(true);
    write_stats();
}

void platform_log(const char *format, ...) {
    static bool begun;
    FILE *f = fopen(FOLDER "/log.txt", "a");
    va_list args;
    if (!f)
        return;
    if (!begun)
        fputs("version " VERSION "\n", f);
    begun = true;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

static void slot_file(bool write) { // which slot was used last
    char text[8] = "";
    FILE *f = SPEED_TESTING && write ? NULL : fopen(FOLDER "/slot.txt", write ? "w" : "r");
    if (write && f)
        fprintf(f, "%d\n", gSaveSlot + 1);
    if (!write) {
        if (f && !fgets(text, sizeof(text), f))
            text[0] = 0;
        save_open(atoi(text) - 1);
    }
    if (f)
        fclose(f);
}

// Any file name will do: takes the first .gba file in the folder that is the right game.
static enum RomStatus load_rom(void) {
    enum RomStatus status = ROM_WRONG_SIZE, now;
    DIR *dir = opendir(FOLDER);
    struct dirent *entry;
    char path[512];
    struct stat st;

    while (dir && status != ROM_OK && (entry = readdir(dir))) {
        const char *dot = strrchr(entry->d_name, '.');
        if (!dot || strcasecmp(dot, ".gba") || entry->d_name[0] == '.')
            continue;
        if (snprintf(path, sizeof(path), FOLDER "/%s", entry->d_name) >= (int)sizeof(path))
            continue;
        if (stat(path, &st) || st.st_size != GBA_ROM_SIZE || !read_file(path, (void *)GBA_ROM_BASE, GBA_ROM_SIZE))
            continue;
        now = rom_prepare(GBA_ROM_SIZE);
        if (now == ROM_OK || status == ROM_WRONG_SIZE || now == ROM_MODIFIED)
            status = now;
    }
    if (dir)
        closedir(dir);
    return status;
}

// ---- Start ------------------------------------------------------------------------------------------------------------------

static void message(const char *text, const char *button) {
    consoleInit(GFX_TOP, NULL);
    printf("\n  Medabots: Rokusho Version\n\n%s\n\n  %s\n", text, button);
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
             "  Then send speed-test.txt from the folder\n  /3ds/medabots-rokusho/ on the SD card.",
             slower < 2.2 ? "  !! This console did not slow down, so the\n  !! numbers will not be right.\n\n" : "", slower);
    message(text, "Press A to start.");
}

int main(void) {
    static const char *const errors[] = {
        [ROM_WRONG_SIZE] = "  Your copy of the game was not found.\n\n"
                           "  Put the ROM of\n  Medabots - Rokusho Version (USA)\n  into this folder of the SD card:\n\n"
                           "  /3ds/medabots-rokusho/\n\n  The file name must end in .gba",
        [ROM_WRONG_GAME] = "  The .gba file in /3ds/medabots-rokusho/\n  is another game or another version.\n\n"
                           "  It has to be\n  Medabots - Rokusho Version (USA)",
        [ROM_MODIFIED] = "  The ROM in /3ds/medabots-rokusho/ has\n  been changed (a patch or a bad copy).\n\n"
                         "  This port needs the original\n  Medabots - Rokusho Version (USA)",
    };
    enum RomStatus status;
    bool sound;
    u64 began;

    if (SPEED_TESTING)
        speed_slow_down();
    else
        osSetSpeedupEnable(true);
    gfxInitDefault();
    mkdir("sdmc:/3ds", 0777);
    mkdir(FOLDER, 0777);
    began = speed_now();
    status = load_rom();
    speed_loaded(began);
    if (status != ROM_OK) {
        message(errors[status], "Press A to close.");
        gfxExit();
        return 0;
    }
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
    slot_file(false);

    port_run();

    link_exit();
    slot_file(true);
    write_stats();
    speed_write(FOLDER "/speed-test.txt", VERSION, sStats.sound_gaps);
    helper_stop();
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, NULL, NULL, false);
    aptUnhook(&sAptHook);
    sound_stop();
    gpu_stop();
    gfxExit();
    return 0;
}
