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

// The game's command setup hides Run for mode zero with no override.
// Keep the move picker restricted to that trainer command path.
.global eevee_trainer_mode
eevee_trainer_mode:
    sub w8, w0, #2
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldrb w10, [x22, #0xb]
    orr w10, w10, w0
    cmp w10, #0
    cset w10, eq
    str w10, [x9, #84]
    ldp x9, x10, [sp], #16
    b eevee_trainer_mode_resume

.global eevee_skill_tick
eevee_skill_tick:
    // This site follows the view's register-save prologue. Maintain its
    // incoming x0 and saved return address across the native decision call.
    stp x0, x1, [sp, #-64]!
    stp x9, x10, [sp, #16]
    stp x11, x12, [sp, #32]
    str x30, [sp, #48]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #32]
    cmp x19, x10
    b.ne 5f
    ldr w8, [x19, #0x29c]
    str w8, [x9, #44]
    ldr w10, [x19, #0x298]
    str w10, [x9, #88]
    add x10, x9, #80
    ldr w12, [x10]
    add w12, w12, #1
    stlr w12, [x10]
    cmp w8, #3
    b.ne 4f
    ldr w10, [x9, #84]
    cbz w10, 4f
    add x10, x9, #92
    ldar w10, [x10]
    cbz w10, 4f
    sub w10, w12, w10
    cmp w10, #6
    b.hi 4f
    bl eevee_hide_skill_layout
    add x10, x9, #96
    ldar x11, [x10]
    cbz x11, 5f
    str xzr, [x10]
    lsr x10, x11, #32
    ldr w12, [x9, #80]
    sub w10, w12, w10
    cmp w10, #4
    b.hi 5f
    sub w1, w11, #1
    ldr w10, [x9, #40]
    cmp w1, #4
    b.hs 5f
    cmp w1, w10
    b.hs 5f
    add x10, x19, #0x298
    ldrb w10, [x10, w1, uxtw]
    cbz w10, 5f
    // Read PP from the same packed move row that supplies the UI.
    add x10, x9, #52
    add x10, x10, w1, uxtw #3
    ldrb w10, [x10]
    cbz w10, 5f
    str x11, [sp, #56]
    bl eevee_restore_skill_layout
    mov x0, x19
    bl eevee_native_move_select
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x11, [sp, #56]
    add x9, x9, #120
    stlr x11, [x9]
    b 5f
4:
    bl eevee_restore_skill_layout
5:
    ldr w8, [x19, #0x29c]
    ldr x30, [sp, #48]
    ldp x11, x12, [sp, #32]
    ldp x9, x10, [sp, #16]
    ldp x0, x1, [sp], #64
    b eevee_skill_tick_resume

// Resolve the layout from the skill view's native layout list. Walk its pane
// hierarchy up to the verified RootPane; changing alpha leaves input intact.
// x9 is the mailbox and x19 is the exact skill view observed at setup.
eevee_hide_skill_layout:
    ldr x10, [x9, #104]
    cbnz x10, 3f
    ldr x10, [x19, #0x128]
    cbz x10, 2f
    ldr x10, [x10]
    cbz x10, 2f
    ldr x11, [x10, #0x228]
    cbz x11, 2f
    ldr x10, [x10, #0x220]
    cbz x10, 2f
    ldr x10, [x10, #8]
    cbz x10, 2f
    mov w12, #20
1:
    ldr x11, [x10, #0x18]
    cbz x11, 4f
    mov x10, x11
    subs w12, w12, #1
    b.ne 1b
2:
    ret
4:
    ldr x11, [x10, #0xb0]
    mov x12, #0x6f52
    movk x12, #0x746f, lsl #16
    movk x12, #0x6150, lsl #32
    movk x12, #0x656e, lsl #48
    cmp x11, x12
    b.ne 2b
    ldrb w11, [x10, #0x59]
    strb w11, [x9, #112]
    str x10, [x9, #104]
3:
    strb wzr, [x10, #0x59]
    ret

eevee_restore_skill_layout:
    ldr x10, [x9, #104]
    cbz x10, 1f
    ldrb w11, [x9, #112]
    strb w11, [x10, #0x59]
    str xzr, [x9, #104]
1:
    ret

// Restore before closing the menu, including a physical B press.
.global eevee_skill_close
eevee_skill_close:
    stp x9, x10, [sp, #-32]!
    stp x11, x30, [sp, #16]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #32]
    cmp x0, x10
    b.ne 1f
    bl eevee_restore_skill_layout
    str xzr, [x9, #32]
    str xzr, [x9, #96]
1:
    ldp x11, x30, [sp, #16]
    ldp x9, x10, [sp], #32
    str x21, [sp, #-0x30]!
    b eevee_skill_close_resume
