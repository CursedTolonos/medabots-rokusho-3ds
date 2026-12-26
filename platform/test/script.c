// SCRIPT lines (FRAME may be "+N", counted from the line before):
//   FRAME press KEYS [LENGTH]          hold buttons (A+UP ...) for LENGTH frames, 4 by default
//   FRAME repeat KEYS EVERY COUNT      press them COUNT times
//   FRAME touch X Y [LENGTH]           hold the stylus on the bottom screen
//   FRAME shot NAME                    write a picture
//   FRAME shots EVERY COUNT            write a picture every so many frames
//   FRAME record FILE                  play the buttons of a recording (platform/host/remote.c) from here on
//   FRAME marks EVERY COUNT            log where the player is and a checksum of what they own every so many frames
//   FRAME state MODE STATE SUBSTATE    jump to a game screen
//   FRAME poke ADDRESS VALUE           write a byte of GBA memory
//   FRAME give all                     fill the save with Medabots, parts and items
//   FRAME give vehicles                then also what the four vehicles need
//   FRAME battle ID                    start a battle
//   FRAME win battles                  every Robattle from here on is won after its first action
//   FRAME script HEX HEX ...           run map script commands
//   FRAME link PLAN                    play linked with another console, see link_play.c
//   FRAME area ID X Y                  go to an area (-1 -1 = its middle, -2 N = beside water)
#include "script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void test_give_all(void);
void test_give_vehicles(void);
void test_win_battles(void);
void test_frame(void);
void test_start_battle(int id);
void test_run_script(const unsigned char *bytes, int count);
void test_enter_area(int area, int x, int y);
void test_mark(char *text, int size);
void test_link_plan(const char *plan);
int test_link_frame(void);

struct Event {
    int frame, kind, keys, x, y, length; // kind 11: x = every, y = how often
    char name[64];
};

#define MAX_EVENTS 16384

static struct Event sEvents[MAX_EVENTS];
static int sEventCount;
static struct {
    struct {
        uint16_t keys; // 0x8000: the stylus at x, y
        uint8_t x, y;
        int32_t frames;
    } * runs;
    int count, at, left, start;
} sRecord;

static void load_record(const char *script, const char *name, int start) {
    char path[256];
    int count;
    FILE *f;
    const char *slash = strrchr(script, '/');

    snprintf(path, sizeof(path), "%.*s%s", slash ? (int)(slash + 1 - script) : 0, script, name);
    f = fopen(path, "rb");
    if (!f)
        return;
    if (fread(&count, 4, 1, f) == 1 && count > 0 && (sRecord.runs = malloc(count * sizeof(sRecord.runs[0])))) {
        fseek(f, 8, SEEK_SET);
        sRecord.count = fread(sRecord.runs, sizeof(sRecord.runs[0]), count, f);
        sRecord.start = start;
        sRecord.left = sRecord.runs[0].frames;
    }
    fclose(f);
}

static void play_record(struct PortInput *input) {
    while (sRecord.left == 0) {
        if (++sRecord.at >= sRecord.count)
            return;
        sRecord.left = sRecord.runs[sRecord.at].frames;
    }
    sRecord.left--;
    input->keys = sRecord.runs[sRecord.at].keys & 0x3FF;
    if (sRecord.runs[sRecord.at].keys & 0x8000)
        input->touch = (struct TouchState){true, sRecord.runs[sRecord.at].x * 2, sRecord.runs[sRecord.at].y};
}

static int parse_keys(const char *s) {
    static const char *const names[] = {"A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L"};
    char buf[64], *t;
    int k = 0, i;
    snprintf(buf, sizeof(buf), "%s", s);
    for (t = strtok(buf, "+"); t; t = strtok(NULL, "+"))
        for (i = 0; i < 10; i++)
            if (!strcmp(t, names[i]))
                k |= 1 << i;
    return k;
}

bool script_load(const char *path) {
    char line[256], kind[32], arg[64];
    int last = 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    while (fgets(line, sizeof(line), f)) {
        struct Event *e = &sEvents[sEventCount];
        char when[32];
        int n, a = 0, b = 0, c = 0;
        if (line[0] == '#' || sscanf(line, "%31s %31s %63s", when, kind, arg) < 3)
            continue;
        n = when[0] == '+' ? last + atoi(when + 1) : atoi(when);
        last = n;
        memset(e, 0, sizeof(*e));
        e->frame = n;
        e->length = 4;
        if (!strcmp(kind, "press")) {
            e->kind = 1;
            e->keys = parse_keys(arg);
            if (sscanf(line, "%*s %*s %*s %d", &a) == 1)
                e->length = a;
        } else if (!strcmp(kind, "repeat")) {
            sscanf(line, "%*s %*s %*s %d %d", &a, &b);
            for (c = 0; c < b && sEventCount < MAX_EVENTS - 1; c++) {
                sEvents[sEventCount] = (struct Event){.frame = n + c * a, .kind = 1, .keys = parse_keys(arg), .length = 4};
                sEventCount++;
            }
            last = n + a * b;
            continue;
        } else if (!strcmp(kind, "record")) {
            load_record(path, arg, n);
            continue;
        } else if (!strcmp(kind, "shots") || !strcmp(kind, "marks")) {
            e->kind = !strcmp(kind, "shots") ? 11 : 12;
            sscanf(line, "%*s %*s %d %d", &e->x, &e->y);
        } else if (!strcmp(kind, "state")) {
            e->kind = 4;
            sscanf(line, "%*s %*s %d %d %d", &e->keys, &e->x, &e->y);
        } else if (!strcmp(kind, "poke")) {
            e->kind = 5;
            sscanf(line, "%*s %*s %i %i", &e->x, &e->y);
        } else if (!strcmp(kind, "touch")) {
            e->kind = 2;
            n = sscanf(line, "%*s %*s %d %d %d", &a, &b, &c);
            e->x = a;
            e->y = b;
            if (n == 3)
                e->length = c;
        } else if (!strcmp(kind, "give")) {
            e->kind = 6;
            e->x = !strcmp(arg, "vehicles");
        } else if (!strcmp(kind, "win")) {
            e->kind = 10;
        } else if (!strcmp(kind, "battle")) {
            e->kind = 7;
            e->keys = atoi(arg);
        } else if (!strcmp(kind, "link")) {
            e->kind = 13;
            snprintf(e->name, sizeof(e->name), "%s", arg);
        } else if (!strcmp(kind, "script")) {
            char *p = strstr(line, "script") + 6;
            e->kind = 8;
            while (e->length = 0, sscanf(p, "%x%n", (unsigned *)&a, &b) == 1) {
                e->name[e->x++] = a;
                p += b;
            }
        } else if (!strcmp(kind, "area")) {
            e->kind = 9;
            sscanf(line, "%*s %*s %d %d %d", &e->keys, &e->x, &e->y);
        } else {
            e->kind = 3;
            snprintf(e->name, sizeof(e->name), "%s", arg);
        }
        sEventCount++;
    }
    fclose(f);
    return true;
}

void script_frame(int frame, struct PortInput *input, void (*shot)(const char *name)) {
    int i;

    test_frame();
    input->keys = 0;
    input->touch.down = false;
    if (sRecord.runs && frame >= sRecord.start && sRecord.at < sRecord.count)
        play_record(input);
    input->keys |= test_link_frame();
    for (i = 0; i < sEventCount; i++) {
        struct Event *e = &sEvents[i];
        if (e->kind == 13 && frame == e->frame)
            test_link_plan(e->name);
        if ((e->kind == 11 || e->kind == 12) && frame >= e->frame && (frame - e->frame) % e->x == 0 && (frame - e->frame) / e->x < e->y) {
            char text[128];
            if (e->kind == 11) {
                snprintf(text, sizeof(text), "f%07d", frame);
                shot(text);
            } else {
                test_mark(text, sizeof(text));
                test_log("mark %d: %s, sound %08x\n", frame, text, script_sound(NULL, 0));
            }
        }
        if (frame < e->frame || frame >= e->frame + (e->kind < 3 ? e->length : 1) || e->kind >= 11)
            continue;
        switch (e->kind) {
        case 1:
            input->keys |= e->keys;
            break;
        case 2:
            input->touch = (struct TouchState){true, e->x, e->y};
            break;
        case 3:
            shot(e->name);
            break;
        case 4:
            port_set_state(e->keys, e->x, e->y);
            break;
        case 5:
            *(uint8_t *)port_gba_pointer(e->x) = e->y;
            break;
        case 6:
            if (e->x)
                test_give_vehicles();
            else
                test_give_all();
            break;
        case 10:
            test_win_battles();
            break;
        case 7:
            test_start_battle(e->keys);
            break;
        case 8:
            test_run_script((unsigned char *)e->name, e->x);
            break;
        case 9:
            test_enter_area(e->keys, e->x, e->y);
            break;
        }
    }
}

unsigned script_sound(const int16_t *samples, int frames) {
    static unsigned sum = 2166136261u;
    int i;
    for (i = 0; i < frames * 2; i++)
        sum = (sum ^ (uint16_t)samples[i]) * 16777619u;
    return sum;
}
