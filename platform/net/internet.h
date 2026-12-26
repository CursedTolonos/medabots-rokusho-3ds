// Play over the internet without a server of our own. Each console asks a public STUN server how it is seen from
// outside; that address, as 12 characters, is its code. The players tell each other their codes, and both consoles
// then send to each other at the same time, which opens the way through most home routers.
#ifndef GUARD_INTERNET_H
#define GUARD_INTERNET_H

#include <stdbool.h>

#include "port.h"

// For the platform's link.c, like the platform_link_ functions.
void internet_link_start(void);
void internet_link_stop(void);
enum PlatformLink internet_link_state(int *player);
void internet_link_send(const void *data, int size);
int internet_link_receive(void *data, int size);

// Given by the platform.
bool net_begin(void);                  // gets the network ready; false: there is none (yet)
void net_end(void);
bool net_online(void);                 // is it still there? Only between the two above
void net_awake(bool awake);            // the console must not sleep
unsigned net_own_address(void);        // on the home network, 0 if unknown; 192.168.1.2 = 0xC0A80102
void net_background(void (*job)(void)); // runs it once, next to the game if it can
void net_wait_background(void);        // until it has ended
void internet_exit(void);              // when the program ends
unsigned net_random(void);
bool net_fixed_port(void);             // false: the system chooses the own port, for tests
const char *net_servers(void);         // other STUN servers for tests: "host:port,host:port", or NULL

#endif
