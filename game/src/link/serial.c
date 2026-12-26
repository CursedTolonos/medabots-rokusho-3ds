// Serial link (link cable, multiplayer mode): per-frame packet send / receive. Used by the link battle / trade
// screens; AgbMain sends the packet every frame.
// PORT: there is no cable. port/src/link.c exchanges the packets with another console instead; this file gives the
// game the same functions and status bits as before.

#include "global.h"

#include "../../../port/src/link.h"

void serial_link_init(void) {
    u32 zero = 0;

    CpuSet(&zero, &gSioLink, CPU_SET_SRC_FIXED | CPU_SET_32BIT | 0x36);
}

void sio_start_transfers(void) {
    gSioLink.started = 1;
}

void serial_multiplayer_init(void) {
    link_close();
    gSioLink.started = 0;
}

u32 serial_link_init_and_status(u32 *recv) {
    gSioLink.recvOk = link_receive((void *)recv) ? 3 : 0;
    if (link_active()) {
        gSioLink.running = 1;
        gSioLink.isParent = link_player() == 0 ? 8 : 0;
        REG_SIOCNT = link_player() << 4; // where init_multiplayer_id reads it
    }
    gSioLink.connected |= gSioLink.recvOk;
    gSioLink.frame++;
    return gSioLink.recvOk | (gSioLink.isParent == 8 ? 0x80 : 0) | (gSioLink.connected << 8);
}

void serial_prepare_send_packet(u16 *packet) {
    link_send(packet);
}

void sio_vblank_start_frame(void) {
}

void serial_multiplayer_transfer_handler(void) {
}
