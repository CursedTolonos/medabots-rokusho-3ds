// Speed test (make -C platform/3ds SPEED=1): how long the parts of a frame take. Other builds have nothing of it.
#ifndef GUARD_SPEED_H
#define GUARD_SPEED_H

#include <stdint.h>

enum SpeedPart {
    // in every frame
    SPEED_GAME,  // the game's own code
    SPEED_MUSIC, // its VBlank handler with the music driver
    SPEED_SOUND, // the GBA's sound chip
    // only in frames whose picture is drawn
    SPEED_PICTURE,      // the GBA's picture
    SPEED_ENLARGE,      // to the size of the top screen
    SPEED_MENU_ENLARGE, // to the size of the bottom screen, in menus
    SPEED_BOTTOM,       // the bottom screen's own parts
    SPEED_BOTTOM_COPY,  // into the display's order
    SPEED_SHOW,         // handed to the display
    SPEED_PARTS
};

#ifdef SPEED_TEST
uint64_t speed_now(void);
void speed_add(enum SpeedPart part, uint64_t since);
void speed_scene(int layout);
#define TIMED(part, work)                                                                                              \
    do {                                                                                                               \
        uint64_t since_ = speed_now();                                                                                 \
        work;                                                                                                          \
        speed_add(part, since_);                                                                                       \
    } while (0)
#else
#define TIMED(part, work)                                                                                              \
    do {                                                                                                               \
        work;                                                                                                          \
    } while (0)
#endif

#endif
