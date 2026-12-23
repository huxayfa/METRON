/*
 * METRON RISC-V 32-bit trap entry/exit and frame restore.
 *
 * Trap frame (136 bytes, 34 words), matching struct mt_trap_frame in
 * arch.c:
 *   word 0        x1  (ra)
 *   word 1        x2  (sp at trap time)
 *   word i-1      xi  for i in 3..31
 *   word 31       mepc
 *   word 32       mstatus
 *   word 33       padding
 *
 * On trap: save the full register state on the current stack, run the C
 * handler (which may return a different frame address), then restore
 * that frame and mret. A context switch is therefore just "the handler
 * chose another task's saved frame".
 */
    .section .text
    .align 4
    .globl mt_trap_entry
    .type mt_trap_entry, @function
mt_trap_entry:
    addi    sp, sp, -136

    sw      x1, 0(sp)
    sw      x3, 8(sp)
    sw      x4, 12(sp)
    sw      x5, 16(sp)
    sw      x6, 20(sp)
    sw      x7, 24(sp)
    sw      x8, 28(sp)
    sw      x9, 32(sp)
    sw      x10, 36(sp)
    sw      x11, 40(sp)
    sw      x12, 44(sp)
    sw      x13, 48(sp)
    sw      x14, 52(sp)
    sw      x15, 56(sp)
    sw      x16, 60(sp)
    sw      x17, 64(sp)
    sw      x18, 68(sp)
    sw      x19, 72(sp)
    sw      x20, 76(sp)
    sw      x21, 80(sp)
    sw      x22, 84(sp)
    sw      x23, 88(sp)
    sw      x24, 92(sp)
    sw      x25, 96(sp)
    sw      x26, 100(sp)
    sw      x27, 104(sp)
    sw      x28, 108(sp)
    sw      x29, 112(sp)
    sw      x30, 116(sp)
    sw      x31, 120(sp)

    /* Original sp (the frame base plus its size). */
    addi    t0, sp, 136
    sw      t0, 4(sp)

    csrr    t0, mepc
    sw      t0, 124(sp)
    csrr    t0, mstatus
    sw      t0, 128(sp)

    mv      a0, sp
    call    mt_trap_handler

    /* a0 = frame to resume */
    j       mt_arch_resume
    .size mt_trap_entry, . - mt_trap_entry

/*
 * Restore a saved frame and return from the trap. Also used to start
 * the first task and to resume after a switch.
 */
    .align 4
    .globl mt_arch_resume
    .type mt_arch_resume, @function
mt_arch_resume:
    mv      sp, a0

    lw      t0, 124(sp)
    csrw    mepc, t0
    lw      t0, 128(sp)
    csrw    mstatus, t0

    lw      x1, 0(sp)
    lw      x3, 8(sp)
    lw      x4, 12(sp)
    lw      x5, 16(sp)
    lw      x6, 20(sp)
    lw      x7, 24(sp)
    lw      x8, 28(sp)
    lw      x9, 32(sp)
    lw      x10, 36(sp)
    lw      x11, 40(sp)
    lw      x12, 44(sp)
    lw      x13, 48(sp)
    lw      x14, 52(sp)
    lw      x15, 56(sp)
    lw      x16, 60(sp)
    lw      x17, 64(sp)
    lw      x18, 68(sp)
    lw      x19, 72(sp)
    lw      x20, 76(sp)
    lw      x21, 80(sp)
    lw      x22, 84(sp)
    lw      x23, 88(sp)
    lw      x24, 92(sp)
    lw      x25, 96(sp)
    lw      x26, 100(sp)
    lw      x27, 104(sp)
    lw      x28, 108(sp)
    lw      x29, 112(sp)
    lw      x30, 116(sp)
    lw      x31, 120(sp)
    lw      sp, 4(sp)
    mret
    .size mt_arch_resume, . - mt_arch_resume
