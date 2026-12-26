// The graphics chip puts both screens together (struct PortTop and struct PortBottom in port.h).
#ifndef GUARD_GPU_H
#define GUARD_GPU_H

#include <stdbool.h>
#include <stdint.h>

#include "port.h"

bool gpu_start(void); // after gfxInit; false: the processor has to do it
void gpu_stop(void);
bool gpu_runs(void);
void gpu_wait(void); // until its last picture is ready; goes before gpu_draw
void gpu_draw(const struct PortTop *top, const struct PortBottom *bottom); // NULL for a screen that stays as it is
void gpu_finish(uint16_t *const shown[2]); // for tests: until these buffers are ready to be read

#endif
