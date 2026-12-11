// SPDX-License-Identifier: GPL-3.0-or-later
// Observe the native command gate before its branch. Preserve the original load
// into w9 and all live registers; only the reserved mailbox receives writes.
.text
.global eevee_command_probe
eevee_command_probe:
    ldr w9, [x8, #0x258]
    stp x10, x11, [sp, #-16]!
    adrp x10, eevee_mailbox
    add x10, x10, :lo12:eevee_mailbox
    str w9, [x10, #8]
    ldr w11, [x10, #4]
    add w11, w11, #1
    str w11, [x10, #4]
    cbnz w9, 1f
    ldr w11, [x10]
    add w11, w11, #1
    stlr w11, [x10]
1:
    ldp x10, x11, [sp], #16
    b eevee_command_resume
