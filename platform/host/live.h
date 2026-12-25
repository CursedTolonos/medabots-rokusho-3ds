// Is the bottom screen up to date? See live.c.
#ifndef GUARD_LIVE_H
#define GUARD_LIVE_H

#include <stdbool.h>
#include <stdint.h>

bool live_draws(int frame); // whether the check needs this frame's picture
void live_frame(int frame, const uint16_t *bottom); // the picture is in the 3DS's order
void live_report(void);

#endif
