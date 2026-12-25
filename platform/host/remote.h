// Remote play through two named pipes, see remote.c.
#ifndef GUARD_REMOTE_H
#define GUARD_REMOTE_H

#include "port.h"

bool remote_open(const char *path);
bool remote_active(void);
bool remote_draws(void); // whether this frame's picture is wanted
void remote_frame(int frame, struct PortInput *input, void (*shot)(const char *name));

#endif
