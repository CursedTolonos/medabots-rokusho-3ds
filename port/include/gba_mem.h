// The GBA's memory as ordinary buffers, and the services the game code calls instead of hardware.
// Seen by both the game sources and the port, so it only uses plain C types.
#ifndef GUARD_GBA_MEM_H
#define GUARD_GBA_MEM_H

#ifdef __cplusplus
extern "C" {
#endif

#define GBA_ROM_BASE 0x08000000u
#define GBA_ROM_SIZE 0x800000u
#define PORT_GUARD_SIZE 0x10000 // of the space behind each region that faults (PORT_GUARD_PAGES)

extern unsigned char gbaEwram[]; // 256 KiB
extern unsigned char gbaIwram[]; // 32 KiB
extern unsigned char gbaIo[];    // registers 0x04000000-0x040003FF
extern unsigned char gbaPltt[];  // 1 KiB: BG then OBJ palettes
extern unsigned char gbaVram[];  // 96 KiB
extern unsigned char gbaOam[];   // 1 KiB

// A GBA address stored in ROM data (0x02... to 0x07...) as a pointer into the buffers above; any other
// value comes back unchanged.
void *gba_translate(unsigned int address);

// An immediate DMA transfer (channels 0 and 3); control is the full 32-bit DMAxCNT value.
void port_dma_run(const void *src, void *dst, unsigned int control);

// HBlank DMA: after each visible scanline, copies the next `bytes` from src to the registers at dst.
void port_hdma_start(const void *src, void *dst, unsigned int bytes);
void port_hdma_stop(void);

// Direct Sound FIFO `channel` (0 = A, 1 = B) and the sound DMA that refills it.
void port_fifo_reset(int channel);
void port_fifo_push(int channel, const void *samples, int bytes);
void port_fifo_dma_start(int channel, const void *src);
void port_fifo_dma_stop(int channel);

#ifdef __cplusplus
}
#endif

#endif
