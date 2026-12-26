#ifndef GUARD_3DS_LINK_H
#define GUARD_3DS_LINK_H

#include <stdbool.h>

bool link_wanted(void); // searching, or linked
void link_keep_awake(bool awake); // also while nobody is wanted
void link_exit(void);

#endif
