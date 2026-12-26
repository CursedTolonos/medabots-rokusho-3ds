#ifndef GUARD_HOST_LINK_H
#define GUARD_HOST_LINK_H

#include <stdbool.h>
#include <stdint.h>

void link_option(const char *text); // OWN,OTHER,PLAYER
bool link_pace(bool linked);

extern struct LinkCounts {
    unsigned sent, lost, refused, waits;
    unsigned frames; // paced ones, and when they began and ended in microseconds
    uint64_t began, ended;
} gLinkCounts;

#endif
