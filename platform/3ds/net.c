// The console's side of play over the internet: its Wi-Fi and sockets, for platform/net/internet.c.
#include <3ds.h>

#include <arpa/inet.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "../net/internet.h"
#include "link.h"

#define SOCKET_MEMORY 0x100000
#define ONLINE 3

static void *sMemory;
static Thread sThread;

bool net_online(void) {
    u32 status = 0, slot = AC_AP_TYPE_NONE;
    return (R_SUCCEEDED(ACU_GetStatus(&status)) && status == ONLINE) ||
           (R_SUCCEEDED(ACU_GetWifiStatus(&slot)) && slot != AC_AP_TYPE_NONE);
}

// Normally the console is online by itself. If it is not, ask for it like other games do.
static void get_online(void) {
    static acuConfig config; // the system reads it while it connects
    static Handle done;

    if (!done && R_FAILED(svcCreateEvent(&done, RESET_ONESHOT)))
        return;
    if (R_SUCCEEDED(ACU_CreateDefaultConfig(&config)) && R_SUCCEEDED(ACU_SetNetworkArea(&config, 2)) &&
        R_SUCCEEDED(ACU_SetAllowApType(&config, AC_AP_TYPE_SLOT1 | AC_AP_TYPE_SLOT2 | AC_AP_TYPE_SLOT3)) &&
        R_SUCCEEDED(ACU_SetRequestEulaVersion(&config)) && R_SUCCEEDED(ACU_ConnectAsync(&config, done)))
        svcWaitSynchronization(done, 10000000000LL);
}

bool net_begin(void) { // in the background, again and again until it works
    static int tries;
    Result result;

    if (R_FAILED(acInit()))
        return false;
    if (!net_online()) {
        if (++tries % 8 == 3)
            get_online();
        if (!net_online()) {
            acExit();
            return false;
        }
    }
    tries = 0;
    sMemory = memalign(0x1000, SOCKET_MEMORY);
    if (!sMemory || R_FAILED(result = socInit(sMemory, SOCKET_MEMORY))) {
        platform_log("internet: no sockets, %08lX", sMemory ? result : 0);
        free(sMemory);
        acExit();
        return false;
    }
    return true;
}

void net_end(void) {
    socExit();
    free(sMemory);
    sMemory = NULL;
    acExit();
}

void net_awake(bool awake) { link_keep_awake(awake); }
unsigned net_own_address(void) { return ntohl(gethostid()); }

unsigned net_random(void) {
    static u32 state;
    u64 tick = svcGetSystemTick();
    state = (state ^ (u32)tick ^ (u32)(tick >> 32)) * 2654435761u + 12345;
    return state ^ state >> 15;
}

const char *net_servers(void) {
#ifdef TEST_BUILD
    static char list[100];
    FILE *f = fopen("sdmc:/3ds/medabots-rokusho/test/servers.txt", "r");
    if (f) {
        if (fscanf(f, "%99s", list) != 1)
            list[0] = 0;
        fclose(f);
    }
    return list[0] ? list : NULL;
#else
    return NULL;
#endif
}

bool net_fixed_port(void) {
#ifdef TEST_BUILD
    return access("sdmc:/3ds/medabots-rokusho/test/anyport.txt", F_OK);
#else
    return true;
#endif
}

static void run_job(void *job) { ((void (*)(void))job)(); }

void net_background(void (*job)(void)) {
    s32 priority = 0x30;

    net_wait_background();
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    sThread = threadCreate(run_job, job, 0x8000, priority + 1, -2, false);
    if (!sThread)
        job();
}

void net_wait_background(void) {
    if (!sThread)
        return;
    threadJoin(sThread, U64_MAX);
    threadFree(sThread);
    sThread = NULL;
}
