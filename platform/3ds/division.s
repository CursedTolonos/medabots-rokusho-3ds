@ The GBA's division routines return 0 when dividing by zero, and the game relies on it. The compiler's own
@ routines do not promise that, so the game's objects are linked to these (see the Makefile).
    .arch armv6k
    .arm
    .text

    .macro checked name, routine
    .global \name
    .type \name, %function
\name:
    cmp r1, #0
    bne \routine
    mov r0, #0
    mov r1, #0
    bx lr
    .size \name, . - \name
    .endm

    checked port_idiv, __aeabi_idiv
    checked port_uidiv, __aeabi_uidiv
    checked port_idivmod, __aeabi_idivmod
    checked port_uidivmod, __aeabi_uidivmod
