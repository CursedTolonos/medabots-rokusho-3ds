// The PC test build's link: two copies of it exchange datagrams through sockets in the file system
// (-c OWN,OTHER,PLAYER). It can also be a bad connection, set by the environment: LINK_LOSS and LINK_DOUBLE in
// percent, LINK_BASE as the delay of every datagram in milliseconds, LINK_DELAY as the longest one that comes on top
// (each datagram gets its own, so they also change places). LINK_PACE=1 plays at the console's speed while linked,
// a greater number does so for that many frames and ends.
// While the file OWN.off exists, nothing gets through.
// Play over the internet uses real sockets (platform/net/internet.c), and the same bad connection if wanted. NET_SERVERS
// are other STUN servers, HOME_ADDRESS is the own address if the way to them doesn't tell it.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "port.h"
#include "link.h"
#include "../net/internet.h"

#define WAITING 512
#define MAX_SIZE 256

static struct sockaddr_un sOwn = {.sun_family = AF_UNIX}, sOther = {.sun_family = AF_UNIX};
static int sSocket = -1, sPlayer, sLoss, sDouble, sDelay, sBase, sPace;
static char sOff[128];
static enum LinkWay sWay;
static unsigned sRandom = 1;
static struct {
    uint32_t due;
    int size; // 0 = free
    char data[MAX_SIZE];
} sWaiting[WAITING];
struct LinkCounts gLinkCounts;

uint32_t platform_milliseconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000u + t.tv_nsec / 1000000;
}

static int setting(const char *name) {
    const char *s = getenv(name);
    return s ? atoi(s) : 0;
}

static int random_below(int n) {
    sRandom = sRandom * 1103515245u + 12345u;
    return (sRandom >> 16) % n;
}

static void read_settings(void) {
    sLoss = setting("LINK_LOSS");
    sDouble = setting("LINK_DOUBLE");
    sDelay = setting("LINK_DELAY");
    sBase = setting("LINK_BASE");
    sPace = setting("LINK_PACE");
    sRandom = sPlayer * 7919 + 1 + setting("LINK_SEED");
}

void link_option(const char *text) {
    if (sscanf(text, "%100[^,],%100[^,],%d", sOwn.sun_path, sOther.sun_path, &sPlayer) != 3) {
        fprintf(stderr, "-c OWN,OTHER,PLAYER\n");
        exit(2);
    }
    snprintf(sOff, sizeof(sOff), "%s.off", sOwn.sun_path);
    read_settings();
}

void platform_link_start(enum LinkWay way) {
    sWay = way;
    if (way == LINK_INTERNET) {
        read_settings();
        internet_link_start();
        return;
    }
    if (!sOwn.sun_path[0] || sSocket >= 0)
        return;
    unlink(sOwn.sun_path);
    sSocket = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    if (bind(sSocket, (struct sockaddr *)&sOwn, sizeof(sOwn))) {
        perror(sOwn.sun_path);
        exit(1);
    }
}

void platform_link_stop(void) {
    if (sWay == LINK_INTERNET)
        internet_link_stop();
    if (sSocket < 0)
        return;
    close(sSocket);
    unlink(sOwn.sun_path);
    sSocket = -1;
    memset(sWaiting, 0, sizeof(sWaiting));
}

enum PlatformLink platform_link_state(int *player) {
    if (sWay == LINK_INTERNET)
        return internet_link_state(player);
    *player = sPlayer;
    if (!sOwn.sun_path[0])
        return PLATFORM_LINK_UNAVAILABLE;
    return access(sOther.sun_path, F_OK) ? PLATFORM_LINK_SEARCHING : PLATFORM_LINK_CONNECTED;
}

static void put(const void *data, int size) {
    if (sWay == LINK_INTERNET)
        internet_link_send(data, size);
    else if (sSocket >= 0 && sendto(sSocket, data, size, 0, (struct sockaddr *)&sOther, sizeof(sOther)) < 0)
        gLinkCounts.refused++;
}

static void send_due(void) {
    uint32_t now = platform_milliseconds();
    int i;
    for (i = 0; i < WAITING; i++)
        if (sWaiting[i].size && (int32_t)(now - sWaiting[i].due) >= 0) {
            put(sWaiting[i].data, sWaiting[i].size);
            sWaiting[i].size = 0;
        }
}

void platform_link_send(const void *data, int size) {
    int copies = 1 + (random_below(100) < sDouble), i;

    send_due();
    gLinkCounts.sent++;
    if (size > MAX_SIZE || random_below(100) < sLoss || access(sOff, F_OK) == 0) {
        gLinkCounts.lost++;
        return;
    }
    while (copies-- > 0) {
        if (!sDelay && !sBase) {
            put(data, size);
            continue;
        }
        for (i = 0; i < WAITING && sWaiting[i].size; i++)
            ;
        if (i < WAITING) {
            sWaiting[i].due = platform_milliseconds() + sBase + random_below(sDelay + 1);
            sWaiting[i].size = size;
            memcpy(sWaiting[i].data, data, size);
        }
    }
}

int platform_link_receive(void *data, int size) {
    int n;
    send_due();
    if (sWay == LINK_INTERNET)
        return internet_link_receive(data, size);
    n = sSocket < 0 ? 0 : recv(sSocket, data, size, 0);
    return n > 0 ? n : 0;
}

bool platform_link_wait(void) {
    gLinkCounts.waits++;
    usleep(200);
    send_due();
    return true;
}

bool link_pace(bool linked) {
    static uint64_t next;
    struct timespec t;
    uint64_t now;

    if (!sPace || !linked)
        return true;
    clock_gettime(CLOCK_MONOTONIC, &t);
    now = t.tv_sec * 1000000ull + t.tv_nsec / 1000;
    if (!gLinkCounts.began)
        gLinkCounts.began = next = now;
    gLinkCounts.frames++;
    gLinkCounts.ended = now;
    next += 16742;
    if (next > now)
        usleep(next - now);
    else
        next = now; // late: no hurrying afterwards, like the console
    return sPace == 1 || gLinkCounts.frames < (unsigned)sPace;
}

// ---- What platform/net/internet.c needs ------------------------------------------------------------------------------

static pthread_t sBackground;
static bool sRunning;

bool net_online(void) { // NET_OFF: there is no network while this file exists
    const char *off = getenv("NET_OFF");
    return !getenv("NET_NONE") && !(off && !access(off, F_OK));
}

bool net_begin(void) { return net_online(); }
void net_end(void) {}
void net_awake(bool awake) { (void)awake; }
bool net_fixed_port(void) { return !getenv("NET_ANY_PORT"); }
const char *net_servers(void) { return getenv("NET_SERVERS"); }

unsigned net_own_address(void) {
    static unsigned address;
    const char *set = getenv("HOME_ADDRESS");
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = 9, .sin_addr.s_addr = htonl(0x08080808)};
    socklen_t size = sizeof(a);
    int s;

    if (!address && set)
        address = ntohl(inet_addr(set));
    if (!address && (s = socket(AF_INET, SOCK_DGRAM, 0)) >= 0) { // sends nothing, only asks for the way there
        if (!connect(s, (struct sockaddr *)&a, sizeof(a)) && !getsockname(s, (struct sockaddr *)&a, &size))
            address = ntohl(a.sin_addr.s_addr);
        close(s);
    }
    return address;
}

unsigned net_random(void) {
    unsigned v;
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(&v, 4, 1, f) != 1)
        v = platform_milliseconds() * 2654435761u;
    if (f)
        fclose(f);
    return v;
}

static void *run_job(void *job) {
    ((void (*)(void))job)();
    return NULL;
}

void net_background(void (*job)(void)) {
    net_wait_background();
    sRunning = !pthread_create(&sBackground, NULL, run_job, (void *)job);
}

void net_wait_background(void) {
    if (sRunning)
        pthread_join(sBackground, NULL);
    sRunning = false;
}

// ---- For platform/test/link_play.c: the codes go through the files TEST_CODES.own and TEST_CODES.friend ------------------

void test_own_code(const char *code) {
    char path[256];
    FILE *f;
    snprintf(path, sizeof(path), "%s.own", getenv("TEST_CODES") ? getenv("TEST_CODES") : "code");
    if ((f = fopen(path, "w"))) {
        fprintf(f, "%s\n", code);
        fclose(f);
    }
}

bool test_friend_code(char *code, int size) {
    char path[256], text[32] = "";
    FILE *f;
    snprintf(path, sizeof(path), "%s.friend", getenv("TEST_CODES") ? getenv("TEST_CODES") : "code");
    if ((f = fopen(path, "r"))) {
        if (fscanf(f, "%31s", text) != 1)
            text[0] = 0;
        fclose(f);
    }
    snprintf(code, size, "%s", text);
    return strlen(text) == PLATFORM_CODE;
}
