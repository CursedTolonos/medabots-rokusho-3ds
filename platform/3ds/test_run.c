// Test build (make TEST=1): plays /3ds/medabotsRM/test/script.txt as fast as it can, for the number of
// frames in frames.txt, and leaves the pictures and a log there. It goes through the same frames as the PC test
// build, so pictures, states and sound can be compared.
#include <3ds.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../net/internet.h"
#include "../test/script.h"
#include "folder.h"
#include "gpu.h"

#define TEST FOLDER "/test/"

static uint16_t *const *sShown;
static int sFrame, sFrames = 1000;
static u64 sBegan, sDrawing, sLongest, sStarted;
static FILE *sLog;
void test_link_report(void);
void files_free(void);

static void shot(const char *name) {
    char path[128];
    FILE *f;
    files_free();
    snprintf(path, sizeof(path), TEST "%s.raw", name);
    f = fopen(path, "wb");
    gpu_finish(sShown);
    if (f) {
        // Azahar mixes up a buffer that the graphics chip filled if a file is written straight from it.
        static uint16_t copy[(400 + 320) * 240];
        memcpy(copy, sShown[0], 400 * 240 * 2);
        memcpy(copy + 400 * 240, sShown[1], 320 * 240 * 2);
        fwrite(copy, 2, (400 + 320) * 240, f);
        fclose(f);
    }
}

void test_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(sLog, format, args);
    va_end(args);
}

void test_own_code(const char *code) {
    FILE *f = fopen(TEST "own.txt", "w");
    if (f) {
        fprintf(f, "%s\n", code);
        fclose(f);
    }
    f = fopen(TEST "home.txt", "w");
    if (f) {
        fprintf(f, "%08x\n", net_own_address());
        fclose(f);
    }
}

bool test_friend_code(char *code, int size) { // whoever runs the test puts it there
    static char kept[32];
    FILE *f;
    if (strlen(kept) != PLATFORM_CODE && (f = fopen(TEST "friend.txt", "r"))) {
        if (fscanf(f, "%31s", kept) != 1)
            kept[0] = 0;
        fclose(f);
    }
    snprintf(code, size, "%s", kept);
    return strlen(kept) == PLATFORM_CODE;
}

bool test_paced(void) { // at the game's own speed
    static int paced = -1;
    FILE *f;
    if (paced < 0) {
        f = fopen(TEST "paced.txt", "r");
        paced = f != NULL;
        if (f)
            fclose(f);
    }
    return paced;
}

// An emulator's SD card answers at once. The file test/card.txt makes each step of writing a save take that many
// milliseconds; a minus sign in front has the save written without its thread, as up to version 1.4.
static int card(void) {
    static int kept = -100000;
    if (kept == -100000) {
        FILE *f = fopen(TEST "card.txt", "r");
        kept = 0;
        if (f) {
            if (fscanf(f, "%d", &kept) != 1)
                kept = 0;
            fclose(f);
        }
    }
    return kept;
}
bool test_save_thread(void) { return card() >= 0; }
void test_card(void) {
    if (card())
        svcSleepThread(abs(card()) * 1000000ll);
}

void test_draw_begins(void) { sBegan = svcGetSystemTick(); }
void test_sound(const int16_t *samples, int frames) { script_sound(samples, frames); }

bool test_frame_ends(uint16_t *const shown[2], struct PortInput *input) {
    u64 now = svcGetSystemTick();
    static int last[3] = {-1, -1, -1};
    int state[3];

    if (sFrame == 0) {
        FILE *f = fopen(TEST "frames.txt", "r");
        if (f) {
            if (fscanf(f, "%d", &sFrames) != 1)
                sFrames = 1000;
            fclose(f);
        }
        script_load(TEST "script.txt");
        sLog = fopen(TEST "log.txt", "w");
        if (!sLog)
            return false;
        sShown = shown;
        sStarted = now;
    } else {
        sDrawing += now - sBegan;
        if (now - sBegan > SYSCLOCK_ARM11 / 4)
            fprintf(sLog, "frame %d: took %llu ms\n", sFrame, (now - sBegan) / (SYSCLOCK_ARM11 / 1000));
        if (now - sBegan > sLongest)
            sLongest = now - sBegan;
    }
    port_get_state(state);
    if (memcmp(state, last, sizeof(state)))
        fprintf(sLog, "frame %d: state %d.%d.%d\n", sFrame, state[0], state[1], state[2]);
    memcpy(last, state, sizeof(state));
    script_frame(sFrame, input, shot);
    if (++sFrame < sFrames && !test_link_over())
        return true;
    fprintf(sLog, "ran %d frames, sound %08x\n", sFrame, script_sound(NULL, 0));
    fprintf(sLog, "ticks per frame: %llu, drawing %llu, longest %llu\n", (now - sStarted) / sFrame, sDrawing / sFrame, sLongest);
    test_link_report();
    fclose(sLog);
    return false;
}
