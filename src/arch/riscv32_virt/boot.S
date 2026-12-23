/*
 * METRON RISC-V 32-bit boot entry for QEMU virt (-bios none).
 *
 * QEMU starts executing at 0x80000000 in M-mode with interrupts
 * disabled and no runtime environment. Establish gp/sp, clear .bss,
 * then enter the portable kernel.
 */
    .section .text.boot
    .globl _start
    .type _start, @function
_start:
    /* No interrupts, no FPU, no traps yet. */
    csrw    mie, zero
    csrw    mstatus, zero
    csrw    mtvec, zero

    /* gp for small-data addressing, tp unused. */
    .option push
    .option norelax
    la      gp, __global_pointer$
    .option pop
    mv      tp, zero

    la      sp, _boot_stack_top

    /* Clear .bss. */
    la      t0, _bss_start
    la      t1, _bss_end
1:
    bgeu    t0, t1, 2f
    sw      zero, 0(t0)
    addi    t0, t0, 4
    j       1b
2:
    call    mt_kernel_init
    call    mt_app_main
    call    mt_kernel_start

    /* mt_kernel_start never returns on the target. */
3:
    wfi
    j       3b
    .size _start, . - _start
