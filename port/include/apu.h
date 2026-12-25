// The sound unit's hooks for the game's sound DMA interrupts (FIFO A, FIFO B).
#ifndef GUARD_APU_H
#define GUARD_APU_H

extern void (*const gApuFifoIrq[2])(void);

#endif
