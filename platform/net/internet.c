#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "internet.h"

#define SERVERS 2
#define FIRST_PORT 47810 // the own port is one of these, so that a console on the same home network finds it
#define PORTS 4
#define ASK_EVERY 500    // milliseconds, while a server has not answered
#define NO_ANSWER 8000
#define STAY_OPEN 15000  // routers forget a connection nobody uses
#define PROBE_EVERY 100
#define MOVED_AFTER 1000
#define CHECK_EVERY 1000
#define HEAD 6           // key, kind, player
#define MAX_DATA 512

enum { PROBE = 'P', HEARD = 'H', DATA = 'D' }; // HEARD: a probe that says the other one's got through

struct Address {
    uint32_t ip; // 0 = none; both in the order of this processor
    uint16_t port;
};

static const char *const sPublic[SERVERS][2] = {{"stun.cloudflare.com", "3478"}, {"stun.l.google.com", "19302"}};
static struct {
    volatile struct Address at;
    struct Address seen; // what it says our address is
    uint32_t asked;
    uint8_t id[12];
} sServers[SERVERS];

static bool sOpen;
static volatile bool sLooking, sLookedUp, sNoNetwork, sGiveUp, sBegan;
static int sSocket = -1;
static uint32_t sSince; // when the servers were asked first
static struct Address sOwn;
static uint8_t sOwnHost;
static uint32_t sHome;    // the own address on the home network
static uint32_t sChecked; // when that and the network were looked at
static char sCode[PLATFORM_CODE + 1];

static char sFriendCode[PLATFORM_CODE + 1];
static struct Address sFriend;
static uint8_t sFriendHost;
static bool sTrying, sHeard, sConnected;
static uint32_t sKey, sProbed, sHeardAt;
static struct Address sPartner; // where its datagrams come from

// ---- Codes ------------------------------------------------------------------------------------------------------
// 60 bits: the address (32), the port (16), the last part of the address on the home network (8), a check (4).
// They are mixed, so one wrong character changes all of them.

static const char sLetters[] = PLATFORM_CODE_LETTERS;
#define MASK ((1ull << 60) - 1)
#define FACTOR 0x5BD1E995A3B2C1Dull

static unsigned check_of(uint64_t v) {
    v *= 0x9E3779B97F4A7C15ull;
    return v >> 60;
}

static uint64_t inverse(uint64_t a) { // of an odd number, modulo a power of 2
    uint64_t x = a;
    int i;
    for (i = 0; i < 6; i++)
        x *= 2 - a * x;
    return x;
}

static uint64_t mix(uint64_t v) {
    v ^= v >> 31;
    v = v * FACTOR & MASK;
    return v ^ v >> 30;
}

static uint64_t unmix(uint64_t v) {
    v ^= v >> 30;
    v = v * inverse(FACTOR) & MASK;
    return v ^ v >> 31;
}

static void write_code(char *code, struct Address a, uint8_t host) {
    uint64_t v = (uint64_t)a.ip << 24 | (uint32_t)a.port << 8 | host;
    int i;

    v = mix(v << 4 | check_of(v));
    for (i = PLATFORM_CODE - 1; i >= 0; i--, v >>= 5)
        code[i] = sLetters[v & 31];
    code[PLATFORM_CODE] = 0;
}

static bool read_code(const char *code, struct Address *a, uint8_t *host) {
    uint64_t v = 0;
    int i;

    for (i = 0; i < PLATFORM_CODE; i++) {
        const char *p = code[i] ? strchr(sLetters, code[i]) : NULL;
        if (!p)
            return false;
        v = v << 5 | (p - sLetters);
    }
    v = unmix(v);
    if ((v & 15) != check_of(v >> 4))
        return false;
    v >>= 4;
    *host = v;
    a->port = v >> 8;
    a->ip = v >> 24;
    return a->port && a->ip >> 24 && a->ip >> 24 != 127 && a->ip >> 24 < 224;
}

// ---- Sockets ----------------------------------------------------------------------------------------------------

static bool same(struct Address a, struct Address b) { return a.ip == b.ip && a.port == b.port; }

static void send_to(struct Address to, const void *data, int size) {
    struct sockaddr_in a;

    if (sSocket < 0 || !to.ip)
        return;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(to.port);
    a.sin_addr.s_addr = htonl(to.ip);
    sendto(sSocket, data, size, 0, (struct sockaddr *)&a, sizeof(a)); // an error counts as a lost datagram
}

static bool open_socket(void) {
    struct sockaddr_in a;
    int i;

    sSocket = socket(AF_INET, SOCK_DGRAM, 0);
    if (sSocket < 0)
        return false;
    fcntl(sSocket, F_SETFL, fcntl(sSocket, F_GETFL, 0) | O_NONBLOCK);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    for (i = 0; i < PORTS && net_fixed_port(); i++) {
        a.sin_port = htons(FIRST_PORT + i);
        if (!bind(sSocket, (struct sockaddr *)&a, sizeof(a)))
            break;
    }
    return true; // without one of these, the system chooses a port for the first datagram
}

static void close_socket(void) {
    if (sSocket >= 0)
        close(sSocket);
    sSocket = -1;
}

// ---- The own address ----------------------------------------------------------------------------------------------

static void look_up(void) {
    char list[128], *entry, *port;
    const char *other = net_servers();
    bool known = false;
    int i;

    while (!sBegan && !sGiveUp) {
        if (net_begin()) {
            sBegan = true;
        } else {
            sNoNetwork = true;
            usleep(500000);
        }
    }
    if (sGiveUp) {
        sLooking = false;
        return;
    }
    sNoNetwork = false;
    for (;;) {
        snprintf(list, sizeof(list), "%s", other ? other : "");
        entry = list;
        for (i = 0; i < SERVERS && !sGiveUp; i++) {
            struct addrinfo hints, *found = NULL;
            const char *host = sPublic[i][0], *service = sPublic[i][1];

            if (other) {
                if (!entry || !(port = strchr(entry, ':')))
                    break;
                *port++ = 0;
                host = entry;
                service = port;
                if ((entry = strchr(port, ',')))
                    *entry++ = 0;
            }
            memset(&hints, 0, sizeof(hints));
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            if (!getaddrinfo(host, service, &hints, &found) && found) {
                const struct sockaddr_in *a = (const struct sockaddr_in *)found->ai_addr;
                sServers[i].at.port = ntohs(a->sin_port);
                sServers[i].at.ip = ntohl(a->sin_addr.s_addr);
                known = true;
            }
            if (found)
                freeaddrinfo(found);
        }
        if (known || sGiveUp)
            break;
        usleep(1000000);
    }
    sLookedUp = true;
    sLooking = false;
}

static void put16(uint8_t *p, unsigned v) { p[0] = v >> 8, p[1] = v; }
static unsigned get16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) << 16 | get16(p + 2); }

static void ask(int i, uint32_t now) {
    static const uint8_t cookie[4] = {0x21, 0x12, 0xA4, 0x42};
    struct Address at = {sServers[i].at.ip, sServers[i].at.port};
    uint8_t q[20] = {0};
    int k;

    if (!at.ip)
        return;
    if (!sServers[i].id[0] && !sServers[i].id[1])
        for (k = 0; k < 12; k++)
            sServers[i].id[k] = net_random() >> 8;
    put16(q, 1); // binding request
    memcpy(q + 4, cookie, 4);
    memcpy(q + 8, sServers[i].id, 12);
    sServers[i].asked = now;
    send_to(at, q, sizeof(q));
}

static void read_answer(const uint8_t *d, int size) {
    int i, at, length;

    for (i = 0; i < SERVERS && !(sServers[i].at.ip && !memcmp(d + 8, sServers[i].id, 12)); i++)
        ;
    if (i == SERVERS || get16(d) != 0x0101)
        return;
    for (at = 20; at + 4 <= size; at += 4 + ((length + 3) & ~3)) {
        unsigned kind = get16(d + at);
        length = get16(d + at + 2);
        if (at + 4 + length > size)
            return;
        if ((kind == 1 || kind == 0x20) && length >= 8 && d[at + 5] == 1) { // (XOR-)MAPPED-ADDRESS, IPv4
            sServers[i].seen.port = get16(d + at + 6) ^ (kind == 0x20 ? 0x2112 : 0);
            sServers[i].seen.ip = get32(d + at + 8) ^ (kind == 0x20 ? 0x2112A442 : 0);
            if (kind == 0x20)
                return;
        }
    }
}

static void update_code(void) {
    uint8_t host = sHome;
    int i;

    // The first server that answered counts, as long as it keeps answering.
    for (i = 0; i < SERVERS && !(sOwn.ip && same(sServers[i].seen, sOwn)); i++)
        ;
    if (i < SERVERS && host == sOwnHost)
        return;
    for (i = 0; i < SERVERS; i++)
        if (sServers[i].seen.ip) {
            if (sOwn.ip)
                platform_log("internet: the own address has changed, so the code is a new one");
            sOwn = sServers[i].seen;
            sOwnHost = host;
            write_code(sCode, sOwn, sOwnHost);
            return;
        }
}

static void maintain(uint32_t now) {
    int i;

    if (!sOpen || !sLookedUp)
        return;
    if (sSocket < 0) {
        if (!open_socket())
            return;
        sSince = now;
        for (i = 0; i < SERVERS; i++)
            sServers[i].asked = now - STAY_OPEN;
    }
    for (i = 0; i < SERVERS; i++)
        if (now - sServers[i].asked >= (sServers[i].seen.ip ? STAY_OPEN : ASK_EVERY))
            ask(i, now);
}

// ---- The other console --------------------------------------------------------------------------------------------

static void send_kind(struct Address to, int kind, const void *data, int size) {
    uint8_t d[HEAD + MAX_DATA];

    if (size > MAX_DATA)
        return;
    memcpy(d, &sKey, 4);
    d[4] = kind;
    d[5] = strcmp(sCode, sFriendCode) > 0;
    memcpy(d + HEAD, data, size);
    send_to(to, d, HEAD + size);
}

static void probe(uint32_t now) {
    int kind = sHeard ? HEARD : PROBE, i;

    if (!sTrying || now - sProbed < PROBE_EVERY)
        return;
    sProbed = now;
    if (sHeard) {
        send_kind(sPartner, kind, NULL, 0);
        return;
    }
    send_kind(sFriend, kind, NULL, 0);
    if (sFriend.ip != sOwn.ip || !sHome)
        return;
    // Behind the same router: many routers do not let a console reach another one through the address outside.
    for (i = 0; i < PORTS; i++)
        send_kind((struct Address){(sHome & ~0xFFu) | sFriendHost, FIRST_PORT + i}, kind, NULL, 0);
    if (sFriend.port - FIRST_PORT >= PORTS)
        send_kind((struct Address){(sHome & ~0xFFu) | sFriendHost, sFriend.port}, kind, NULL, 0);
}

// Reads what has arrived. Returns the size of the next datagram for the game, 0 if there is none.
static int receive(void *data, int size) {
    static uint8_t d[HEAD + MAX_DATA + 1];
    struct sockaddr_in a;
    struct Address from;
    uint32_t now = platform_milliseconds();
    int n, tries = 0;

    while (sSocket >= 0 && tries++ < 200) {
        socklen_t length = sizeof(a);
        memset(&a, 0, sizeof(a));
        n = recvfrom(sSocket, d, sizeof(d), 0, (struct sockaddr *)&a, &length);
        if (n < 0 && (errno == ECONNREFUSED || errno == ECONNRESET)) // an answer to one of our probes: nobody is there yet
            continue;
        if (n <= 0)
            break;
        if (n >= 20 && d[0] == 1 && d[1] == 1 && get32(d + 4) == 0x2112A442) {
            read_answer(d, n);
            continue;
        }
        if (!sTrying || n < HEAD || n > HEAD + MAX_DATA || memcmp(d, &sKey, 4) ||
            d[5] != (strcmp(sCode, sFriendCode) < 0))
            continue;
        from.ip = ntohl(a.sin_addr.s_addr);
        from.port = ntohs(a.sin_port);
        if (!sHeard || (!same(from, sPartner) && now - sHeardAt > MOVED_AFTER))
            sPartner = from;
        if (same(from, sPartner))
            sHeardAt = now;
        sHeard = true;
        if (d[4] == HEARD || d[4] == DATA)
            sConnected = true;
        if (d[4] == DATA) {
            if (!data || n - HEAD > size)
                continue;
            memcpy(data, d + HEAD, n - HEAD);
            return n - HEAD;
        }
    }
    return 0;
}

void internet_link_start(void) {
    sTrying = sFriend.ip != 0 && sCode[0];
    sHeard = sConnected = false;
    sProbed = platform_milliseconds() - PROBE_EVERY;
}

void internet_link_stop(void) { sTrying = sHeard = sConnected = false; }

enum PlatformLink internet_link_state(int *player) {
    uint32_t now = platform_milliseconds();

    if (!sTrying)
        return PLATFORM_LINK_UNAVAILABLE;
    *player = strcmp(sCode, sFriendCode) > 0;
    if (!sConnected) {
        maintain(now);
        receive(NULL, 0);
    }
    probe(now); // also later: the other one may not know yet that it is heard
    return sConnected ? PLATFORM_LINK_CONNECTED : PLATFORM_LINK_SEARCHING;
}

void internet_link_send(const void *data, int size) {
    if (sConnected)
        send_kind(sPartner, DATA, data, size);
}

int internet_link_receive(void *data, int size) { return receive(data, size); }

// ---- For the screen that asks for the codes ------------------------------------------------------------------------

void platform_internet_open(void) {
    int i;

    if (sOpen)
        return;
    sOpen = true;
    sGiveUp = false;
    sSince = platform_milliseconds();
    for (i = 0; i < SERVERS; i++) // also if there is a code already: is the address still the same?
        sServers[i].asked = sSince - STAY_OPEN;
    sChecked = sSince - CHECK_EVERY;
    close_socket(); // the console may have slept since then. The new one gets the same port
    net_awake(true);
}

void platform_internet_rest(void) {
    sOpen = false;
    net_awake(false);
}

void platform_internet_close(void) {
    platform_internet_rest();
    sGiveUp = true;
    internet_link_stop();
    if (sLooking) // this may take seconds; whoever opens it again finds it going on
        return;
    net_wait_background();
    close_socket();
    sLookedUp = sLooking = sNoNetwork = false;
    if (sBegan)
        net_end();
    sBegan = false;
    memset(sServers, 0, sizeof(sServers));
    memset(&sOwn, 0, sizeof(sOwn));
    sCode[0] = 0;
}

void internet_exit(void) {
    sGiveUp = true;
    net_wait_background();
    sLooking = false;
    platform_internet_close();
}

enum PlatformInternet platform_internet_state(void) {
    uint32_t now = platform_milliseconds();

    if (sOpen && !sLookedUp && !sLooking) {
        sLooking = true;
        net_background(look_up);
    }
    if (sLookedUp && now - sChecked >= CHECK_EVERY) {
        bool online = net_online();
        sChecked = now;
        if (online && sNoNetwork) { // it is back: from the start
            platform_internet_close();
            platform_internet_open();
            return PLATFORM_INTERNET_ASKING;
        }
        sNoNetwork = !online;
        if (online)
            sHome = net_own_address();
    }
    if (sNoNetwork)
        return PLATFORM_INTERNET_NONE;
    maintain(now);
    receive(NULL, 0);
    update_code();
    if (sCode[0])
        return PLATFORM_INTERNET_READY;
    return now - sSince > NO_ANSWER ? PLATFORM_INTERNET_SILENT : PLATFORM_INTERNET_ASKING;
}

const char *platform_internet_code(void) { return sCode; }

bool platform_internet_hard(void) {
    return sServers[0].seen.ip && sServers[1].seen.ip && !same(sServers[0].seen, sServers[1].seen);
}

enum PlatformFriend platform_internet_friend(const char *code) {
    const char *first = sCode, *second = code, *p;
    struct Address a;
    uint8_t host;

    sFriend.ip = 0;
    if (!read_code(code, &a, &host))
        return PLATFORM_FRIEND_WRONG;
    if (!strcmp(code, sCode))
        return PLATFORM_FRIEND_OWN;
    snprintf(sFriendCode, sizeof(sFriendCode), "%s", code);
    sFriend = a;
    sFriendHost = host;
    if (strcmp(first, second) > 0) {
        first = code;
        second = sCode;
    }
    sKey = 2166136261u; // only the two consoles with these codes know it
    for (p = first; *p; p++)
        sKey = (sKey ^ (uint8_t)*p) * 16777619u;
    for (p = second; *p; p++)
        sKey = (sKey ^ (uint8_t)*p) * 16777619u;
    return PLATFORM_FRIEND_FINE;
}
