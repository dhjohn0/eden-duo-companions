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
    and w12, w11, #0xffffff00
    cmp w12, #0x100
    b.eq 3f
    cmp w12, #0x500
    b.eq 3f
    cmp w12, #0x600
    b.eq 3f
    cmp w12, #0x800
    b.ne 1f
3:
    str xzr, [x10]
1:
    cbnz w8, 2f
    ldr x12, [x19, #0x268]
    cbz x12, 2f
    ldr w12, [x12, #8]
    cmp w12, #0x40
    b.ne 2f
    ldr w12, [x9, #84]
    cmp w12, #1
    b.ne .Lkeep_switch_reservation
    str wzr, [x9, #4088]
.Lkeep_switch_reservation:
    ldr w12, [x9]
    add w12, w12, #1
    stlr w12, [x9]
    mov w12, #1
    str w12, [x9, #188]
    ldr w12, [x9]
    lsr x10, x11, #32
    sub w12, w12, w10
    cmp w12, #4
    b.hi 2f
    and w10, w11, #0xffffff00
    cmp w10, #0x500
    b.eq 4f
    cmp w10, #0x600
    b.eq 5f
    cmp w10, #0x800
    b.eq .Lqueue_battle_item
    sub w10, w11, #0x101
    cmp w10, #2
    b.hi 2f
    mov w8, #1
    and w12, w11, #0xff
    orr x12, x8, x12, lsl #32
    str x12, [x19, #0x270]
    add x10, x9, #16
    stlr x11, [x10]
    b 2f
4:
    ldr w10, [x9, #84]
    cbz w10, 2f
    sub w10, w11, #0x501
    cmp w10, #3
    b.hi 2f
    // Dispatch the Fight command. Its setup hook consumes the queued move
    // before creating the native move frame.
    str x11, [x9, #232]
    mov x12, #1
    b 6f
5:
    ldr w10, [x9, #84]
    cbz w10, 2f
    sub w10, w11, #0x601
    cmp w10, #5
    b.hi 2f
    str x11, [x9, #240]
    mov x12, #2
    b 6f
.Lqueue_battle_item:
    ldr w10, [x9, #84]
    cbz w10, 2f
    and w10, w11, #0xff
    cmp w10, #0xff
    b.eq .Ldispatch_battle_item
    cmp w10, #5
    b.hi 2f
.Ldispatch_battle_item:
    str x11, [x9, #3696]
    mov x12, #3
6:
    mov w8, #1
    orr x12, x8, x12, lsl #32
    str x12, [x19, #0x270]
2:
    // Publish the command view's current readiness, including the frame
    // in which a command has just been accepted.
    mov w10, wzr
    ldr w11, [x19, #0x270]
    cbnz w11, 7f
    ldr x11, [x19, #0x268]
    cbz x11, 7f
    ldr w11, [x11, #8]
    eor w11, w11, #0x40
    cbnz w11, 7f
    mov w10, #1
7:
    str w10, [x9, #508]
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

// In trainer mode the command view's Back flag identifies the second
// command in a solo double battle. Encode the active position plus one.
// The target view publishes the same eligible slots as its native touch grid.
// The native target portrait builder has already resolved this slot's battler.
.global eevee_target_card
eevee_target_card:
    add x8, sp, #8
    cbz x0, .Ltarget_card_resume
    cmp w22, #4
    b.hs .Ltarget_card_resume
    stp x9, x10, [sp, #-32]!
    str x11, [sp, #16]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    add x9, x9, #3952
    add x9, x9, w22, uxtw #4
    ldrh w10, [x0, #0x78]
    ldr w11, [x0, #0x7c]
    orr x10, x10, x11, lsl #32
    ldr w11, [x0, #0x70]
    stp x10, x11, [x9]
    ldr x11, [sp, #16]
    ldp x9, x10, [sp], #32
.Ltarget_card_resume:
    b eevee_target_card_resume

// Complete the native target task before it obtains or opens its view.
.global eevee_direct_target
eevee_direct_target:
    ldr x0, [x20, #0x30]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr w10, [x9, #4076]
    cbz w10, .Ldirect_target_resume
    str wzr, [x9, #4076]
    ldr x11, [x20, #0x28]
    cbz x11, .Ldirect_target_resume
    ldr w12, [x11, #0xc]
    cmp w12, w10, uxth
    b.ne .Ldirect_target_resume
    ldrb w12, [x11, #9]
    ubfx w13, w10, #16, #8
    cmp w12, w13
    b.ne .Ldirect_target_resume
    lsr w12, w10, #24
    sub w12, w12, #1
    cmp w12, #3
    b.hi .Ldirect_target_resume
    str w12, [sp, #0xc]
    str xzr, [sp, #0x18]
    str w10, [x9, #4080]
    b eevee_direct_target_complete
.Ldirect_target_resume:
    b eevee_direct_target_resume

.global eevee_target_tick
eevee_target_tick:
    ldrb w8, [x19, #0x2a8]
    stp x9, x10, [sp, #-48]!
    stp x11, x12, [sp, #16]
    stp x13, x14, [sp, #32]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    str wzr, [x9, #3940]
    cmp w8, #4
    b.ne .Ltarget_resume
    ldr w10, [x19, #0x284]
    cbnz w10, .Ltarget_resume
    ldr x10, [x19, #0x268]
    cbz x10, .Ltarget_resume
    ldr w11, [x10, #8]
    sub w11, w11, #0x40
    cmp w11, #1
    b.hi .Ltarget_resume
    ldrb w11, [x19, #0x298]
    cmp w11, #4
    b.ne .Ltarget_resume
    mov w11, wzr
    mov w12, wzr
    add x13, x19, #0x288
.Ltarget_slots:
    ldr w14, [x13, w12, uxtw #2]
    cmp w14, #0
    cset w14, eq
    lsl w14, w14, w12
    orr w11, w11, w14
    add w12, w12, #1
    cmp w12, #4
    b.lo .Ltarget_slots
    str w11, [x9, #3940]
    add x13, x9, #3936
    ldr w12, [x13]
    add w12, w12, #1
    stlr w12, [x13]
    add x13, x9, #8
    ldar x14, [x13]
    and w13, w14, #0xffffff00
    cmp w13, #0xc00
    b.ne .Ltarget_resume
    lsr x13, x14, #32
    sub w12, w12, w13
    cmp w12, #4
    b.hi .Ltarget_resume
    and w12, w14, #255
    cmp w12, #3
    b.hi .Ltarget_resume
    lsr w11, w11, w12
    tbz w11, #0, .Ltarget_resume
    // Same event as the native target button callback.
    mov w11, #1
    orr x11, x11, x12, lsl #32
    stur x11, [x10, #0xc]
    str wzr, [x10, #8]
    str wzr, [x9, #3940]
    str xzr, [x9, #8]
    add x9, x9, #16
    stlr x14, [x9]
.Ltarget_resume:
    ldp x13, x14, [sp, #32]
    ldp x11, x12, [sp, #16]
    ldp x9, x10, [sp], #48
    b eevee_target_tick_resume

.global eevee_trainer_mode
eevee_trainer_mode:
    sub w8, w0, #2
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldrb w10, [x22, #0xb]
    cmp w10, #1
    ccmp w0, #0, #0, ls
    add w10, w10, #1
    csel w10, w10, wzr, eq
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
    b.ne 5f
    ldr w10, [x9, #84]
    cbz w10, 5f
    add x10, x9, #8
    ldar x11, [x10]
    and w12, w11, #0xffffff00
    cmp w12, #0x200
    b.ne 5f
    str xzr, [x10]
    lsr x10, x11, #32
    ldr w12, [x9, #80]
    sub w10, w12, w10
    cmp w10, #4
    b.hi 5f
    sub w1, w11, #0x201
    ldr w10, [x9, #40]
    cmp w1, #4
    b.hs 5f
    cmp w1, w10
    b.hs 5f
    add x10, x19, #0x298
    ldrb w10, [x10, w1, uxtw]
    cbz w10, 5f
    // Check the slot still holds the move displayed when the user tapped.
    add x10, x9, #48
    add x10, x10, w1, uxtw #3
    ldr w12, [x10]
    ldr w8, [x9, #92]
    cmp w12, w8
    b.ne 5f
    ldrb w10, [x10, #4]
    cbz w10, 5f
    str x11, [sp, #56]
    mov x0, x19
    bl eevee_native_move_select
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x11, [sp, #56]
    add x9, x9, #16
    stlr x11, [x9]
5:
    ldr w8, [x19, #0x29c]
    ldr x30, [sp, #48]
    ldp x11, x12, [sp, #32]
    ldp x9, x10, [sp, #16]
    ldp x0, x1, [sp], #64
    b eevee_skill_tick_resume

// Stop reporting the skill view when it closes, including on a physical B press.
.global eevee_skill_close
eevee_skill_close:
    stp x9, x10, [sp, #-32]!
    stp x11, x30, [sp, #16]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #32]
    cmp x0, x10
    b.ne 1f
    str xzr, [x9, #32]
1:
    ldp x11, x30, [sp, #16]
    ldp x9, x10, [sp], #32
    str x21, [sp, #-0x30]!
    b eevee_skill_close_resume

// Field Party view tick. The native reorder callback takes a pointer to its
// view capture and pointers to the previous and new row numbers.
.global eevee_party_tick
eevee_party_tick:
    mov x19, x0
    sub sp, sp, #80
    stp x0, x1, [sp]
    stp x20, x21, [sp, #16]
    stp x22, x30, [sp, #32]
    adrp x22, eevee_mailbox
    add x22, x22, :lo12:eevee_mailbox
    add x8, x22, #160
    ldr w9, [x8]
    add w9, w9, #1
    ldr w10, [x19, #0x328]
    cmp w10, #1
    cset w10, ls
    ldr w11, [x19, #0x250]
    cmn w11, #1
    csel w10, w10, wzr, eq
    str w10, [x22, #164]
    stlr w9, [x8]
    cbz w10, 9f
    mov w0, w9
    mov w1, #2
    bl .Luse_item
    bl .Lrefresh_party_cards
    ldr w9, [x22, #160]
    add x8, x22, #8
    ldar x20, [x8]
    and w10, w20, #0xffffff00
    cmp w10, #0x300
    b.ne 9f
    str xzr, [x8]
    lsr x10, x20, #32
    sub w10, w9, w10
    cmp w10, #4
    b.hi 9f
    and w1, w20, #7
    ubfx w2, w20, #3, #3
    cmp w1, #5
    b.hi 9f
    cmp w2, #5
    b.hi 9f
    cmp w1, w2
    b.eq 9f
    stp w1, w2, [sp, #56]
    ldr x21, [x19, #0x298]
    cbz x21, 9f
    mov x0, x21
    ldr x8, [x21]
    ldr x8, [x8, #0x50]
    blr x8
    ldr x9, [x22, #144]
    cbz x9, 9f
    cmp x0, x9
    b.ne 9f
    mov x0, x21
    ldr w1, [sp, #60]
    ldr x8, [x21]
    ldr x8, [x8, #0x50]
    blr x8
    ldr x9, [x22, #152]
    cbz x9, 9f
    cmp x0, x9
    b.ne 9f
    str x19, [sp, #48]
    add x0, sp, #48
    add x1, sp, #56
    add x2, sp, #60
    bl eevee_native_party_swap
    add x8, x22, #16
    stlr x20, [x8]
9:
    ldp x0, x1, [sp]
    ldp x20, x21, [sp, #16]
    ldp x22, x30, [sp, #32]
    add sp, sp, #80
    b eevee_party_tick_resume

.global eevee_summary_tick
eevee_summary_tick:
    mov x19, x0
    // The scene dispatcher runs on every summary page. The summary's
    // optional update callback can be skipped when it has no queued work.
    ldr x8, [x19]
    ldr x8, [x8, #0xa0]
    adrp x9, eevee_native_summary_update
    add x9, x9, :lo12:eevee_native_summary_update
    mov w10, #0
    cmp x8, x9
    b.eq .Lsummary_enter
    adrp x9, eevee_native_profile_update
    add x9, x9, :lo12:eevee_native_profile_update
    mov w10, #1
    cmp x8, x9
    b.eq .Lsummary_enter
    adrp x9, eevee_native_alt_profile_update
    add x9, x9, :lo12:eevee_native_alt_profile_update
    mov w10, #2
    cmp x8, x9
    b.ne .Lsummary_resume
.Lsummary_enter:
    sub sp, sp, #80
    stp x0, x1, [sp]
    stp x20, x21, [sp, #16]
    stp x22, x30, [sp, #32]
    mov w20, w10
    adrp x22, eevee_mailbox
    add x22, x22, :lo12:eevee_mailbox
    // Medicine works on the field summary's live party on every page.
    // The move panel has separate readiness and can be absent there.
    ldr w9, [x22, #168]
    add w9, w9, #1
    mov w10, wzr
    mov w12, wzr
    ldr w11, [x19, #0x24c]
    cmn w11, #1
    b.ne 1f
    mov w13, #0x2b0
    mov w14, #0x2d0
    cmp w20, #0
    csel w13, w14, w13, eq
    ldr x11, [x19, w13, uxtw]
    cbz x11, 1f
    ldr x11, [x19, #0x2e0]
    b.eq .Lsummary_context
    ldr x11, [x19, #0x2c0]
.Lsummary_context:
    cbz x11, 1f
    ldr w13, [x11]
    cmp w13, #5
    b.eq 1f
    ldr x11, [x11, #0x20]
    cbz x11, 1f
    mov w12, #1
    cbnz w20, 1f
    ldr x11, [x19, #0x60]
    cbz x11, 1f
    ldrb w11, [x11, #0x48]
    cbz w11, 1f
    ldr x11, [x19, #0x2d0]
    ldr w11, [x11]
    cbnz w11, 1f
    ldr x11, [x19, #0x318]
    cmp x11, #0
    cset w10, ne
1:
    str w12, [x22, #392]
    str w10, [x22, #172]
    add x8, x22, #168
    stlr w9, [x8]
    cbz w12, .Lsummary_swap
    mov w0, w9
    mov w1, #3
    bl .Luse_item
    // Native profile and stats screens cache presentation data separately.
    // Refresh the displayed slot once when this view becomes active.
    ldr x8, [x19, #0x2e0]
    cmp w20, #0
    b.eq .Lsummary_dirty_slot
    ldr x8, [x19, #0x2c0]
.Lsummary_dirty_slot:
    ldr w9, [x8, #0x30]
    cmp w9, #5
    b.hi .Lsummary_swap
    add x10, x22, #408
    add x10, x10, w20, uxtw #2
    ldr w11, [x10]
    mov w12, #1
    lsl w12, w12, w9
    tst w11, w12
    b.eq .Lsummary_swap
    bic w11, w11, w12
    str w11, [x10]
    mov x0, x19
    cmp w20, #1
    b.eq .Lrefresh_profile
    b.hi .Lrefresh_alt_profile
    bl eevee_native_summary_refresh
    b .Lfinish_summary_refresh
.Lrefresh_profile:
    bl eevee_native_profile_refresh
    b .Lfinish_summary_refresh
.Lrefresh_alt_profile:
    bl eevee_native_alt_profile_refresh
.Lfinish_summary_refresh:
    mov x0, x19
    mov w1, wzr
    bl eevee_native_summary_layout
    bl eevee_native_summary_layout_activate
.Lsummary_swap:
    ldr w10, [x22, #172]
    cbz w10, 9f
    ldr w9, [x22, #168]
    add x8, x22, #8
    ldar x20, [x8]
    and w10, w20, #0xffffff00
    cmp w10, #0x400
    b.ne 9f
    str xzr, [x8]
    lsr x10, x20, #32
    sub w10, w9, w10
    cmp w10, #4
    b.hi 9f
    and w1, w20, #3
    ubfx w2, w20, #2, #2
    cmp w1, w2
    b.eq 9f
    stp w1, w2, [sp, #56]
    // Resolve the current party member as the summary callback does.
    ldr x8, [x19, #0x2e0]
    cbz x8, 9f
    ldr w9, [x8]
    cbnz w9, 9f
    ldr x0, [x8, #0x20]
    cbz x0, 9f
    ldr w1, [x8, #0x30]
    ldr x8, [x0]
    ldr x8, [x8, #0x50]
    blr x8
    cbz x0, 9f
    ldr x9, [x22, #176]
    cmp x0, x9
    b.ne 9f
    ldr x21, [x0, #0x98]
    cbz x21, 9f
    mov x0, x21
    ldr w1, [sp, #56]
    bl eevee_native_move_id
    ldrh w9, [x22, #184]
    cmp w0, w9
    b.ne 9f
    mov x0, x21
    ldr w1, [sp, #60]
    bl eevee_native_move_id
    ldrh w9, [x22, #186]
    cmp w0, w9
    b.ne 9f
    str x19, [sp, #48]
    add x0, sp, #48
    add x1, sp, #56
    add x2, sp, #60
    bl eevee_native_move_swap
    add x8, x22, #16
    stlr x20, [x8]
9:
    ldp x0, x1, [sp]
    ldp x20, x21, [sp, #16]
    ldp x22, x30, [sp, #32]
    add sp, sp, #80
.Lsummary_resume:
    b eevee_summary_tick_resume

// More Details shows HP in a child panel that caches by party slot.
// Drive its native refresh when medicine changes the member in that slot.
.global eevee_summary_stats_tick
eevee_summary_stats_tick:
    ldr x8, [x0, #0x250]
    ldr w10, [x8]
    cmp w10, #5
    b.eq .Lsummary_stats_resume
    ldr w10, [x8, #0x30]
    cmp w10, #5
    b.hi .Lsummary_stats_resume
    adrp x11, eevee_mailbox
    add x11, x11, :lo12:eevee_mailbox
    ldr w12, [x11, #420]
    mov w13, #1
    lsl w13, w13, w10
    tst w12, w13
    b.eq .Lsummary_stats_resume
    bic w12, w12, w13
    str w12, [x11, #420]
    str w10, [x0, #0x24c]
    b eevee_native_summary_stats_refresh
.Lsummary_stats_resume:
    b eevee_summary_stats_tick_resume

// Battle setup and the overworld update bracket the battle independently
// of its command view, which stops ticking during turns and submenus.
.macro scene_hook name, battle
.global \name
\name:
    sub sp, sp, #0x60
    stp x9, x10, [sp]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    mov w10, #\battle
    str w10, [x9, #188]
    str wzr, [x9, #280]
    str wzr, [x9, #508]
    str xzr, [x9, #4072]
    str wzr, [x9, #4080]
    str wzr, [x9, #4088]
    str xzr, [x9, #4064]
    str wzr, [x9, #4044]
    ldp x9, x10, [sp]
    b \name\()_resume
.endm

scene_hook eevee_battle_enter, 1
// The capture view has its own activation and teardown while the field
// can keep ticking underneath it. Track that lifecycle independently.
.macro capture_hook name, active
.global \name
\name:
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr w10, [x9, #3848]
    cmp w10, #\active
    b.eq 1f
    mov w10, #\active
    str w10, [x9, #3848]
    str wzr, [x9, #3844]
    str xzr, [x9, #3856]
    str xzr, [x9, #3872]
    str xzr, [x9, #3880]
    str xzr, [x9, #3896]
    .if !\active
    str wzr, [x9, #3868]
    .endif
1:
    ldp x9, x10, [sp], #16
    str x19, [sp, #-0x20]!
    b \name\()_resume
.endm

capture_hook eevee_catch_enter, 1
capture_hook eevee_catch_exit, 0

// The field encounter task runs through registration and its return transition.
// Keep its owner separately from the shorter capture controls lifecycle.
.global eevee_encounter_update
eevee_encounter_update:
    stp x0, x30, [sp, #-16]!
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    ldr w9, [x8, #3848]
    cbz w9, .Lencounter_run
    str x0, [x8, #3904]
.Lencounter_run:
    str x8, [sp, #-16]!
    bl .Lencounter_original
    ldr x8, [sp], #16
    ldp x9, x30, [sp], #16
    tbz w0, #0, .Lencounter_done
    ldr x10, [x8, #3904]
    eor x10, x10, x9
    cbnz x10, .Lencounter_done
    str xzr, [x8, #3904]
.Lencounter_done:
    ret
.Lencounter_original:
    sub sp, sp, #0xc0
    b eevee_encounter_update_resume

// Submit at the capture menu's update, using the same callback as its buttons.
.global eevee_catch_menu
eevee_catch_menu:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr w10, [x9, #3848]
    cbz w10, .Lcatch_menu_resume
    add x10, x9, #3840
    ldar w11, [x10]
    add w11, w11, #1
    str wzr, [x9, #3844]
    stlr w11, [x10]
    // Mode one with no transition pending is the ready-to-throw prompt.
    ldr x10, [x19, #0x40]
    cmp x10, #1
    b.ne .Lcatch_menu_check
    mov w10, #2
    str w10, [x9, #3844]
    b .Lcatch_menu_resume
.Lcatch_menu_check:
    // Mode zero with no transition pending is the four-button menu.
    cbnz x10, .Lcatch_menu_resume
    ldr x10, [x19, #0x18]
    cbz x10, .Lcatch_menu_resume
    ldr w10, [x10, #8]
    // The view settles from 0x40 to 0x41 after the menu animation.
    // A zero status is a native selection awaiting consumption.
    sub w10, w10, #0x40
    cmp w10, #1
    b.hi .Lcatch_menu_resume
    mov w10, #1
    str w10, [x9, #3844]
    add x10, x9, #8
    ldar x12, [x10]
    ldr x8, [x9, #3896]
    cbz x8, .Lcatch_command_kind
    str xzr, [x9, #3896]
    cmp x8, x12
    b.ne .Lcatch_command_kind
    // A selected berry changes Get Ready to Use. Submit that choice once.
    str xzr, [x10]
    mov w8, wzr
    b .Lcatch_dispatch
.Lcatch_command_kind:
    and w8, w12, #0xffffff00
    cmp w8, #0xa00
    b.eq .Lcatch_item_queue
    cmp w8, #0x900
    b.ne .Lcatch_menu_resume
    str xzr, [x10]
    lsr x10, x12, #32
    sub w11, w11, w10
    cmp w11, #4
    b.hi .Lcatch_menu_resume
    and w8, w12, #0xff
    cmp w8, #3
    b.hi .Lcatch_menu_resume
.Lcatch_dispatch:
    stp x9, x12, [sp, #-32]!
    stp x19, x8, [sp, #16]
    add x0, sp, #16
    bl eevee_native_catch_choice
    ldp x9, x12, [sp], #32
    add x10, x9, #16
    stlr x12, [x10]
    str wzr, [x9, #3844]
    b .Lcatch_menu_resume
.Lcatch_item_queue:
    ldr x10, [x9, #3872]
    cbnz x10, .Lcatch_menu_resume
    ldr x10, [x9, #3856]
    cbnz x10, .Lcatch_menu_resume
    lsr x10, x12, #32
    sub w11, w11, w10
    cmp w11, #4
    b.hi .Lcatch_menu_resume
    str x12, [x9, #3856]
    str wzr, [x9, #3892]
    mov w10, #1
    str w10, [x9, #3864]
    str wzr, [x9, #3844]
    stp x9, xzr, [sp, #-32]!
    mov w8, #1
    stp x19, x8, [sp, #16]
    add x0, sp, #16
    bl eevee_native_catch_choice
    ldr x9, [sp], #32
.Lcatch_menu_resume:
    ldr w8, [x19, #0x44]
    // Only an item request can arm this observation. Phase four waits for
    // the native menu to close, then the original update clears it.
    ldr x10, [x9, #3856]
    ldr x11, [x9, #3872]
    orr x10, x10, x11
    cbz x10, .Lcatch_menu_continue
    ldr w10, [x9, #3892]
    cmp w8, #4
    b.ne .Lcatch_menu_closed
    cbnz w10, .Lcatch_menu_continue
    mov w10, #1
    str w10, [x9, #3892]
    b .Lcatch_menu_continue
.Lcatch_menu_closed:
    cbnz w8, .Lcatch_menu_continue
    cmp w10, #1
    b.ne .Lcatch_menu_continue
    mov w10, #2
    str w10, [x9, #3892]
.Lcatch_menu_continue:
    b eevee_catch_menu_resume

// The catch state has reached the native Bag command. Complete the selection
// through the same result handler as the game uses when the inventory closes.
.global eevee_catch_bag
eevee_catch_bag:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    mov w10, #2
    str w10, [x9, #3864]
    cmp w1, #1
    b.hi .Lcatch_bag_resume
    ldr x10, [x9, #3856]
    cbz x10, .Lcatch_bag_resume
    mov w11, #3
    str w11, [x9, #3864]
    str xzr, [x9, #3856]
    cbz x0, .Lcatch_bag_resume
    add x12, x9, #8
    ldar x11, [x12]
    cmp x10, x11
    b.ne .Lcatch_bag_cancel
    ldrb w11, [x0, #0x1a0]
    cbnz w11, .Lcatch_bag_resume
    ldr w11, [x9, #3852]
    cmp w11, #12
    b.hi .Lcatch_validate_stock
    add x12, x0, #0x68
    ldr w12, [x12, w1, uxtw #2]
    cmp w11, w12
    b.eq .Lcatch_bag_cancel
.Lcatch_validate_stock:
    stp x19, x30, [sp, #-48]!
    stp x10, x11, [sp, #16]
    str w1, [sp, #32]
    mov x19, x0
    mov w1, w11
    bl eevee_native_catch_item_count
    ldp x10, x11, [sp, #16]
    ldr w1, [sp, #32]
    mov w12, w0
    mov x0, x19
    ldp x19, x30, [sp], #48
    cbz w12, .Lcatch_bag_cancel
    // Let the native menu finish hiding before reporting the Bag result.
    str w1, [x0, #0x1b4]
    strh w11, [x0, #0x174]
    mov w11, #1
    strb w11, [x0, #0x1a0]
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    str x0, [x9, #3872]
    str x10, [x9, #3880]
    mov w11, #10
    str w11, [x9, #3888]
    ret
.Lcatch_bag_cancel:
    mov w8, #1
    str w8, [x0, #0x1b0]
    str w1, [x0, #0x1b4]
    ret
.Lcatch_bag_resume:
    sub sp, sp, #0x90
    b eevee_catch_bag_resume

// The native resolver has applied its inventory fallback, if needed.
.global eevee_catch_ball_resolved
eevee_catch_ball_resolved:
    cbnz w20, 1f
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    ldr w9, [x23]
    str w9, [x8, #3868]
1:
    ldr x8, [x19, #0x48]!
    b eevee_catch_ball_resolved_resume

// Both the companion and native Bag close through this result handler.
.global eevee_catch_ball_accepted
eevee_catch_ball_accepted:
    ldr w0, [x19, #0x1b4]
    cbnz w0, 1f
    ldr w8, [x19, #0x68]
    cmp w8, #12
    b.hi 1f
    adrp x10, eevee_mailbox
    add x10, x10, :lo12:eevee_mailbox
    str w8, [x10, #3868]
1:
    b eevee_catch_ball_accepted_resume

.global eevee_catch_bag_tick
eevee_catch_bag_tick:
    str x19, [sp, #-0x20]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #3872]
    cmp x0, x10
    b.ne .Lcatch_bag_tick_resume
    cbz x10, .Lcatch_bag_tick_resume
    ldr w11, [x9, #3892]
    cmp w11, #2
    b.eq .Lcatch_bag_complete
    // Keep the bounded wait for views that skip the closing phase.
    ldr w11, [x9, #3888]
    subs w11, w11, #1
    str w11, [x9, #3888]
    b.eq .Lcatch_bag_complete
    ldr x19, [sp], #0x20
    ret
.Lcatch_bag_complete:
    ldr x10, [x9, #3880]
    str xzr, [x9, #3872]
    str xzr, [x9, #3880]
    strb wzr, [x0, #0x1a0]
    add x11, x9, #8
    ldar x12, [x11]
    cmp x10, x12
    b.ne .Lcatch_bag_tick_cancel
    stp x29, x30, [sp, #0x10]
    add x29, sp, #0x10
    mov x19, x0
    ldrh w12, [x19, #0x174]
    cmp w12, #164
    b.lo .Lcatch_ball_selected
    str x10, [x9, #3896]
    b eevee_native_catch_bag_accept
.Lcatch_ball_selected:
    str xzr, [x11]
    add x9, x9, #16
    stlr x10, [x9]
    b eevee_native_catch_bag_accept
.Lcatch_bag_tick_cancel:
    mov w8, #1
    str w8, [x0, #0x1b0]
    ldr x19, [sp], #0x20
    ret
.Lcatch_bag_tick_resume:
    b eevee_catch_bag_tick_resume

.global eevee_field_update
eevee_field_update:
    // The original function takes two pointer arguments.
    stp x0, x1, [sp, #-32]!
    stp x22, x30, [sp, #16]
    adrp x22, eevee_mailbox
    add x22, x22, :lo12:eevee_mailbox
    str wzr, [x22, #188]
    str wzr, [x22, #280]
    bl .Lcontinue_evolution_item
    cbnz w0, .Lfield_waiting_for_level_move
    ldr w8, [x22, #452]
    cbz w8, .Lfield_publish_tick
    ldr x0, [sp, #8]
    bl .Lescape_rope_zone_type
    orr w8, w0, #1
    cmp w8, #3
    cset w8, eq
    str w8, [x22, #444]
.Lfield_publish_tick:
    add x8, x22, #352
    ldr w0, [x8]
    add w0, w0, #1
    stlr w0, [x8]
    mov w1, #1
    ldr x2, [sp, #8]
    bl .Luse_item
    ldp x22, x30, [sp, #16]
    ldp x0, x1, [sp], #32
    sub sp, sp, #0x60
    b eevee_field_update_resume

.Lfield_waiting_for_level_move:
    ldp x22, x30, [sp, #16]
    add sp, sp, #32
    mov w0, #1
    ret

// Observe the native map transfer factory's result for our escape scene only.
.global eevee_escape_transfer_result
eevee_escape_transfer_result:
    ldr x0, [sp, #0x60]
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    ldr x9, [x8, #432]
    cmp x9, x21
    b.ne .Lescape_result_done
    str x0, [x8, #440]
.Lescape_result_done:
    b eevee_escape_transfer_result_resume

// The item command shares the swap request/acknowledgement. Validate the
// mailbox's inventory and party observations on the game thread before use.
.Luse_item:
    add x8, x22, #8
    ldar x9, [x8]
    and w10, w9, #0xffffff00
    cmp w10, #0x700
    b.ne .Lno_item
    ldr w10, [x22, #356]
    cmp w10, w1
    b.ne .Lno_item
    and w10, w9, #0xff
    cmp w10, #0xff
    b.ne .Litem_tick
    cmp w1, #1
    b.ne .Lno_item
.Litem_tick:
    lsr x10, x9, #32
    sub w10, w0, w10
    cmp w10, #4
    b.hi .Lno_item

    // Item is 0x80 bytes. Its non-deleting destructor is trivial.
    sub sp, sp, #0xc0
    stp x19, x20, [sp, #0x80]
    stp x21, x23, [sp, #0x90]
    stp x24, x30, [sp, #0xa0]
    mov x24, x9
    str xzr, [x8]
    mov w11, #1
    str w11, [x22, #396]
    ldr w10, [x22, #188]
    cbnz w10, .Litem_failed
    and w23, w24, #0xff
    cmp w23, #0xff
    b.eq .Lload_item_owner
    cmp w23, #5
    b.hi .Litem_failed
.Lload_item_owner:
    str x2, [sp, #0xb8]
    mov x20, x2
    ldr x8, [x22, #400]
    cbz x8, .Litem_failed
    ldr x8, [x8]
    cbz x8, .Litem_failed
    ldr x8, [x8]
    cbz x8, .Litem_failed
    ldr x8, [x8, #0x98]
    cbz x8, .Litem_failed
    ldr x8, [x8, #0x58]
    cbz x8, .Litem_failed
    ldr x19, [x8, #0x68]
    cbz x19, .Litem_failed
    mov w11, #2
    str w11, [x22, #396]
    ldr x9, [x19, #0xde8]
    add x10, x19, #0x54
    cmp x9, x10
    b.ne .Litem_failed
    ldr x10, [x22, #384]
    cmp x9, x10
    b.ne .Litem_failed
    ldr w10, [x22, #360]
    cmp w23, #0xff
    b.ne .Lparty_item_slot
    cmp w10, #0xb38
    b.lo .Litem_failed
    cmp w10, #0xd8c
    b.hi .Litem_failed
    b .Lcheck_item_word
.Lparty_item_slot:
    // Medicine, Candy Jar, Power-Up Pocket, and General.
    cmp w10, #0xec
    b.ls .Lcheck_item_word
    cmp w10, #0x29c
    b.ls .Lcheck_item_word
    cmp w10, #0x2a0
    b.lo .Litem_failed
    cmp w10, #0x814
    b.ls .Lcheck_item_word
    cmp w10, #0xb38
    b.lo .Litem_failed
    cmp w10, #0xd8c
    b.hi .Litem_failed
.Lcheck_item_word:
    tst w10, #3
    b.ne .Litem_failed
    ldr w10, [x9, w10, uxtw]
    ldr w9, [x22, #364]
    cmp w9, w10
    b.ne .Litem_failed
    ubfx w10, w9, #15, #15
    cbz w10, .Litem_failed
    and w21, w9, #0x7fff
    cbz w21, .Litem_failed
    cmp w23, #0xff
    b.eq .Lapply_field_item

    ldr x8, [x8, #0xb0]
    cbz x8, .Litem_failed
    mov w11, #3
    str w11, [x22, #396]
    add x8, x8, #0x3f, lsl #12
    ldr x9, [x8, #0x7f8]
    cbz x9, .Litem_failed
    ldrh w10, [x9, #0x62]
    cmp w10, #1000
    b.hi .Litem_failed
    add x9, x9, #0x54
    ldrh w9, [x9, w23, uxtw #1]
    cmp w9, w10
    b.hs .Litem_failed
    add x8, x8, #0x800
    ldr x20, [x8, w9, uxtw #3]
    cbz x20, .Litem_failed
    ldr x9, [x22, #368]
    cmp x20, x9
    b.ne .Litem_failed
    ldr x8, [x20, #0x98]
    cbz x8, .Litem_failed
    ldr x8, [x8, #0x10]
    cbz x8, .Litem_failed
    ldr w8, [x8]
    ldr w9, [x22, #376]
    cmp w8, w9
    b.ne .Litem_failed

    mov w11, #4
    str w11, [x22, #396]
    ldr w8, [x22, #356]
    cmp w8, #4
    b.eq .Luse_evolution_item
    cmp w21, #50
    b.eq .Litem_failed
    ldr w8, [x22, #360]
    sub w9, w8, #0xf0
    cmp w9, #0x1ac
    b.ls .Lteach_tm
    sub w8, w8, #0x2a0
    cmp w8, #0x31c
    b.ls .Luse_candy

    ldr w8, [x22, #3684]
    and w9, w8, #0xff
    cmp w9, #3
    b.hi .Litem_failed
    str w9, [sp, #0xb0]
    lsr w8, w8, #8
    cbz w8, .Lapply_recovery_item
    bl .Lcheck_item_move
    cbz w0, .Litem_failed
.Lapply_recovery_item:
    mov x0, sp
    mov w1, w21
    bl eevee_native_item_construct
    mov x0, x20
    mov x1, sp
    ldr w2, [sp, #0xb0]
    bl eevee_native_item_can_use
    tbz w0, #0, .Litem_failed
    mov x0, x20
    mov x1, sp
    ldr w2, [sp, #0xb0]
    mov w11, #5
    str w11, [x22, #396]
    mov w3, wzr
    bl eevee_native_item_apply
    tbz w0, #0, .Litem_failed
    mov w2, #1
    b .Lconsume_party_item

// Check that the move in the chosen slot still matches the player's selection.
.Lcheck_item_move:
    str x30, [sp, #-16]!
    str w8, [sp, #8]
    ldr x0, [x20, #0x98]
    mov w1, w9
    bl eevee_native_move_at
    ldr w8, [sp, #8]
    cmp w0, w8
    cset w0, eq
    ldr x30, [sp], #16
    ret

.Lteach_tm:
    sub w8, w21, #328
    cmp w8, #59
    b.hi .Litem_failed
    mov w0, w21
    bl eevee_native_tm_index
    mov w1, w0
    mov x0, x20
    bl eevee_native_tm_compatible
    tbz w0, #0, .Litem_failed
    mov w0, w21
    bl eevee_native_tm_move
    cbz w0, .Litem_failed
    str w0, [sp, #0xb4]
    mov w1, w0
    mov x0, x20
    bl eevee_native_knows_move
    tbnz w0, #0, .Litem_failed
    ldr w8, [x22, #3684]
    and w9, w8, #0xff
    cmp w9, #3
    b.hi .Litem_failed
    str w9, [sp, #0xb0]
    lsr w8, w8, #8
    bl .Lcheck_item_move
    cbz w0, .Litem_failed
    ldr w8, [x22, #3684]
    lsr w8, w8, #8
    cbz w8, .Llearn_tm_move
    mov x0, x20
    bl eevee_native_move_count
    cmp w0, #4
    b.ne .Litem_failed
    mov x0, x20
    ldr w1, [sp, #0xb0]
    bl eevee_native_clear_move
.Llearn_tm_move:
    mov x0, x20
    ldr w1, [sp, #0xb4]
    bl eevee_native_learn_move
    str x20, [sp]
    mov x0, sp
    ldr w1, [sp, #0xb4]
    bl eevee_native_tm_learned
    str wzr, [x22, #448]
    b .Lrefresh_party_item

.Luse_candy:
    // The native candy routines only read these four table fields and
    // the packed inventory word. Recompute the cost with the live Pokémon.
    sub sp, sp, #0x190
    add x8, x22, #512
    ldrh w9, [x8]
    ldrh w10, [x8, #2]
    str w9, [sp, #0x170]
    str w10, [sp, #0x174]
    add x8, x8, #4
    add x9, x8, w9, uxtw #4
    stp x8, x9, [sp, #0x178]
    ldr w8, [x22, #364]
    str w8, [sp]
    mov x0, sp
    mov x1, x20
    mov x2, sp
    bl eevee_native_candy_can_use
    cbnz w0, .Lcandy_failed
    mov x0, sp
    mov x1, x20
    mov w2, w21
    bl eevee_native_candy_cost
    str w0, [sp, #4]
    mov w11, #5
    str w11, [x22, #396]
    mov x0, sp
    mov x1, x20
    mov x2, sp
    bl eevee_native_candy_apply
    tbz w0, #0, .Lcandy_failed
    ldr w2, [sp, #4]
    add sp, sp, #0x190
    b .Lconsume_party_item
.Lcandy_failed:
    add sp, sp, #0x190
    b .Litem_failed

.Lconsume_party_item:
    str w2, [x22, #448]
    mov x0, x19
    mov w1, w21
    mov w11, #6
    str w11, [x22, #396]
    bl eevee_native_item_consume
    tbz w0, #0, .Litem_failed

.Lrefresh_party_item:
    ldr w8, [x22, #380]
    mov w9, #1
    lsl w9, w9, w23
    orr w8, w8, w9
    str w8, [x22, #380]
    add x11, x22, #408
    ldp w8, w10, [x11]
    orr w8, w8, w9
    orr w10, w10, w9
    stp w8, w10, [x11]
    ldr w8, [x22, #416]
    orr w8, w8, w9
    str w8, [x22, #416]
    ldr w8, [x22, #420]
    orr w8, w8, w9
    str w8, [x22, #420]
    add x8, x22, #16
    stlr x24, [x8]
    mov x0, x20
    b .Litem_done

// Native evolution argument at mailbox + 4096. Its layout is the same in
// both games. The continuation starts after the argument's last field.
.set EvolutionPokemon, 0
.set EvolutionSpecies, 8
.set EvolutionRule, 12
.set EvolutionMethod, 16
.set EvolutionStoneFlag, 20
.set EvolutionSceneStatus, 28
.set LevelMoveIndex, 40
.set EvolutionItemState, 48
.set EvolutionItemResult, 52
.set LevelMove, 56
.set LevelMoveChoice, 60
.set EvolutionItemId, 64
.set EvolutionInventory, 72

.Luse_evolution_item:
    // The native scene keeps its argument across frames. The second mailbox
    // page holds that argument and our continuation until the scene completes.
    stp x25, x26, [sp, #-32]!
    stp x27, x30, [sp, #16]
    add x25, x22, #1, lsl #12
    ldr w8, [x25, #EvolutionItemState]
    cbnz w8, .Levolution_item_rejected
    ldr x26, [x22, #400]
    ldr x26, [x26]
    ldr x26, [x26]
    ldr x8, [x26, #0x68]
    cbz x8, .Levolution_item_rejected
    ldr x8, [x26, #0x70]
    cbz x8, .Levolution_item_rejected
    ldr x8, [x26, #0x98]
    cbz x8, .Levolution_item_rejected
    ldr x27, [x8, #0x60]
    cbz x27, .Levolution_item_rejected

    stp xzr, xzr, [x25, #8]
    stp xzr, xzr, [x25, #24]
    str wzr, [x25, #LevelMoveIndex]
    str wzr, [x25, #EvolutionItemResult]
    str wzr, [x25, #LevelMove]
    str wzr, [x25, #LevelMoveChoice]
    stp wzr, wzr, [x25, #80]
    stp wzr, wzr, [x25, #88]
    str w21, [x25, #EvolutionItemId]
    cmp w21, #50
    b.eq .Luse_level_up_candy

    add x0, sp, #32
    mov w1, w21
    bl eevee_native_item_construct
    add x0, sp, #32
    bl eevee_native_item_effect
    cmp w0, #24
    b.ne .Levolution_item_rejected
    add x0, sp, #32
    mov x1, x26
    mov w2, wzr
    bl eevee_native_evolution_context
    mov x0, x20
    add x1, sp, #32
    mov w2, w21
    add x3, x25, #EvolutionSpecies
    add x4, x25, #EvolutionRule
    bl eevee_native_item_evolution
    tbz w0, #0, .Levolution_item_rejected
    mov w8, #7
    str w8, [x25, #EvolutionMethod]
    mov w8, #1
    strb w8, [x25, #EvolutionStoneFlag]
    bl .Lretain_evolution_item
    bl .Lstart_evolution_scene
    b .Levolution_item_ack

.Luse_level_up_candy:
    // Run the same item and stat routines as the native Bag's candy branch.
    add x0, sp, #32
    mov w1, #50
    bl eevee_native_item_construct
    mov x0, x20
    add x1, sp, #32
    mov w2, wzr
    bl eevee_native_item_can_use
    tbz w0, #0, .Levolution_item_rejected
    mov x0, x20
    add x1, sp, #32
    mov w2, wzr
    mov w3, wzr
    bl eevee_native_item_apply
    tbz w0, #0, .Levolution_item_rejected
    mov x0, x20
    mov w1, wzr
    bl eevee_native_level_refresh
    mov x0, x20
    bl eevee_native_level_stats
    mov x0, x19
    mov w1, #50
    mov w2, #1
    bl eevee_native_item_consume
    tbz w0, #0, .Levolution_item_rejected
    bl .Lretain_evolution_item
    bl .Llearn_level_moves

.Levolution_item_ack:
    ldp x27, x30, [sp, #16]
    ldp x25, x26, [sp], #32
    add x8, x22, #16
    stlr x24, [x8]
    mov w0, #1
    b .Litem_done

.Levolution_item_rejected:
    ldp x27, x30, [sp, #16]
    ldp x25, x26, [sp], #32
    b .Litem_failed

// x25 is the persistent request. x26 is the game context and x27 its live
// party. Keep the Pokémon and inventory alive until the scene has closed.
.Lretain_evolution_item:
    str x30, [sp, #-16]!
    str x20, [x25, #EvolutionPokemon]
    str x19, [x25, #EvolutionInventory]
    add x0, x20, #0x48
    ldr x8, [x0]
    ldr x8, [x8, #0x10]
    blr x8
    add x0, x19, #0x48
    ldr x8, [x0]
    ldr x8, [x8, #0x10]
    blr x8
    ldr x30, [sp], #16
    ret

.Llearn_level_moves:
    stp x29, x30, [sp, #-64]!
    mov x29, sp
.Lnext_level_move:
    mov x0, x20
    add x1, x25, #LevelMoveIndex
    add x2, x25, #LevelMove
    mov x3, xzr
    bl eevee_native_learn_level_move
    cmp w0, #1
    b.eq .Lwait_level_move
    cmp w0, #3
    b.ne .Lnext_level_move
    str wzr, [x25, #LevelMove]
    add x0, sp, #16
    mov x1, x26
    mov w2, wzr
    bl eevee_native_evolution_context
    mov x0, x20
    add x1, sp, #16
    mov x2, x27
    add x3, x25, #EvolutionSpecies
    add x4, x25, #EvolutionRule
    bl eevee_native_level_evolution
    tbz w0, #0, .Lfinish_level_up
    mov w8, #6
    str w8, [x25, #EvolutionMethod]
    ldp x29, x30, [sp], #64
    b .Lstart_evolution_scene

.Lwait_level_move:
    mov w8, #1
    add x9, x25, #EvolutionItemState
    stlr w8, [x9]
    ldp x29, x30, [sp], #64
    ret

.Lfinish_level_up:
    mov w0, #1
    ldp x29, x30, [sp], #64
    b .Lfinish_evolution_item

.Lstart_evolution_scene:
    str wzr, [x25, #LevelMove]
    mov w8, #2
    add x9, x25, #EvolutionItemState
    stlr w8, [x9]
    mov x0, x26
    mov x1, x25
    b eevee_native_start_evolution

.Lfinish_evolution_item:
    str x30, [sp, #-16]!
    str w0, [x25, #EvolutionItemResult]
    ldr x0, [x25, #EvolutionPokemon]
    add x0, x0, #0x48
    ldr x8, [x0]
    ldr x8, [x8, #0x18]
    blr x8
    ldr x0, [x25, #EvolutionInventory]
    add x0, x0, #0x48
    ldr x8, [x0]
    ldr x8, [x8, #0x18]
    blr x8
    str xzr, [x25, #EvolutionPokemon]
    str xzr, [x25, #EvolutionInventory]
    add x9, x25, #EvolutionItemState
    stlr wzr, [x9]
    ldr x30, [sp], #16
    ret

// While the move picker is active, consume the choice on the game thread
// before field controls can start another action. The scene itself owns input.
.Lcontinue_evolution_item:
    stp x19, x20, [sp, #-64]!
    stp x25, x26, [sp, #16]
    stp x27, x28, [sp, #32]
    stp x29, x30, [sp, #48]
    add x25, x22, #1, lsl #12
    ldr w8, [x25, #EvolutionItemState]
    cbz w8, .Levolution_item_allow_field
    ldr x20, [x25, #EvolutionPokemon]
    cmp w8, #2
    b.eq .Levolution_scene_result
    add x9, x25, #LevelMoveChoice
    ldar w28, [x9]
    cbz w28, .Levolution_item_block_field
    cmn w28, #1
    b.eq .Lresume_level_moves
    lsr w8, w28, #8
    and w19, w28, #0xff
    cmp w19, #3
    b.hi .Lretry_level_move
    mov w9, w19
    bl .Lcheck_item_move
    cbz w0, .Lretry_level_move
    mov x0, x20
    mov w1, w19
    bl eevee_native_clear_move
    mov x0, x20
    ldr w1, [x25, #LevelMove]
    bl eevee_native_learn_move

.Lresume_level_moves:
    ldr x26, [x22, #400]
    ldr x26, [x26]
    ldr x26, [x26]
    ldr x8, [x26, #0x98]
    ldr x27, [x8, #0x60]
    bl .Llearn_level_moves
.Lretry_level_move:
    add x9, x25, #LevelMoveChoice
    stlr wzr, [x9]
    b .Levolution_item_block_field

.Levolution_scene_result:
    // The two scene phases share the request. The native task's final
    // return is the handoff, even when the intermediate status stays at 2.
    ldr w8, [x25, #88]
    cbz w8, .Levolution_item_allow_field
    ldr w8, [x25, #92]
    add w8, w8, #1
    str w8, [x25, #92]
    cmp w8, #45
    b.lo .Levolution_item_allow_field
    mov x0, x20
    bl eevee_native_species
    ldr w8, [x25, #EvolutionSpecies]
    cmp w0, w8
    b.ne .Levolution_scene_cancelled
    ldr w1, [x25, #EvolutionItemId]
    cmp w1, #50
    b.eq .Levolution_scene_completed
    ldr x0, [x25, #EvolutionInventory]
    mov w2, #1
    bl eevee_native_item_consume
    tbz w0, #0, .Levolution_scene_spend_failed
.Levolution_scene_completed:
    mov w0, #2
    b .Levolution_scene_cleanup
.Levolution_scene_cancelled:
    mov w0, #3
    b .Levolution_scene_cleanup
.Levolution_scene_spend_failed:
    mov w0, #4
.Levolution_scene_cleanup:
    // Release the return scene's overlay once the direct field action ends.
    mov w28, w0
    adrp x8, eevee_field_fade_manager_page
    ldr x8, [x8, #0xcf8]
    cbz x8, .Levolution_release_request
    ldr x0, [x8]
    cbz x0, .Levolution_release_request
    ldr x8, [x0, #0x50]
    cbz x8, .Levolution_release_request
    // Open the channel directly, without scheduling another transition.
    stp xzr, xzr, [sp, #-16]!
    mov w1, wzr
    mov x2, sp
    bl eevee_native_field_fade_color
    add sp, sp, #16
.Levolution_release_request:
    mov w0, w28
    bl .Lfinish_evolution_item
.Levolution_item_allow_field:
    mov w0, wzr
    b .Levolution_item_return
.Levolution_item_block_field:
    mov w0, #1
.Levolution_item_return:
    ldp x29, x30, [sp, #48]
    ldp x27, x28, [sp, #32]
    ldp x25, x26, [sp, #16]
    ldp x19, x20, [sp], #64
    ret

// Trace fades from the native Bag and companion alike. Keep the return
// address and transition arguments in a ring committed by the sequence word.
.macro trace_evolution_fade type
    stp x8, x9, [sp, #-32]!
    stp x10, x11, [sp, #16]
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    add x8, x8, #1, lsl #12
    add x8, x8, #128
    ldr w9, [x8]
    and w10, w9, #63
    add x10, x8, x10, lsl #5
    mov w11, #\type
    str x30, [x10, #32]
    stp w11, w1, [x10, #40]
    stp w2, w5, [x10, #48]
    add w9, w9, #1
    stlr w9, [x8]
    ldp x10, x11, [sp, #16]
    ldp x8, x9, [sp], #32
.endm

.global eevee_trace_fade_transition
eevee_trace_fade_transition:
    trace_evolution_fade 1
    sub sp, sp, #0x70
    b eevee_trace_fade_transition_resume

.global eevee_trace_fade_color
eevee_trace_fade_color:
    trace_evolution_fade 2
    add x8, x0, w1, uxtw #3
    b eevee_trace_fade_color_resume

.global eevee_trace_fade_black
eevee_trace_fade_black:
    trace_evolution_fade 3
    stp x22, x21, [sp, #-0x30]!
    b eevee_trace_fade_black_resume

.global eevee_trace_fade_clear
eevee_trace_fade_clear:
    trace_evolution_fade 4
    str x21, [sp, #-0x30]!
    b eevee_trace_fade_clear_resume

// Observe the native phases only for the request owned by the companion.
.global eevee_evolution_outer_phase
eevee_evolution_outer_phase:
    ldr w8, [x19, #0x68]
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    add x9, x9, #1, lsl #12
    ldr x10, [x19, #0x98]
    cmp x10, x9
    b.ne .Levolution_outer_phase_done
    add w10, w8, #1
    str w10, [x9, #80]
.Levolution_outer_phase_done:
    ldp x9, x10, [sp], #16
    b eevee_evolution_outer_phase_resume

.global eevee_evolution_inner_phase
eevee_evolution_inner_phase:
    cbz x20, .Levolution_inner_phase_done
    stp x10, x11, [sp, #-16]!
    adrp x10, eevee_mailbox
    add x10, x10, :lo12:eevee_mailbox
    add x10, x10, #1, lsl #12
    ldr x11, [x20, #0x78]
    cmp x11, x10
    b.ne .Levolution_inner_phase_restore
    add w11, w8, #1
    str w11, [x10, #84]
.Levolution_inner_phase_restore:
    ldp x10, x11, [sp], #16
.Levolution_inner_phase_done:
    adrp x9, eevee_evolution_inner_table
    b eevee_evolution_inner_phase_resume

// The native outer task returns true only after its child scene closes.
.global eevee_evolution_field_return
eevee_evolution_field_return:
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    add x8, x8, #1, lsl #12
    ldr x9, [x19, #0x98]
    cmp x9, x8
    b.ne .Levolution_return_native
    mov w9, #1
    str w9, [x8, #88]
.Levolution_return_native:
    mov w0, #1
    b eevee_evolution_return_resume

.Lapply_field_item:
    // x8 is the live save owner. x20 holds the field input's context wrapper.
    cmp w21, #216
    b.eq .Ltoggle_exp_share
    cmp w21, #78
    b.eq .Luse_escape_rope
    cmp w21, #76
    b.eq .Lrepel
    cmp w21, #77
    b.eq .Lrepel
    cmp w21, #79
    b.eq .Lrepel
    sub w9, w21, #900
    cmp w9, #2
    b.hi .Litem_failed
    mov w23, #2
    b .Lencounter_item
.Lrepel:
    mov w23, #1
.Lencounter_item:
    ldr x20, [x8, #0x80]
    cbz x20, .Litem_failed
    mov x0, x20
    bl eevee_native_encounter_item_type
    cmp w0, w23
    mov w11, #7
    str w11, [x22, #396]
    b.eq .Litem_failed
    mov x0, x20
    mov w1, w21
    bl eevee_native_encounter_item_apply
    tbz w0, #0, .Litem_failed
    b .Lconsume_field_item

.Ltoggle_exp_share:
    ldr x20, [x8, #0x90]
    cbz x20, .Litem_failed
    mov x0, x20
    bl eevee_native_exp_share_enabled
    eor w1, w0, #1
    mov w9, #9
    cmp w1, #0
    csel w9, w9, wzr, eq
    str w9, [x22, #396]
    mov x0, x20
    bl eevee_native_exp_share_set
    b .Lack_field_item

.Luse_escape_rope:
    // Match the Bag's zone check before looking up the entrance destination.
    mov w11, #8
    str w11, [x22, #396]
    mov x0, x20
    bl .Lescape_rope_zone_type
    orr w8, w0, #1
    cmp w8, #3
    b.ne .Litem_failed

    // Phase 5 of the native escape scene submits the map transfer. It
    // needs the destination and phase fields of the scene state only.
    mov w11, #10
    str w11, [x22, #396]
    bl eevee_native_escape_destination
    cbz x0, .Litem_failed
    sub sp, sp, #0xf0
    str x0, [sp, #0xd8]
    mov w8, #5
    str w8, [sp, #0xe4]
    mov x0, sp
    str x0, [x22, #432]
    str xzr, [x22, #440]
    bl eevee_native_escape_transfer
    str xzr, [x22, #432]
    ldr x8, [x22, #440]
    str xzr, [x22, #440]
    add sp, sp, #0xf0
    cbz x8, .Litem_failed
    b .Lconsume_field_item

// The same field context and native zone predicate drive the preview and use.
.Lescape_rope_zone_type:
    cbz x0, .Lescape_rope_no_zone
    ldr x0, [x0]
    cbz x0, .Lescape_rope_no_zone
    ldr x8, [x0, #0x68]
    cbz x8, .Lescape_rope_no_zone
    ldp x9, x10, [x8, #0x68]
    cbz x9, .Lescape_rope_no_zone
    cbz x10, .Lescape_rope_no_zone
    b eevee_native_escape_zone_type
.Lescape_rope_no_zone:
    mov w0, wzr
    ret

.Lconsume_field_item:
    mov x0, x19
    mov w1, w21
    mov w2, #1
    mov w11, #6
    str w11, [x22, #396]
    bl eevee_native_item_consume
    tbz w0, #0, .Litem_failed
.Lack_field_item:
    add x8, x22, #16
    stlr x24, [x8]
.Litem_failed:
    mov x0, xzr
.Litem_done:
    ldp x19, x20, [sp, #0x80]
    ldp x21, x23, [sp, #0x90]
    ldp x24, x30, [sp, #0xa0]
    add sp, sp, #0xc0
    ret
.Lno_item:
    mov x0, xzr
    ret

// Use evolution items only after the native field loop allows menu input.
.global eevee_field_evolution_tick
eevee_field_evolution_tick:
    stp x0, x1, [sp, #-64]!
    stp x2, x3, [sp, #16]
    stp x8, x22, [sp, #32]
    str x30, [sp, #48]
    adrp x22, eevee_mailbox
    add x22, x22, :lo12:eevee_mailbox
    add x8, x22, #3912
    ldr w0, [x8]
    add w0, w0, #1
    stlr w0, [x8]
    mov w1, #4
    mov x2, x19
    bl .Luse_item
    mov w23, w0
    ldr x30, [sp, #48]
    ldp x8, x22, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #64
    cbnz w23, .Lfield_evolution_handled
    tbnz w8, #1, .Lfield_evolution_native_press
    b eevee_field_evolution_resume
.Lfield_evolution_native_press:
    b eevee_field_evolution_pressed
.Lfield_evolution_handled:
    b eevee_field_evolution_handled

// The native swap callback binds changed cards with this same row method.
// Refresh deferred rows too, since the Party view can be paused under Summary.
.Lrefresh_party_cards:
    ldr w8, [x22, #380]
    cbz w8, .Lcards_done
    ldr x9, [x19, #0x298]
    cbz x9, .Lcards_done
    ldr x9, [x19, #0x2a8]
    cbz x9, .Lcards_done
    sub sp, sp, #48
    stp x23, x24, [sp]
    stp x25, x30, [sp, #16]
    mov w23, w8
    mov w24, wzr
    str wzr, [x22, #380]
.Lcard_next:
    tbz w23, #0, .Lcard_skip
    ldr x0, [x19, #0x298]
    ldr x8, [x0]
    ldr x8, [x8, #0x50]
    mov w1, w24
    blr x8
    cbz x0, .Lcard_skip
    str x0, [sp, #32]
    add x1, sp, #32
    ldr x8, [x19, #0x2a8]
    mov w25, #0x210
    madd x0, x24, x25, x8
    bl eevee_native_party_bind_card
.Lcard_skip:
    add w24, w24, #1
    lsr w23, w23, #1
    cbnz w23, .Lcard_next
    ldp x23, x24, [sp]
    ldp x25, x30, [sp, #16]
    add sp, sp, #48
.Lcards_done:
    ret

// Resolve the player-side active battler through the command view's
// battle interface, then publish its packed move records.
.global eevee_command_moves
eevee_command_moves:
    ldr x22, [x0, #0x78]
    stp x0, x1, [sp, #-80]!
    stp x2, x30, [sp, #16]
    stp x9, x10, [sp, #32]
    stp x11, x12, [sp, #48]
    mov x0, xzr
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr w11, [x9, #84]
    cbz w11, 1f
    cbz x22, 1f
    ldr x0, [x22]
    cbz x0, 1f
    ldr x0, [x0, #0x58]
    cbz x0, 1f
    stp x0, x9, [sp, #64]
    ldr x8, [x0]
    ldr x8, [x8, #0x6b8]
    blr x8
    bl eevee_party_status_snapshot
    ldp x0, x9, [sp, #64]
    mov x1, x9
    bl eevee_double_draft_snapshot
    ldp x0, x9, [sp, #64]
    ldr x8, [x0]
    ldr x8, [x8, #0x6b0]
    ldr w1, [x9, #84]
    sub w1, w1, #1
    lsl w1, w1, #1
    blr x8
1:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    add x9, x9, #192
    ldr w12, [x9]
    add w12, w12, #1
    stlr w12, [x9]
    ldar w12, [x9]
    mov x10, xzr
    cbz x0, .Lactive_sprite_ready
    ldr w10, [x0, #0x70]
    ldrh w11, [x0, #0x78]
    orr x10, x10, x11, lsl #32
.Lactive_sprite_ready:
    str x10, [x9, #(4016 - 192)]
    mov w11, wzr
    cbz x0, 3f
    ldrb w11, [x0, #0x2e0]
    cmp w11, #4
    b.hi 2f
    str w11, [x9, #4]
    add x10, x0, #0x294
    ldr x11, [x10], #20
    str x11, [x9, #8]
    ldr x11, [x10], #20
    str x11, [x9, #16]
    ldr x11, [x10], #20
    str x11, [x9, #24]
    ldr x11, [x10]
    str x11, [x9, #32]
    b 4f
2:
    mov w11, wzr
3:
    str w11, [x9, #4]
4:
    add w12, w12, #1
    stlr w12, [x9]
    ldp x11, x12, [sp, #48]
    ldp x9, x10, [sp, #32]
    ldp x2, x30, [sp, #16]
    ldp x0, x1, [sp], #80
    b eevee_command_moves_resume

// Snapshot the four active combatants without entering the target menu.
eevee_double_draft_snapshot:
    stp x19, x20, [sp, #-48]!
    stp x21, x22, [sp, #16]
    str x30, [sp, #32]
    mov x19, x0
    mov x20, x1
    ldr w22, [x20, #4032]
    add w22, w22, #1
    str w22, [x20, #4032]
    str wzr, [x20, #4036]
    ldr w8, [x20, #84]
    sub w8, w8, #1
    cmp w8, #1
    b.hi .Ldraft_snapshot_done
    ldr x8, [x19]
    ldr x8, [x8, #0x6f8]
    blr x8
    // The game uses four-slot layouts for subtype 0, 3 and 4 of format 1.
    // Format 3 is the separate three-slot layout.
    cmp w0, #1
    b.ne .Ldraft_snapshot_done
    ldr x8, [x19]
    ldr x8, [x8, #0x720]
    mov x0, x19
    blr x8
    and w0, w0, #255
    cbz w0, .Ldraft_four_slots
    sub w0, w0, #3
    cmp w0, #1
    b.hi .Ldraft_snapshot_done
.Ldraft_four_slots:
    mov w21, wzr
.Ldraft_battler:
    ldr x8, [x19]
    ldr x8, [x8, #0x6b0]
    mov x0, x19
    mov w1, w21
    blr x8
    add x8, x20, #3952
    add x8, x8, w21, uxtw #4
    cbnz x0, .Ldraft_read_battler
    tbz w21, #0, .Ldraft_snapshot_done
    stp xzr, xzr, [x8]
    b .Ldraft_next_battler
.Ldraft_read_battler:
    ldrh w9, [x0, #0x78]
    ldr w10, [x0, #0x7c]
    orr x9, x9, x10, lsl #32
    ldr w10, [x0, #0x70]
    stp x9, x10, [x8]
.Ldraft_next_battler:
    add w21, w21, #1
    cmp w21, #4
    b.lo .Ldraft_battler
    mov w8, #1
    str w8, [x20, #4036]
    b .Ldraft_snapshot_publish
.Ldraft_snapshot_done:
    str wzr, [x20, #4036]
.Ldraft_snapshot_publish:
    add w22, w22, #1
    add x20, x20, #4032
    stlr w22, [x20]
    ldr x30, [sp, #32]
    ldp x21, x22, [sp, #16]
    ldp x19, x20, [sp], #48
    ret

// Publish the live roster's status by identity, since switching reorders it.
eevee_party_status_snapshot:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    add x9, x9, #280
    ldr w8, [x9]
    add w8, w8, #1
    stlr w8, [x9]
    ldar w8, [x9]
    add x10, x9, #8
    stp xzr, xzr, [x10]
    stp xzr, xzr, [x10, #16]
    stp xzr, xzr, [x10, #32]
    add x1, x9, #(3712 - 280)
    stp xzr, xzr, [x1]
    stp xzr, xzr, [x1, #16]
    stp xzr, xzr, [x1, #32]
    stp xzr, xzr, [x1, #48]
    stp xzr, xzr, [x1, #64]
    stp xzr, xzr, [x1, #80]
    cbz x0, 4f
    ldrb w11, [x0, #0x30]
    cmp w11, #6
    b.hi 4f
    mov w12, wzr
1:
    cmp w12, w11
    b.hs 4f
    ldr x13, [x0, w12, uxtw #3]
    cbz x13, 3f
    ldrh w14, [x13, #0x7e]
    mov w17, w14
    mov w15, #6
    cbz w14, 2f
    mov w15, #1
    add x16, x13, #0xa0
5:
    ldrb w14, [x16], #8
    tst w14, #7
    b.ne 2f
    add w15, w15, #1
    cmp w15, #6
    b.lo 5b
    mov w15, wzr
2:
    ldr w14, [x13, #0x70]
    ldrh w16, [x13, #0x78]
    orr x14, x14, x16, lsl #32
    orr x14, x14, x15, lsl #48
    orr x14, x14, x17, lsl #52
    str x14, [x10, w12, uxtw #3]
    // Original moves and battle PP, including while the battler is transformed.
    add x2, x1, w12, uxtw #4
    add x3, x13, #0x28c
    mov w15, #4
6:
    ldrh w16, [x3]
    ldrb w17, [x3, #4]
    orr w16, w16, w17, lsl #16
    str w16, [x2], #4
    add x3, x3, #20
    subs w15, w15, #1
    b.ne 6b
3:
    add w12, w12, #1
    b 1b
4:
    add w8, w8, #1
    stlr w8, [x9]
    ret

// The native caller has prepared the output packet and controller state.
// Populate the same result as a normal skill decision without creating its frame.
.global eevee_battle_item_setup
eevee_battle_item_setup:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #3696]
    cbz x10, .Lopen_native_battle_bag
    str xzr, [x9, #3696]
    sub sp, sp, #0xb0
    stp x9, x10, [sp, #0x80]
    str x30, [sp, #0x90]

    ldr w8, [x9, #84]
    ldr w11, [x9, #4084]
    cmp w8, w11
    b.ne .Lbattle_item_done
    sub w8, w8, #1
    cmp w8, #1
    b.hi .Lbattle_item_done
    str w8, [sp, #0xac]

    // Check the same packed live inventory slot the companion displayed.
    ldr x8, [x9, #400]
    cbz x8, .Lbattle_item_done
    ldr x8, [x8]
    cbz x8, .Lbattle_item_done
    ldr x8, [x8]
    cbz x8, .Lbattle_item_done
    ldr x8, [x8, #0x98]
    cbz x8, .Lbattle_item_done
    ldr x8, [x8, #0x58]
    cbz x8, .Lbattle_item_done
    ldr x8, [x8, #0x68]
    cbz x8, .Lbattle_item_done
    ldr x10, [x9, #384]
    add x11, x8, #0x54
    cmp x10, x11
    b.ne .Lbattle_item_done
    ldr w8, [x9, #360]
    cmp w8, #236
    b.ls .Lbattle_item_read
    // Battle Pocket inventory spans 150 aligned entries.
    sub w12, w8, #0x8e0
    cmp w12, #596
    b.hi .Lbattle_item_done
.Lbattle_item_read:
    tst w8, #3
    b.ne .Lbattle_item_done
    ldr w10, [x10, w8, uxtw]
    ldr w11, [x9, #364]
    cmp w10, w11
    b.ne .Lbattle_item_done
    ubfx w8, w11, #15, #15
    cbz w8, .Lbattle_item_done
    and w8, w11, #0x7fff
    cbz w8, .Lbattle_item_done
    str w8, [sp, #0x98]
    ldr x11, [sp, #0x88]
    and w11, w11, #0xff
    cmp w11, #0xff
    b.ne .Lbattle_item_target
    ldr w10, [x9, #360]
    cmp w10, #236
    b.ls .Lbattle_item_done
    // Guard Spec. applies to the side. Singles also use the acting Pokemon
    // implicitly for stat items.
    sub w8, w8, #55
    cmp w8, #7
    b.hi .Lbattle_item_done
    ldr w10, [x9, #4036]
    cbz w10, .Lbattle_item_implicit
    cbnz w8, .Lbattle_item_done
.Lbattle_item_implicit:
    ldr w11, [sp, #0xac]
    ldr w8, [x19, #0x20c]
    lsr w8, w8, w11
    tbnz w8, #0, .Lbattle_item_done
    str w11, [x19, #0x2dc]
    mov w8, #0xff
    strb w8, [x19, #0x2d6]
    b .Lbattle_item_confirm

.Lbattle_item_target:
    // Map the party selection to the engine's current roster order.
    ldr x0, [x19, #0x20]
    cbz x0, .Lbattle_item_done
    ldr x8, [x0, #0x58]
    cbz x8, .Lbattle_item_done
    bl eevee_native_battle_roster
    cbz x0, .Lbattle_item_done
    ldrb w12, [x0, #0x30]
    cmp w12, #6
    b.hi .Lbattle_item_done
    ldr x9, [sp, #0x80]
    ldr w13, [x9, #376]
    ldr w14, [x9, #272]
    mov w11, #-1
    mov w15, wzr
.Lfind_battle_item_target:
    cmp w15, w12
    b.hs .Lbattle_item_target_found
    ldr x16, [x0, w15, uxtw #3]
    cbz x16, .Lnext_battle_item_target
    ldr w17, [x16, #0x70]
    cmp w17, w13
    b.ne .Lnext_battle_item_target
    ldrh w17, [x16, #0x78]
    cmp w17, w14
    b.ne .Lnext_battle_item_target
    cmn w11, #1
    b.ne .Lbattle_item_done
    mov w11, w15
.Lnext_battle_item_target:
    add w15, w15, #1
    b .Lfind_battle_item_target
.Lbattle_item_target_found:
    cmp w11, #5
    b.hi .Lbattle_item_done
    str w11, [sp, #0x9c]
    ldr w8, [x19, #0x20c]
    lsr w8, w8, w11
    tbnz w8, #0, .Lbattle_item_done

    // Stat items use a live battler, rather than the medicine checker on
    // the Bag's party copy. The native action applies the battle effect.
    ldr w8, [x9, #360]
    cmp w8, #236
    b.ls .Lbattle_item_check_medicine
    ldr w8, [sp, #0x98]
    sub w8, w8, #56
    cmp w8, #6
    b.hi .Lbattle_item_done
    ldr w8, [x9, #4036]
    cbz w8, .Lbattle_item_done
    cmp w11, #1
    b.hi .Lbattle_item_done
    ldr x8, [x0, w11, uxtw #3]
    ldrh w8, [x8, #0x7e]
    cbz w8, .Lbattle_item_done
    str w11, [x19, #0x2dc]
    mov w8, #0xff
    strb w8, [x19, #0x2d6]
    b .Lbattle_item_confirm

.Lbattle_item_check_medicine:
    // Use the battle Bag's freshly built Pokémon copy for native eligibility.
    ldr x0, [x19, #0x200]
    cbz x0, .Lbattle_item_done
    ldr x8, [x0]
    ldr x8, [x8, #0x58]
    mov w1, w11
    blr x8
    cbz x0, .Lbattle_item_done
    str x0, [sp, #0xa0]
    ldr x9, [sp, #0x80]
    ldr w8, [x9, #3684]
    str w8, [sp, #0xa8]
    and w1, w8, #0xff
    cmp w1, #0xff
    b.eq .Lbattle_validate_medicine
    cmp w1, #3
    b.hi .Lbattle_item_done
    ldr w8, [sp, #0x98]
    sub w8, w8, #38
    cmp w8, #1
    b.hi .Lbattle_item_done
    bl eevee_native_move_at
    ldr w8, [sp, #0xa8]
    cmp w0, w8, lsr #8
    b.ne .Lbattle_item_done

.Lbattle_validate_medicine:
    mov x0, sp
    ldr w1, [sp, #0x98]
    bl eevee_native_item_construct
    ldr x0, [sp, #0xa0]
    mov x1, sp
    ldrb w2, [sp, #0xa8]
    cmp w2, #0xff
    csel w2, wzr, w2, eq
    bl eevee_native_item_can_use
    tbz w0, #0, .Lbattle_item_done
    ldrb w8, [sp, #0xa8]
    strb w8, [x19, #0x2d6]
    ldr w8, [sp, #0x9c]
    str w8, [x19, #0x2dc]

.Lbattle_item_confirm:
    // Fill the same fields as a native Bag confirmation. The battle script
    // reads them and performs the item effect and inventory consumption.
    ldr w8, [sp, #0x98]
    strh w8, [x19, #0x2d4]
    mov w8, #1
    str w8, [x19, #0x2e0]
    ldp x9, x10, [sp, #0x80]
    add x9, x9, #16
    stlr x10, [x9]

.Lbattle_item_done:
    ldr x30, [sp, #0x90]
    add sp, sp, #0xb0
    b eevee_battle_item_setup_done

.Lopen_native_battle_bag:
    ldr x0, [x19, #0x18]
    b eevee_battle_item_setup_resume

.global eevee_skill_setup
eevee_skill_setup:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    str wzr, [x9, #4076]
    ldr x10, [x9, #232]
    cbz x10, 1f
    str xzr, [x9, #232]
    ldr w11, [x9, #84]
    cbz w11, 1f
    cmp w2, #1
    b.hi 1f
    cbz x1, 1f
    ldr x12, [x0, #0x320]
    cbz x12, 1f
    ldr x12, [x0, #0x20]
    cbz x12, 1f
    sub w11, w10, #0x501
    cmp w11, #3
    b.hi 1f
    ldrb w13, [x1, #0x2e0]
    cmp w11, w13
    b.hs 1f
    mov w13, #20
    umaddl x13, w11, w13, x1
    ldr w14, [x13, #0x294]
    ldr w15, [x9, #92]
    cmp w14, w15
    b.ne 1f
    ldrb w13, [x13, #0x298]
    cbz w13, 1f
    and w13, w3, #1
    str x1, [x0, #0xa8]
    strb w2, [x0, #0xb0]
    strb w13, [x0, #0xb1]
    str wzr, [x0, #0xbc]
    str w14, [x0, #0xc0]
    add w11, w11, #1
    str w11, [x12, #0x70]
    mov w11, #1
    str w11, [x0, #0xb8]
    ldr w11, [x9, #4072]
    str wzr, [x9, #4072]
    and w12, w11, #0xffff
    cmp w12, w14
    b.ne .Lskill_setup_ack
    ubfx w12, w11, #16, #8
    cmp w12, w2
    b.ne .Lskill_setup_ack
    str w11, [x9, #4076]
.Lskill_setup_ack:
    add x9, x9, #16
    stlr x10, [x9]
    ret
1:
    sub sp, sp, #0x60
    b eevee_skill_setup_resume

// The voluntary party selector has initialized its result and battle context.
// Use its native slot eligibility table before creating the party view.
.global eevee_switch_setup
eevee_switch_setup:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr x10, [x9, #240]
    cbnz x10, 1f
    bl eevee_native_party_open
    b 3f
1:
    sub sp, sp, #64
    stp x9, x10, [sp, #32]
    sub w11, w10, #0x601
    str w11, [sp, #48]
    cmp w11, #5
    b.hi 2f
    ldr w12, [x9, #84]
    ldr w13, [x9, #4084]
    cmp w12, w13
    b.ne 2f
    cbz w12, 2f
    ldr w13, [x9, #4036]
    ldrb w12, [x19, #0x345]
    sub w12, w12, #1
    cmp w12, w13
    b.hi 2f
    ldr w12, [x19, #0x340]
    cmp w12, w13
    b.hi 2f
    ldr x12, [x19, #0x20]
    cbz x12, 2f
    ldr x0, [x12, #0x58]
    cbz x0, 2f
    ldr x8, [x0]
    ldr x8, [x8, #0x6b8]
    blr x8
    cbz x0, 2f
    ldrb w12, [x0, #0x30]
    cmp w12, #6
    b.hi 2f
    // Battle swaps the active member into the front of its own party array.
    // Match the field selection to the live member's cached PB7 seed and species.
    ldr x9, [sp, #32]
    ldr w13, [x9, #264]
    ldr w14, [x9, #272]
    mov w11, #-1
    mov w15, wzr
4:
    cmp w15, w12
    b.hs 5f
    ldr x16, [x0, w15, uxtw #3]
    cbz x16, 6f
    ldr w17, [x16, #0x70]
    cmp w17, w13
    b.ne 6f
    ldrh w17, [x16, #0x78]
    cmp w17, w14
    b.ne 6f
    cmn w11, #1
    b.ne 2f
    mov w11, w15
6:
    add w15, w15, #1
    b 4b
5:
    cmp w11, #5
    b.hi 2f
    str w11, [sp, #48]
    ldr x12, [x19, #0x318]
    cbz x12, 2f
    ldrb w13, [x12, #0x19]
    ldrb w14, [x12, #0x1a]
    cmp w13, w14
    b.hs 2f
    ldr w15, [x9, #4036]
    add w15, w15, #1
    cmp w14, w15
    b.hi 2f
    ldr w15, [x9, #4088]
    sub w15, w15, #1
    cmp w11, w15
    b.eq 2f
    add w13, w13, #1
    str w13, [x9, #276]
    mov x0, x19
    mov x1, sp
    bl eevee_native_party_eligibility
    ldr w11, [sp, #48]
    ldr w12, [sp, w11, uxtw #2]
    cbnz w12, 2f
    ldp x9, x10, [sp, #32]
    ldr x12, [x9, #240]
    cmp x10, x12
    b.ne 2f
    str x19, [x9, #248]
    str w11, [x9, #268]
    mov w12, #1
    str w12, [x19, #0x1b0]
    strb w11, [x19, #0x1b4]
    mov w12, #4
    strb w12, [x19, #0x33c]
    add sp, sp, #64
    b 3f
2:
    ldp x9, x10, [sp, #32]
    str xzr, [x9, #240]
    str x10, [x9, #256]
    // Follow the normal cancel path without creating a menu.
    mov w12, #1
    str w12, [x19, #0x11c]
    strb w12, [x19, #0x33c]
    add sp, sp, #64
3:
    b eevee_switch_setup_resume

// Forced replacement uses a separate native task from the command-menu
// switch. Close its party view normally, then consume the selected slot
// through the task's own replacement-count and result transitions.
.global eevee_forced_switch_tick
eevee_forced_switch_tick:
    sub sp, sp, #112
    stp x0, x1, [sp, #32]
    stp x2, x30, [sp, #48]
    stp x20, x21, [sp, #64]
    stp x22, x23, [sp, #80]
    adrp x20, eevee_mailbox
    add x20, x20, :lo12:eevee_mailbox
    str wzr, [x20, #4044]
    ldrb w8, [x19, #0x33c]
    cbnz w8, .Lforced_resume
    ldrb w8, [x19, #0x33d]
    cmp w8, #1
    b.ne .Lforced_resume
    ldr x21, [x19, #0xf8]
    cbz x21, .Lforced_resume
    ldr x22, [x20, #4064]
    cbz x22, .Lforced_available
    ldr x8, [x20, #4048]
    cmp x8, x19
    b.ne .Lforced_clear
    ldr w8, [x21, #0x54]
    cbnz w8, .Lforced_resume
.Lforced_apply:
    ldr w8, [x20, #4056]
    strb w8, [x19, #0x1b4]
    mov w8, #1
    ldrb w9, [x19, #0x345]
    ldrb w10, [x19, #0x344]
    cmp w9, #2
    ccmp w10, #0, #0, eq
    cinc w8, w8, eq
    cinc w8, w8, eq
    str w8, [x19, #0x1b0]
    str xzr, [x20, #4064]
    add x8, x20, #16
    stlr x22, [x8]
    ldp x22, x23, [sp, #80]
    ldp x20, x21, [sp, #64]
    ldp x2, x30, [sp, #48]
    ldp x0, x1, [sp, #32]
    add sp, sp, #112
    b eevee_forced_switch_accept
.Lforced_clear:
    str xzr, [x20, #4064]
.Lforced_available:
    ldr w8, [x21, #0x54]
    cbz w8, .Lforced_resume
    ldr x0, [x19, #0x20]
    cbz x0, .Lforced_resume
    ldr x8, [x0, #0x58]
    cbz x8, .Lforced_resume
    bl eevee_native_battle_roster
    cbz x0, .Lforced_resume
    mov x23, x0
    bl eevee_party_status_snapshot
    mov x0, x19
    mov x1, sp
    bl eevee_native_party_eligibility
    ldrb w22, [x23, #0x30]
    cmp w22, #6
    b.hi .Lforced_resume
    mov w8, wzr
    mov w9, wzr
.Lforced_mask:
    cmp w9, w22
    b.hs .Lforced_publish
    ldr w10, [sp, w9, uxtw #2]
    cbnz w10, .Lforced_next
    ldr x10, [x23, w9, uxtw #3]
    cbz x10, .Lforced_next
    ldrh w10, [x10, #0x7e]
    cbz w10, .Lforced_next
    mov w10, #1
    lsl w10, w10, w9
    orr w8, w8, w10
.Lforced_next:
    add w9, w9, #1
    b .Lforced_mask
.Lforced_publish:
    str w8, [x20, #4044]
    cbz w8, .Lforced_resume
    add x9, x20, #4040
    ldr w10, [x9]
    add w10, w10, #1
    stlr w10, [x9]
    add x9, x20, #8
    ldar x22, [x9]
    and w11, w22, #0xffffff00
    cmp w11, #0xd00
    b.ne .Lforced_resume
    lsr x11, x22, #32
    sub w10, w10, w11
    cmp w10, #4
    b.hi .Lforced_resume
    ldr w12, [x20, #264]
    ldr w13, [x20, #272]
    mov w9, wzr
.Lforced_match:
    cmp w9, #6
    b.hs .Lforced_resume
    lsr w10, w8, w9
    tbz w10, #0, .Lforced_match_next
    ldr x10, [x23, w9, uxtw #3]
    ldr w11, [x10, #0x70]
    cmp w11, w12
    b.ne .Lforced_match_next
    ldrh w11, [x10, #0x78]
    cmp w11, w13
    b.eq .Lforced_request
.Lforced_match_next:
    add w9, w9, #1
    b .Lforced_match
.Lforced_request:
    str w9, [x20, #4056]
    str x19, [x20, #4048]
    str x22, [x20, #4064]
    str xzr, [x20, #8]
    str wzr, [x20, #4044]
.Lforced_resume:
    ldp x22, x23, [sp, #80]
    ldp x20, x21, [sp, #64]
    ldp x2, x30, [sp, #48]
    ldp x0, x1, [sp, #32]
    add sp, sp, #112
    ldrsb w8, [x19, #0x33c]
    b eevee_forced_switch_resume

// These two picker variants each resolve their own live frame before
// consuming input. Close only when their result belongs to the forced task.
.global eevee_forced_close_list
eevee_forced_close_list:
    stp x0, x1, [sp, #-32]!
    str x30, [sp, #16]
    mov x0, x21
    mov x1, x23
    bl .Lforced_close_frame
    ldr x30, [sp, #16]
    ldp x0, x1, [sp], #32
    cbnz w8, .Lforced_list_complete
    ldr w8, [x21, #0x270]
    b eevee_forced_close_list_resume
.Lforced_list_complete:
    b eevee_forced_close_list_done

.global eevee_forced_close_alt
eevee_forced_close_alt:
    stp x0, x1, [sp, #-32]!
    str x30, [sp, #16]
    mov x0, x20
    ldr x23, [x22, #0x78]
    mov x1, x23
    bl .Lforced_close_frame
    ldr x30, [sp, #16]
    ldp x0, x1, [sp], #32
    cbnz w8, .Lforced_alt_complete
    b eevee_forced_close_alt_resume
.Lforced_alt_complete:
    b eevee_forced_close_alt_done

.Lforced_close_frame:
    cbz x0, .Lforced_close_frame_done
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    ldr x9, [x8, #4064]
    cbz x9, .Lforced_close_frame_done
    ldr x10, [x8, #4048]
    add x10, x10, #0x100
    cmp x10, x1
    b.ne .Lforced_close_frame_done
    ldr w9, [x8, #4056]
    str w9, [x1, #0x18]
    str wzr, [x1, #0x1c]
    str x30, [sp, #-16]!
    bl eevee_native_close_party
    ldr x30, [sp], #16
    mov w8, #1
    ret
.Lforced_close_frame_done:
    mov w8, wzr
    ret

// Acknowledge only after the native result writer recorded the chosen slot.
.global eevee_switch_commit
eevee_switch_commit:
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    // Reserve the first accepted replacement, including native menu choices.
    ldr w10, [x9, #84]
    cmp w10, #1
    b.ne .Lswitch_check_touch
    ldr x11, [x19, #0x318]
    ldrb w12, [x11, #0x19]
    cmp w12, #1
    b.ne .Lswitch_check_touch
    ldrb w12, [x11]
    add w12, w12, #1
    str w12, [x9, #4088]
.Lswitch_check_touch:
    ldr x10, [x9, #240]
    cbz x10, 1f
    ldr x11, [x9, #248]
    cmp x11, x19
    b.ne 1f
    str xzr, [x9, #240]
    str xzr, [x9, #248]
    ldr x11, [x19, #0x318]
    ldrb w12, [x11, #0x19]
    ldr w13, [x9, #276]
    cmp w12, w13
    b.ne 2f
    sub w12, w12, #1
    cmp w12, #1
    b.hi 2f
    ldrb w12, [x11, w12, uxtw]
    ldr w11, [x9, #268]
    cmp w11, w12
    b.ne 2f
    add x9, x9, #16
    stlr x10, [x9]
1:
    ldr x0, [x19, #0x20]
    b eevee_switch_commit_resume
2:
    str x10, [x9, #256]
    b 1b

.macro eevee_publish_field_scene_tick
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    ldr w9, [x8, #504]
    add w9, w9, #1
    str w9, [x8, #504]
.endm

// Both field tasks keep ticking through animation and scripted waits.
.macro eevee_field_scene_tick hook, active_limit, frame_size
.global \hook
\hook:
    stp x8, x9, [sp, #-16]!
    ldr w8, [x0, #0x68]
    cmp w8, #\active_limit
    b.hi 1f
    eevee_publish_field_scene_tick
1:
    ldp x8, x9, [sp], #16
    sub sp, sp, #\frame_size
    b \hook\()_resume
.endm

eevee_field_scene_tick eevee_field_event_tick, 3, 0x40
eevee_field_scene_tick eevee_pokecenter_heal_tick, 4, 0xf0

// The native report frames share this update from save entry through close.
.global eevee_save_frame_tick
eevee_save_frame_tick:
    stp x8, x9, [sp, #-16]!
    eevee_publish_field_scene_tick
    ldp x8, x9, [sp], #16
    str x19, [sp, #-0x20]!
    b eevee_save_frame_tick_resume

// The text renderer handles page breaks and some message endings. A field
// message can also wait in the field event that closes the window.
.macro eevee_message_hook hook, owner, enabled, confirm, wait
.global \hook
\hook:
    stp x1, x2, [sp, #-32]!
    str x30, [sp, #16]
    mov x1, \owner
    \enabled
    bl .Lmessage_input
    ldr x30, [sp, #16]
    ldp x1, x2, [sp], #32
    tbz w0, #0, 1f
    b \confirm
1:
    b \wait
.endm

.macro eevee_renderer_message_enabled
    ldrb w2, [x1, #0x17b]
.endm

.macro eevee_field_message_enabled
    // Defer to the field event's native A/B check only while a final page
    // was observed in the field message window during the last few frames.
    adrp x2, eevee_mailbox
    add x2, x2, :lo12:eevee_mailbox
    ldr w30, [x2, #492]
    cbz w30, 2f
    ldr w30, [x2, #500]
    ldr w2, [x2, #352]
    sub w2, w2, w30
    lsr w2, w2, #2
    cbnz w2, 2f
    mov w2, #1
    b 3f
2:
    mov w2, wzr
3:
.endm

eevee_message_hook eevee_message_page_input, x20, eevee_renderer_message_enabled, eevee_message_page_confirm, eevee_message_page_wait
eevee_message_hook eevee_message_end_input, x19, eevee_renderer_message_enabled, eevee_message_end_confirm, eevee_message_end_wait
eevee_message_hook eevee_field_message_close, x19, eevee_field_message_enabled, eevee_field_message_confirm, eevee_field_message_wait

// The catch summary and result text each have a dedicated confirm check.
.macro eevee_result_message_enabled
    mov w2, #1
.endm

.macro eevee_catch_dex_enabled
    // The registration view owns this dismiss mode even after capture ends.
    // Give any queued native input priority over a companion tap.
    ldr w2, [x1, #0x24c]
    cmn w2, #1
    cset w2, eq
.endm

eevee_message_hook eevee_catch_summary, x19, eevee_result_message_enabled, eevee_catch_summary_confirm, eevee_catch_summary_wait
eevee_message_hook eevee_catch_result_text, x19, eevee_result_message_enabled, eevee_catch_result_text_confirm, eevee_catch_result_text_wait
eevee_message_hook eevee_catch_dex, x19, eevee_catch_dex_enabled, eevee_catch_dex_confirm, eevee_catch_dex_wait


// The new-entry sequence has a separate A/B wait after its opening animation.
eevee_message_hook eevee_dex_registration, x19, eevee_result_message_enabled, eevee_dex_registration_pressed, eevee_dex_registration_wait

// The demo sequence checks A/B again after its message window has finished.
// Match the evolution message table so other sequences keep their own input.
.macro eevee_evolution_message_enabled
    ldr x2, [x1, #0x338]
    ldr x30, .Levolution_message_table
    cmp x2, x30
    b.ne 2f
    ldr x2, [x1, #0x340]
    ldr x30, .Levolution_message_table + 8
    cmp x2, x30
    b.ne 2f
    ldr x2, [x1, #0x348]
    ldr x30, .Levolution_message_table + 16
    cmp x2, x30
2:
    cset w2, eq
.endm

eevee_message_hook eevee_evolution_message, x20, eevee_evolution_message_enabled, eevee_evolution_message_pressed, eevee_evolution_message_wait

.balign 8
.Levolution_message_table:
    .asciz "common/shinka_demo.dat"
    .balign 8

// The level-up update latches physical A/B, then checks it only after the
// animations have settled. Treat a tap as input at that last check.
.macro eevee_level_up_wait hook, confirm, wait
.global \hook
\hook:
    stp x0, x1, [sp, #-32]!
    stp x2, x30, [sp, #16]
    mov w0, w8
    mov x1, x19
    mov w2, #1
    bl .Lmessage_input
    mov w8, w0
    ldp x2, x30, [sp, #16]
    ldp x0, x1, [sp], #32
    cbz w8, 1f
    b \confirm
1:
    b \wait
.endm

eevee_level_up_wait eevee_level_up_exp, eevee_level_up_exp_confirm, eevee_level_up_exp_wait
eevee_level_up_wait eevee_level_up_stats, eevee_level_up_stats_confirm, eevee_level_up_stats_wait

.global eevee_field_message_update
eevee_field_message_update:
    ldr x0, [x19, #0x68]
    stp x8, x9, [sp, #-32]!
    stp x10, x11, [sp, #16]
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    str wzr, [x8, #492]
    cbz x0, .Lfield_message_resume
    ldr w9, [x0, #0x60]
    cbz w9, .Lfield_message_resume
    cmp w9, #6
    b.hi .Lfield_message_resume
    ldr w10, [x8, #488]
    add w10, w10, #1
    str w10, [x8, #488]
    b.ne .Lfield_message_resume
    ldr w10, [x0, #0x90]
    cbnz w10, .Lfield_message_resume
    ldr w10, [x0, #0xbc]
    cmp w10, #2
    b.ne .Lfield_message_resume
    ldr w10, [x8, #352]
    str w10, [x8, #500]
    mov w10, #1
    str w10, [x8, #492]
.Lfield_message_resume:
    ldp x10, x11, [sp, #16]
    ldp x8, x9, [sp], #32
    b eevee_field_message_update_resume

.global eevee_battle_message_update
eevee_battle_message_update:
    ldrb w8, [x19, #0x268]
    cbz w8, .Lbattle_message_resume
    stp x9, x10, [sp, #-16]!
    adrp x9, eevee_mailbox
    add x9, x9, :lo12:eevee_mailbox
    ldr w10, [x9, #496]
    add w10, w10, #1
    str w10, [x9, #496]
    ldp x9, x10, [sp], #16
.Lbattle_message_resume:
    b eevee_battle_message_update_resume

.Lmessage_input:
    stp x8, x9, [sp, #-32]!
    stp x10, x11, [sp, #16]
    adrp x8, eevee_mailbox
    add x8, x8, :lo12:eevee_mailbox
    add x10, x8, #468
    cbz w2, .Lmessage_invalidate_owner
    tbnz w0, #0, .Lmessage_invalidate_owner
    ldr x9, [x8, #480]
    eor x9, x9, x1
    cbnz x9, .Lmessage_publish
    ldr w11, [x10]
    cbz w11, .Lmessage_publish
    add x9, x8, #472
    ldar w9, [x9]
    eor w9, w9, w11
    cbnz w9, .Lmessage_publish
    mov w0, #1
    b .Lmessage_invalidate
.Lmessage_publish:
    ldr w9, [x8, #464]
    add w9, w9, #1
    cbnz w9, .Lmessage_store
    mov w9, #1
.Lmessage_store:
    str w9, [x8, #464]
    str x1, [x8, #480]
    stlr w9, [x10]
    b .Lmessage_return
.Lmessage_invalidate_owner:
    ldr x9, [x8, #480]
    eor x9, x9, x1
    cbnz x9, .Lmessage_return
.Lmessage_invalidate:
    stlr wzr, [x10]
    str xzr, [x8, #480]
.Lmessage_return:
    ldp x10, x11, [sp, #16]
    ldp x8, x9, [sp], #32
    ret
