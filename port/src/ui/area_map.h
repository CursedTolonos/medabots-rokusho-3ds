// The live map of the current area, drawn from the field's background layers at half size.
#ifndef GUARD_UI_AREA_MAP_H
#define GUARD_UI_AREA_MAP_H

#include <stdint.h>

#define AREA_MAP_SIZE 256

extern uint16_t gAreaMap[AREA_MAP_SIZE * AREA_MAP_SIZE];
extern int gAreaMapW, gAreaMapH; // the part of it the area covers

void area_map_build(void); // call while the field's graphics are in VRAM

#endif
