// Link play over the 3DS's local wireless ("UDS"): two consoles near each other, no access point and no internet.
// A thread finds the other console. It looks for a network of this program and joins it; if there is none it opens
// one itself for some seconds, then looks again. The waiting times are random, so two consoles soon take turns.
// Play over the internet is in platform/net/internet.c; the platform_link_ functions at the end lead to one or the other.
#include <3ds.h>

#include <stdlib.h>
#include <string.h>

#include "../net/internet.h"
#include "link.h"
#include "port.h"

#define NETWORK_ID 0x0FA24E10 // the title's unique ID and one more byte
#define CHANNEL 1
#define SHARED_SIZE 0x3000
#define SCAN_SIZE 0x4000
#define STATUS_EVERY 100 // milliseconds

static const char sPassphrase[] = "medabots-rokusho-3ds link play";
static const char sTag[8] = "MRLINK2"; // changes with the datagrams of port/src/link.c

// wanted: what the game asks for; every start has a new number, so the thread notices when an old search is over.
static struct {
    volatile bool wanted, quit;
    volatile u32 number;
} sAsked;
static volatile enum { IDLE, SEARCHING, CONNECTED, LOST, UNAVAILABLE } sNow;
static volatile u32 sNowNumber; // the search that sNow belongs to
static int sPlayer;
static u16 sPartner; // its node
static u32 sStatusSeen;
static udsBindContext sBind;
static LightLock sLock; // sNow and everything that uses the connection
static LightEvent sWake;
static Thread sThread;
// For log.txt, since the last platform_link_start.
static struct {
    volatile unsigned scans, joins, opened, problems;
    const char *volatile where;
    volatile Result result;
} sTried;

u32 platform_milliseconds(void) { return svcGetSystemTick() / (u64)CPU_TICKS_PER_MSEC; }

static bool sFar, sFarWanted; // over the internet
static bool sKeepAwake;

// Leaving the game would break the link, and a sleeping console has no network.
static void set_allowed(void) {
    aptSetHomeAllowed(!link_wanted());
    aptSetSleepAllowed(!link_wanted() && !sKeepAwake);
}

void link_keep_awake(bool awake) {
    sKeepAwake = awake;
    set_allowed();
}

static bool still(u32 number) { return sAsked.wanted && !sAsked.quit && sAsked.number == number; }

// The other console's node number, 0 while there is none.
static u16 partner_node(void) {
    udsConnectionStatus status;
    int node;

    if (R_FAILED(udsGetConnectionStatus(&status)) || (status.status != 6 && status.status != 9)) // host, client
        return 0;
    for (node = 1; node <= UDS_MAXNODES; node++)
        if ((status.node_bitmask >> (node - 1) & 1) && node != status.cur_NetworkNodeID)
            return node;
    return 0;
}

static Result check(Result result, const char *where) {
    if (R_FAILED(result)) {
        sTried.problems++;
        sTried.where = where;
        sTried.result = result;
    }
    return result;
}

static void set_state(int state, u32 number) {
    LightLock_Lock(&sLock);
    sNow = state;
    sNowNumber = number;
    LightLock_Unlock(&sLock);
}

static void connected(int player, u16 node, u32 number) {
    LightLock_Lock(&sLock);
    sPlayer = player;
    sPartner = node;
    sStatusSeen = platform_milliseconds();
    sNow = CONNECTED;
    sNowNumber = number;
    LightLock_Unlock(&sLock);
}

static void leave(bool host) {
    if (host)
        udsDestroyNetwork();
    else
        udsDisconnectNetwork();
    udsUnbind(&sBind);
}

// Joins the first network of this program that has room.
static Result join(void *buffer, bool *joined) {
    udsNetworkScanInfo *found = NULL;
    size_t count = 0, i, size;
    char tag[sizeof(sTag)];
    Result result;

    *joined = false;
    memset(buffer, 0, SCAN_SIZE);
    result = check(udsScanBeacons(buffer, SCAN_SIZE, &found, &count, NETWORK_ID, 0, NULL, false), "scan");
    sTried.scans++;
    if (R_FAILED(result))
        return result;
    for (i = 0; i < count && !*joined; i++) {
        const udsNetworkStruct *network = &found[i].network;
        if (network->total_nodes >= 2 || R_FAILED(udsGetNetworkStructApplicationData(network, tag, sizeof(tag), &size)) ||
            size != sizeof(tag) || memcmp(tag, sTag, sizeof(tag)))
            continue;
        sTried.joins++;
        *joined = R_SUCCEEDED(check(udsConnectNetwork(network, sPassphrase, sizeof(sPassphrase), &sBind,
                                                      UDS_BROADCAST_NETWORKNODEID, UDSCONTYPE_Client, CHANNEL,
                                                      UDS_DEFAULT_RECVBUFSIZE), "join"));
    }
    free(found);
    return 0;
}

static Result open_network(void) {
    udsNetworkStruct network;
    Result result;

    udsGenerateDefaultNetworkStruct(&network, NETWORK_ID, 0, 2);
    result = check(udsCreateNetwork(&network, sPassphrase, sizeof(sPassphrase), &sBind, CHANNEL,
                                    UDS_DEFAULT_RECVBUFSIZE), "open");
    if (R_FAILED(result))
        return result;
    sTried.opened++;
    result = check(udsSetApplicationData(sTag, sizeof(sTag)), "tag");
    if (R_FAILED(result))
        leave(true);
    return result;
}

static void search(void *buffer, u32 number) {
    int failures = 0, wait;
    bool host = false, joined = false;
    u16 node = 0;

    // The other nodes of a network get to see a name; it need not be the one from the console's settings.
    if (R_FAILED(check(udsInit(SHARED_SIZE, "Medabots"), "start"))) {
        set_state(UNAVAILABLE, number);
        return;
    }
    while (still(number) && !node && failures < 8) {
        if (R_FAILED(join(buffer, &joined))) {
            failures++;
            svcSleepThread(100000000);
            continue;
        }
        if (joined) {
            for (wait = 0; wait < 20 && !(node = partner_node()); wait++)
                svcSleepThread(50000000);
            if (!node)
                leave(false);
            continue;
        }
        if (!still(number))
            break;
        if (R_FAILED(open_network())) {
            failures++;
            svcSleepThread(100000000);
            continue;
        }
        failures = 0;
        // 2 to 10 seconds. A narrower range lets both open and close at the same time, again and again.
        for (wait = 40 + svcGetSystemTick() / 256 % 160; wait > 0 && still(number) && !(node = partner_node()); wait--)
            svcSleepThread(50000000);
        if (node) {
            host = true;
            udsSetNewConnectionsBlocked(true, true, false);
        } else {
            leave(true);
        }
    }
    if (node) {
        connected(host ? 0 : 1, node, number);
        while (still(number))
            LightEvent_Wait(&sWake);
        LightLock_Lock(&sLock);
        sNow = IDLE;
        LightLock_Unlock(&sLock);
        svcSleepThread(30000000); // the last packets are on their way
        leave(host);
    } else if (still(number)) {
        set_state(UNAVAILABLE, number);
    }
    udsExit();
}

static void link_main(void *arg) {
    void *buffer = malloc(SCAN_SIZE);
    u32 done = 0;

    (void)arg;
    while (!sAsked.quit) {
        u32 number = sAsked.number;
        if (sAsked.wanted && number != done) {
            done = number;
            if (buffer)
                search(buffer, number);
            else
                set_state(UNAVAILABLE, number);
        } else {
            LightEvent_Wait(&sWake);
        }
    }
    free(buffer);
}

static void near_start(void) {
    s32 priority = 0x30;

    if (!sThread) {
        LightLock_Init(&sLock);
        LightEvent_Init(&sWake, RESET_ONESHOT);
        svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
        sThread = threadCreate(link_main, NULL, 0x4000, priority + 1, -2, false);
    }
    memset((void *)&sTried, 0, sizeof(sTried));
    sAsked.number++;
    sAsked.wanted = true;
    if (sThread)
        LightEvent_Signal(&sWake);
}

static void near_stop(void) {
    if (!sAsked.wanted)
        return;
    sAsked.wanted = false;
    if (sThread)
        LightEvent_Signal(&sWake);
    platform_log("wireless: %u scans, %u joins, %u own networks, %u problems%s%s %08lX", sTried.scans, sTried.joins,
                 sTried.opened, sTried.problems, sTried.where ? ", the last one: " : "", sTried.where ? sTried.where : "",
                 sTried.result);
}

void link_exit(void) {
    platform_link_stop();
    internet_exit();
    if (!sThread)
        return;
    sAsked.quit = true;
    LightEvent_Signal(&sWake);
    threadJoin(sThread, U64_MAX);
    threadFree(sThread);
    sThread = NULL;
}

bool link_wanted(void) { return sAsked.wanted || sFarWanted; }

static enum PlatformLink near_state(int *player) {
    u32 now;
    enum PlatformLink state = PLATFORM_LINK_SEARCHING;

    if (!sThread)
        return PLATFORM_LINK_UNAVAILABLE;
    LightLock_Lock(&sLock);
    now = platform_milliseconds();
    if (sAsked.wanted && sNowNumber == sAsked.number) {
        if (sNow == CONNECTED && now - sStatusSeen >= STATUS_EVERY) {
            sStatusSeen = now;
            if (!partner_node())
                sNow = LOST;
        }
        if (sNow == CONNECTED) {
            *player = sPlayer;
            state = PLATFORM_LINK_CONNECTED;
        } else if (sNow == LOST) {
            state = PLATFORM_LINK_LOST;
        } else if (sNow == UNAVAILABLE) {
            state = PLATFORM_LINK_UNAVAILABLE;
        }
    }
    LightLock_Unlock(&sLock);
    return state;
}

#ifdef TEST_BUILD
static unsigned sSentCount, sFailedCount, sReceivedCount;
void test_log(const char *format, ...);
void test_link_report(void) {
    test_log("wireless: %u datagrams sent, %u refused, %u received\n", sSentCount, sFailedCount, sReceivedCount);
}
#define COUNT(n) (n)++
#else
#define COUNT(n) (void)0
#endif

static bool usable(void) { return sNow == CONNECTED && sNowNumber == sAsked.number; }

static void near_send(const void *data, int size) {
    if (!sThread)
        return;
    LightLock_Lock(&sLock);
    if (usable()) { // whatever goes wrong here counts as a lost datagram
        COUNT(sSentCount);
        if (R_FAILED(udsSendTo(sPartner, CHANNEL, UDS_SENDFLAG_Default, data, size)))
            COUNT(sFailedCount);
    }
    LightLock_Unlock(&sLock);
}

static int near_receive(void *data, int size) {
    static u32 frame[UDS_DATAFRAME_MAXSIZE / 4 + 1];
    size_t got = 0;
    u16 from = 0;

    if (!sThread)
        return 0;
    LightLock_Lock(&sLock);
    if (!usable() || R_FAILED(udsPullPacket(&sBind, frame, sizeof(frame), &got, &from)))
        got = 0;
    LightLock_Unlock(&sLock);
    if (!got)
        return 0;
    COUNT(sReceivedCount);
    if ((int)got > size) // not one of ours; link.c drops it
        got = 1;
    memcpy(data, frame, got);
    return got;
}

// ---- Nearby or over the internet ------------------------------------------------------------------------------------

void platform_link_start(enum LinkWay way) {
    sFar = way == LINK_INTERNET;
    if (sFar) {
        sFarWanted = true;
        internet_link_start();
    } else {
        near_start();
    }
    set_allowed();
}

void platform_link_stop(void) {
    near_stop();
    if (sFarWanted)
        internet_link_stop();
    sFarWanted = false;
    set_allowed();
}

enum PlatformLink platform_link_state(int *player) { return sFar ? internet_link_state(player) : near_state(player); }

void platform_link_send(const void *data, int size) {
    if (sFar)
        internet_link_send(data, size);
    else
        near_send(data, size);
}

int platform_link_receive(void *data, int size) {
    return sFar ? internet_link_receive(data, size) : near_receive(data, size);
}
