/* The renderer already ran its stock ENTRY before reaching this bridge. */
    .section .stock_render_entry,"ax"
    .align 4
    .global stock_render_entry
stock_render_entry:
    mov.n a10, a2
    movi a8, stock_try_render_music
    callx8 a8
    bnez a10, .Ldone

    /* Replay the stock instructions replaced by the jump. */
    beqz a2, .Ldone
    mov.n a10, a2
    movi a8, stock_obj_clear_children
    callx8 a8
    movi a6, stock_ride_layout
    movi a9, 14
    movi a15, stock_render_continue
    jx a15
.Ldone:
    retw.n

/* Extract this section as the replacement at 0x4208b88b. */
    .section .stock_render_patch,"ax"
    .begin no-transform
    movi a8, 0x423
    slli a8, a8, 8
#ifdef CC700_STOCK_BLUEDROID
    addi a8, a8, -10
#else
    addi a8, a8, -11
#endif
    slli a8, a8, 12
    jx a8
    nop.n
    .end no-transform

#ifdef CC700_POWER_KEY_CONTROLS
    .section .stock_power_key_entry,"ax"
    .align 4
    .global stock_power_key_entry
stock_power_key_entry:
    addi a10, a1, 28
    movi a8, stock_music_key_queue_receive
    callx8 a8
    bnei a10, 1, .Lno_key
    movi a8, stock_key_queue_has_event
    jx a8
.Lno_key:
    movi a8, stock_key_queue_no_event
    jx a8

    .section .stock_power_key_patch,"ax"
    .begin no-transform
    movi a8, 0x423
    slli a8, a8, 8
    addi a8, a8, -9
    slli a8, a8, 12
    jx a8
    .end no-transform
#endif

