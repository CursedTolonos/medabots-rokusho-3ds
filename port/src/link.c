// Link play. On the GBA both games exchanged one packet of 4 bytes per frame over the cable, and the link menu, the
// trades and the Robattles count on it: some packets are sent for a single frame. Wireless loses packets, so here a
// frame only starts when the other console's packet from DELAY frames before has arrived, and every datagram repeats
// what the other console has not confirmed yet. Both games therefore see the same packets in the same frame.
// Over the internet DELAY depends on how long a datagram takes; the console of player 0 measures that and decides.
#include <stddef.h>
#include <string.h>

#include "link.h"
#include "port.h"

#define DELAY 3          // frames; the cable took 2. The game's own link code copes with 8, but not with 12
#define DELAY_FAR 5
#define DELAY_FARTHEST 8
#define KEPT 64          // own and received packets that are remembered, a power of 2
#define WORDS 24         // the most packets in one datagram
#define RESEND 8         // milliseconds
#define RESEND_FAR 20
#define HELLO_EVERY 50
#define HELLO_LIMIT 4000 // connected, but the other game does not answer: look again
#define HELLO_LIMIT_FAR 9000
#define SAMPLES 24
#define MEASURE 700      // for so long, and at least this many answers
#define MEASURE_MIN 12
#define LOST_AFTER 5000
#define CLOSE_LIMIT 400

struct Datagram {
    char magic[4];
    uint32_t from, to; // the two games' session numbers; to = 0 until the other one is known
    uint32_t first;    // number of words[0]
    uint32_t wanted;   // the first packet the sender still lacks
    uint16_t count;
    uint8_t bye;       // the sender leaves after these packets
    uint8_t delay;     // 0 until it is decided
    uint32_t time;     // the sender's clock
    uint32_t answered; // the receiver's clock: its last `time` plus what has passed since; 0 if there was none
    uint32_t words[WORDS];
};
#define HEAD ((int)offsetof(struct Datagram, words))

static const char sMagic[4] = {'M', 'R', 'L', '2'};
static enum { OFF, ASK, SEARCH, ACTIVE, LOST } sState;
static enum LinkStage sStage;
static enum LinkWay sWay;
static int sPlayer;
static uint32_t sSession, sPartner;
static uint32_t sOwn[KEPT], sTheirs[KEPT];
static uint32_t sSent;     // own packets so far
static uint32_t sReceived; // packets of the other console, without gaps
static uint32_t sWanted;   // the first own packet the other console lacks
static uint32_t sTurn;     // frames received
static uint32_t sHelloSince, sHelloSent;
static bool sGreeting, sBye, sAnswered, sUnavailable;
// For log.txt: when the search began, the frames that waited for longer than a frame lasts, and the longest wait.
static uint32_t sSearchSince, sLate, sLongest;
static const char *sEnd;
static uint32_t sDelay;                     // in frames, 0 until it is decided
static uint32_t sTheirDelay;
static bool sTimed;
static uint32_t sTheirTime, sTheirTimeAt;   // the last `time` and when it came, if sTimed
static uint32_t sTrips[SAMPLES], sTripCount; // milliseconds there and back

static void send(bool bye) {
    struct Datagram d;
    uint32_t i;

    memcpy(d.magic, sMagic, 4);
    d.from = sSession;
    d.to = sPartner;
    d.first = sWanted;
    d.wanted = sReceived;
    d.count = sSent - sWanted < WORDS ? sSent - sWanted : WORDS;
    d.bye = bye;
    d.delay = sDelay;
    d.time = platform_milliseconds();
    d.answered = sTimed ? sTheirTime + (d.time - sTheirTimeAt) : 0;
    for (i = 0; i < d.count; i++)
        d.words[i] = sOwn[(d.first + i) % KEPT];
    platform_link_send(&d, HEAD + d.count * 4);
}

static void read_datagrams(void) {
    struct Datagram d;
    uint32_t i;
    int size;

    while ((size = platform_link_receive(&d, sizeof(d))) > 0) {
        if (size < HEAD || memcmp(d.magic, sMagic, 4) || d.count > WORDS || size != HEAD + d.count * 4 || !d.from)
            continue;
        if (d.to && d.to != sSession) // from an earlier session
            continue;
        if (d.delay > DELAY_FARTHEST)
            continue;
        if (sState == SEARCH && !sAnswered)
            sPartner = d.from;
        if (d.from != sPartner)
            continue;
        sAnswered |= d.to == sSession;
        sTheirDelay = d.delay;
        sTheirTime = d.time;
        sTheirTimeAt = platform_milliseconds();
        sTimed = true;
        if (d.to == sSession && d.answered && sState == SEARCH) {
            int32_t trip = sTheirTimeAt - d.answered;
            sTrips[sTripCount++ % SAMPLES] = trip > 0 ? trip : 0; // less than 0 if the clocks don't run at the same speed
        }
        for (i = 0; i < d.count; i++)
            if (d.first + i == sReceived && (int32_t)(sReceived - sTurn) < KEPT / 2)
                sTheirs[sReceived++ % KEPT] = d.words[i];
        if (d.wanted - sWanted <= sSent - sWanted)
            sWanted = d.wanted;
        sBye |= d.bye && sReceived >= d.first + d.count;
    }
}

static void search(void) {
    sState = SEARCH;
    sSession = platform_milliseconds() * 2654435761u | 1;
    sPartner = sSent = sReceived = sWanted = sTurn = 0;
    sGreeting = sBye = sAnswered = sUnavailable = sTimed = false;
    sDelay = sTheirDelay = sTripCount = 0;
    platform_link_start(sWay);
}

// Player 0: how many frames later the packets are used. Most of them have to be there by then.
static void decide_delay(uint32_t greeted) {
    uint32_t sorted[SAMPLES], count = sTripCount < SAMPLES ? sTripCount : SAMPLES, trip, i, k;

    if (sWay == LINK_NEARBY) {
        sDelay = DELAY;
        return;
    }
    if (greeted < MEASURE || (count < MEASURE_MIN && greeted < HELLO_LIMIT_FAR / 2) || !count)
        return;
    for (i = 0; i < count; i++) {
        for (k = i; k && sorted[k - 1] > sTrips[i]; k--)
            sorted[k] = sorted[k - 1];
        sorted[k] = sTrips[i];
    }
    trip = sorted[count * 9 / 10];
    sDelay = trip <= 70 ? DELAY : trip <= 120 ? DELAY_FAR : DELAY_FARTHEST;
}

static void ask(enum LinkStage stage) {
    if (sState == SEARCH)
        platform_link_stop();
    sState = ASK;
    sStage = stage;
}

static void look(void) {
    sStage = LINK_STAGE_LOOKING;
    sSearchSince = platform_milliseconds();
    search();
}

void link_choose(enum LinkWay way) {
    sWay = way;
    if (way == LINK_NEARBY) {
        platform_internet_close(); // the wireless can only do one of both
        look();
    } else {
        platform_internet_open();
        ask(LINK_STAGE_CODES);
    }
}

void link_choose_again(void) {
    platform_internet_rest();
    ask(LINK_STAGE_WAY);
}

void link_connect(void) { look(); }

enum LinkSearch link_search(void) {
    uint32_t now = platform_milliseconds();

    switch (sState) {
    case OFF:
        ask(LINK_STAGE_WAY);
        return LINK_SEARCHING;
    case ASK:
        return LINK_SEARCHING;
    case SEARCH:
        break;
    case ACTIVE:
        return LINK_READY;
    case LOST:
        link_close();
        return LINK_FAILED;
    }
    switch (platform_link_state(&sPlayer)) {
    case PLATFORM_LINK_UNAVAILABLE:
        platform_link_stop();
        platform_internet_rest();
        sState = OFF;
        sUnavailable = true;
        return LINK_FAILED;
    case PLATFORM_LINK_SEARCHING:
        sGreeting = false;
        return LINK_SEARCHING;
    case PLATFORM_LINK_CONNECTED:
        break;
    case PLATFORM_LINK_LOST: // the other console was about to stop
        platform_log("link: connected, but it broke off");
        platform_link_stop();
        search();
        return LINK_SEARCHING;
    }
    if (!sGreeting) {
        sGreeting = true;
        sHelloSince = now;
        sHelloSent = now - HELLO_EVERY;
    }
    read_datagrams();
    if (sBye || now - sHelloSince > (sWay == LINK_NEARBY ? HELLO_LIMIT : HELLO_LIMIT_FAR)) {
        platform_log("link: connected, but %s", sBye ? "the other game left" : "the other game does not answer");
        platform_link_stop();
        search();
        return LINK_SEARCHING;
    }
    if (now - sHelloSent >= HELLO_EVERY || sAnswered) {
        sHelloSent = now;
        send(false);
    }
    if (!sAnswered)
        return LINK_SEARCHING;
    if (sPlayer == 0 && !sDelay)
        decide_delay(now - sHelloSince);
    else if (sPlayer != 0 && sTheirDelay)
        sDelay = sTheirDelay;
    if (!sDelay || (sPlayer == 0 && sTheirDelay != sDelay))
        return LINK_SEARCHING;
    sState = ACTIVE;
    sStage = LINK_STAGE_NONE;
    sLate = sLongest = 0;
    sEnd = NULL;
    platform_log("link: found the other console %s after %u ms, player %d, %u ms there and back, %u frames later",
                 sWay == LINK_NEARBY ? "nearby" : "over the internet", (unsigned)(now - sSearchSince), sPlayer + 1,
                 sTripCount ? (unsigned)sTrips[(sTripCount - 1) % SAMPLES] : 0, (unsigned)sDelay);
    return LINK_READY;
}

enum LinkStage link_stage(void) { return sState == ASK || sState == SEARCH ? sStage : LINK_STAGE_NONE; }
enum LinkWay link_way(void) { return sWay; }
unsigned link_looking(void) { return platform_milliseconds() - sSearchSince; }
int link_player(void) { return sPlayer; }
bool link_active(void) { return sState == ACTIVE; }
bool link_unavailable(void) { return sUnavailable; }

void link_send(const void *packet) {
    if (sState != ACTIVE)
        return;
    memcpy(&sOwn[sSent++ % KEPT], packet, 4);
    send(false);
}

static bool wait_for(uint32_t number) {
    uint32_t start = platform_milliseconds(), sent = start, now;

    read_datagrams();
    while (sReceived <= number) {
        now = platform_milliseconds();
        if (sBye || now - start > LOST_AFTER)
            return false;
        if (platform_link_state(&sPlayer) != PLATFORM_LINK_CONNECTED) {
            sEnd = "the connection is gone";
            return false;
        }
        if (now - sent >= (sWay == LINK_NEARBY ? RESEND : RESEND_FAR)) {
            sent = now;
            send(false);
        }
        if (!platform_link_wait())
            port_quit();
        read_datagrams();
    }
    now = platform_milliseconds() - start;
    sLate += now > 16;
    if (now > sLongest)
        sLongest = now;
    return true;
}

bool link_receive(uint32_t *recv) {
    uint32_t number;

    if (sState != ACTIVE)
        return false;
    if (++sTurn < sDelay)
        return false;
    number = sTurn - sDelay;
    if (!wait_for(number)) {
        if (!sEnd)
            sEnd = sBye ? "the other game ended it" : "no answer";
        link_close();
        sState = LOST;
        recv[0] = recv[1] = 0;
        return false;
    }
    recv[sPlayer] = sOwn[number % KEPT];
    recv[sPlayer ^ 1] = sTheirs[number % KEPT];
    return true;
}

void link_refuse(void) {
    if (sState != ACTIVE)
        return;
    sEnd = "the other game sent something impossible";
    link_close();
    sState = LOST;
}

void link_close(void) {
    uint32_t start = platform_milliseconds(), sent = start - RESEND, now;

    // The other game may need the last packets before it closes the link as well.
    while (sState == ACTIVE && !sBye && (now = platform_milliseconds()) - start < CLOSE_LIMIT) {
        if (platform_link_state(&sPlayer) != PLATFORM_LINK_CONNECTED)
            break;
        if (now - sent >= RESEND) {
            sent = now;
            send(true);
        }
        platform_link_wait();
        read_datagrams();
    }
    if (sState == ACTIVE) {
        send(true);
        platform_log("link: over after %u frames, %s; %u frames waited more than 16 ms, the longest %u ms",
                     (unsigned)sTurn, sEnd ? sEnd : "this game ended it", (unsigned)sLate, (unsigned)sLongest);
    }
    if (sState == SEARCH || sState == ACTIVE)
        platform_link_stop();
    if (sState != OFF)
        platform_internet_rest();
    sState = OFF;
}
