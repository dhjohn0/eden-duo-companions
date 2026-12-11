// SPDX-License-Identifier: GPL-3.0-or-later
// Battle command view update. The original code consumes a {type, id} event
// at view+0x270. Submit only on a ready frame with no native event waiting.
.text
.global eevee_command_probe
eevee_command_probe:
    ldr w8, [x19, #0x270]
    stp x9, x10, [sp, #-32]!
    stp x11, x12, [sp, #16]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    add x10, x9, #8
    ldar x11, [x10]
    cbz x11, 1f
    str xzr, [x10]
1:
    cbnz w8, 2f
    ldr x12, [x19, #0x268]
    cbz x12, 2f
    ldr w12, [x12, #8]
    cmp w12, #0x40
    b.ne 2f
    ldr w12, [x9]
    add w12, w12, #1
    stlr w12, [x9]
    lsr x10, x11, #32
    sub w12, w12, w10
    cmp w12, #4
    b.hi 2f
    sub w10, w11, #1
    cmp w10, #2
    b.hi 2f
    mov w8, #1
    orr x12, x8, x11, lsl #32
    str x12, [x19, #0x270]
    add x9, x9, #16
    stlr x11, [x9]
2:
    ldp x11, x12, [sp, #16]
    ldp x9, x10, [sp], #32
    b eevee_command_resume

// The skill view passes its live battle combatant to the move-count accessor.
// Capture the four current move records while the native object is alive.
.global eevee_skill_snapshot
eevee_skill_snapshot:
    mov x0, x23
    stp x9, x10, [sp, #-32]!
    stp x11, x12, [sp, #16]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    str x19, [x9, #32]
    ldrb w10, [x23, #0x2e0]
    str w10, [x9, #40]
    add x10, x23, #0x294
    add x11, x9, #48
    mov w12, #4
1:
    ldr x9, [x10], #20
    str x9, [x11], #8
    subs w12, w12, #1
    b.ne 1b
    ldp x11, x12, [sp, #16]
    ldp x9, x10, [sp], #32
    b eevee_skill_snapshot_resume

.global eevee_skill_tick
eevee_skill_tick:
    ldr w8, [x19, #0x29c]
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #32]
    cmp x19, x10
    b.ne 2f
    str w8, [x9, #44]
    add x9, x9, #80
    ldr w10, [x9]
    add w10, w10, #1
    stlr w10, [x9]
2:
    ldp x9, x10, [sp], #16
    b eevee_skill_tick_resume
