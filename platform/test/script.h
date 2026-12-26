// Plays a script of button presses and taps, for the test builds.
#ifndef GUARD_SCRIPT_H
#define GUARD_SCRIPT_H

#include "port.h"

bool script_load(const char *path);
// Does what the script says for this frame; shot is called for each picture it asks for.
void script_frame(int frame, struct PortInput *input, void (*shot)(const char *name));
bool test_link_over(void); // the plan of a "link" line is done
// A running checksum of all sound samples so far.
unsigned script_sound(const int16_t *samples, int frames);

// A line in the test's log; each test build has its own.
void test_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
