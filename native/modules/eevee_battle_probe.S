// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on the game thread at the native command-event read.
// x0 is the native event pointer. The replaced instruction loads its type into w8.
.text
.global eevee_command_probe
eevee_command_probe:
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr w10, [x9, #4]
    add w10, w10, #1
    str w10, [x9, #4]
    ldr w8, [x0]
    cbnz w8, 1f
    ldr w10, [x9]
    add w10, w10, #1
    stlr w10, [x9]
1:
    ldp x9, x10, [sp], #16
    b eevee_command_resume
