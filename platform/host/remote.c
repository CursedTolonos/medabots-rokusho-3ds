// Remote play for the PC test build (-r PIPE): another program plays the game through two named pipes, PIPE.in
// (struct Request) and PIPE.out. It holds buttons for some frames and reads the game's memory after them. It
// can also take a copy of the whole running game (fork) and come back to it, to try something again.
// Every button that led to the present moment is kept, so the game can be played again from the start.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fighter.h"
#include "gba_mem.h"
#include "remote.h"

#define IWRAM_SIZE 0x8000
#define EXIT_KEPT 77 // this copy is not needed any more: the one before it goes on waiting

struct Request {
    char cmd;     // k: hold keys for n frames, u: the same but stop when the game's state changes (a: tap the
                  // keys, 2 frames down of every a), m: read n bytes at a, f: take a copy, q: back to the
                  // copy, c: forget the copy, s: write a picture, l: the buttons so far, x: end
                  // w: try the Robattle that is going on out, up to n times and until a won one is worth a, and
                  // answer with the buttons of the best one
    uint8_t draw; // draw the last frame
    uint16_t keys; // bit 15: touch at a, b
    int32_t n, a, b;
    char name[48];
};

struct Run {
    uint16_t keys;
    uint8_t x, y;
    int32_t frames;
};

#define MAX_RUNS 0x100000

static int sIn = -1, sOut, sDepth, sLeft, sRunCount, sTap, sUntil[3];
static bool sDraw, sReply;
static struct Request sRequest;
static struct Run sRuns[MAX_RUNS];
static int sFightPipe = -1, sFightFrom;
static struct Fight sFight, sBest;

static void put(const void *data, int size) {
    const char *p = data;
    while (size > 0) {
        int n = write(sOut, p, size);
        if (n <= 0)
            _exit(4);
        p += n;
        size -= n;
    }
}

static void put_state(int frame) {
    int head[5] = {frame, 0, 0, 0, sDepth};
    port_get_state(head + 1);
    put(head, sizeof(head));
    put(gbaIwram, IWRAM_SIZE);
}

static void on_kept(int sig) {
    (void)sig;
    _exit(EXIT_KEPT);
}

bool remote_open(const char *path) {
    char name[512];
    snprintf(name, sizeof(name), "%s.in", path);
    sIn = open(name, O_RDWR);
    snprintf(name, sizeof(name), "%s.out", path);
    sOut = open(name, O_RDWR);
    prctl(PR_SET_CHILD_SUBREAPER, 1);
    if (sIn >= 0 && sOut >= 0 && fork() != 0) {
        while (wait(NULL) > 0 || errno == EINTR)
            ; // stays until the last copy of the game has ended
        _exit(0);
    }
    signal(SIGUSR1, on_kept);
    return sIn >= 0 && sOut >= 0;
}

bool remote_active(void) { return sIn >= 0; }

bool remote_draws(void) { return sDraw && sLeft <= 2; }

static void take_copy(void) {
    if (fork() == 0) {
        sDepth++;
        prctl(PR_SET_CHILD_SUBREAPER, 1);
        return;
    }
    for (;;) {
        int status;
        if (waitpid(-1, &status, 0) < 0) {
            if (errno == EINTR)
                continue;
            _exit(5);
        }
        if (WIFEXITED(status) && WEXITSTATUS(status) == EXIT_KEPT)
            continue;
        if (WIFEXITED(status) && WEXITSTATUS(status) == 9)
            _exit(9);
        return;
    }
}

static void add_run(const struct Request *r, uint16_t keys, int frames) {
    struct Run *last = &sRuns[sRunCount - 1];
    bool first = sFightPipe >= 0 && sRunCount == sFightFrom;
    uint8_t x = r->keys & 0x8000 ? r->a / 2 : 0, y = r->keys & 0x8000 ? r->b : 0;
    if (sRunCount && !first && last->keys == keys && last->x == x && last->y == y) {
        last->frames += frames;
    } else if (sRunCount < MAX_RUNS) {
        sRuns[sRunCount++] = (struct Run){keys, x, y, frames};
    }
}

static bool read_all(int fd, void *data, int size) {
    char *p = data;
    while (size > 0) {
        int n = read(fd, p, size);
        if (n <= 0)
            return false;
        p += n;
        size -= n;
    }
    return true;
}

#define FIGHTS_AT_ONCE 12

// Fights copies of the Robattle, some at a time. True in a copy, which has to play one.
static bool try_fights(const struct Request *r) {
    static struct Run runs[0x4000], best[0x4000];
    int head[5] = {-1000000, 0, 0, 0, 0}; // value, tries, won, runs, average value of the lost ones
    long lost = 0;
    memset(&sBest, 0, sizeof(sBest));
    for (int first = 0; first < r->n; first += FIGHTS_AT_ONCE) {
        int fds[FIGHTS_AT_ONCE];
        for (int i = 0; i < FIGHTS_AT_ONCE; i++) {
            int seed = first + i, p[2];
            if (pipe(p))
                _exit(7);
            if (fork() == 0) {
                close(p[0]);
                sFightPipe = p[1];
                sFightFrom = sRunCount;
                sFight = sBest;
                sFight.count = first && (i & 1) ? (seed * 7919) % (sBest.count + 1) : 0;
                fighter_start(&sFight, seed);
                return true;
            }
            close(p[1]);
            fds[i] = p[0];
        }
        for (int i = 0; i < FIGHTS_AT_ONCE; i++) {
            struct Fight fight;
            int count;
            if (read_all(fds[i], &fight, sizeof(fight)) && read_all(fds[i], &count, 4) && count <= 0x4000 &&
                read_all(fds[i], runs, count * sizeof(runs[0]))) {
                head[1]++;
                head[2] += fight.value >= 10000;
                lost += fight.value < 0 && fight.value != FIGHT_STUCK ? fight.value : 0;
                if (fight.value > head[0]) {
                    head[0] = fight.value;
                    head[3] = count;
                    sBest = fight;
                    memcpy(best, runs, count * sizeof(runs[0]));
                }
            }
            close(fds[i]);
        }
        for (int i = 0; i < FIGHTS_AT_ONCE; i++)
            wait(NULL);
        if (head[0] >= r->a)
            break;
    }
    head[4] = head[1] > head[2] ? lost / (head[1] - head[2]) : 0;
    put(head, sizeof(head));
    put(best, head[3] * sizeof(best[0]));
    return false;
}

static void end_fight(void) {
    int count = sRunCount - sFightFrom;
    sOut = sFightPipe;
    put(&sFight, sizeof(sFight));
    put(&count, 4);
    put(sRuns + sFightFrom, count * sizeof(sRuns[0]));
    _exit(0);
}

void remote_frame(int frame, struct PortInput *input, void (*shot)(const char *name)) {
    struct Request *r = &sRequest;
    uint16_t keys;

    if (sFightPipe >= 0) {
        unsigned int pressed;
        if (!fighter_keys(&pressed))
            end_fight();
        r->keys = 0;
        add_run(r, pressed, 1);
        input->keys = pressed;
        input->touch.down = false;
        return;
    }
    if (sLeft && r->cmd == 'u') {
        int now[3];
        port_get_state(now);
        if (memcmp(now, sUntil, sizeof(now)))
            sLeft = 0;
    }
    while (sLeft == 0) {
        if (sReply)
            put_state(frame);
        sReply = false;
        if (read(sIn, r, sizeof(*r)) != sizeof(*r))
            _exit(6);
        switch (r->cmd) {
        case 'k':
            sLeft = r->n;
            sDraw = r->draw;
            sReply = true;
            break;
        case 'u':
            sLeft = r->n;
            sDraw = false;
            sReply = true;
            sTap = 0;
            port_get_state(sUntil);
            break;
        case 'm':
            put((unsigned)r->a >= 0x04000000 && (unsigned)r->a < 0x08000000 ? gba_translate(r->a) : port_gba_pointer(r->a), r->n);
            break;
        case 'f':
            take_copy();
            sReply = true;
            break;
        case 'q':
            _exit(0);
        case 'c':
            kill(getppid(), SIGUSR1);
            sDepth--;
            sReply = true;
            break;
        case 's':
            shot(r->name);
            sReply = true;
            break;
        case 'w':
            if (try_fights(r)) {
                remote_frame(frame, input, shot);
                return;
            }
            break;
        case 'l':
            put(&sRunCount, 4);
            put(sRuns, sRunCount * sizeof(sRuns[0]));
            break;
        default:
            _exit(9);
        }
    }
    sLeft--;
    keys = r->keys;
    if (r->cmd == 'u' && r->a && sTap++ % r->a > 1)
        keys = 0;
    add_run(r, keys, 1);
    input->keys = keys & 0x3FF;
    input->touch.down = keys >> 15;
    input->touch.x = r->a;
    input->touch.y = r->b;
}
