/*
 * METRON linker script for the RISC-V 32-bit QEMU virt machine.
 *
 * RAM starts at 0x80000000 (see docs/target-platform.md). The boot
 * stack lives at the end of the image; task stacks are static arrays
 * in .bss.
 */
OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY
{
    RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 128M
}

SECTIONS
{
    . = 0x80000000;

    .text : {
        *(.text.boot)
        *(.text .text.*)
    } > RAM

    .rodata : {
        *(.rodata .rodata.*)
        *(.srodata .srodata.*)
    } > RAM

    .data : {
        *(.data .data.*)
        *(.sdata .sdata.*)
    } > RAM

    .bss : {
        _bss_start = .;
        *(.bss .bss.*)
        *(.sbss .sbss.*)
        *(COMMON)
        . = ALIGN(8);
        _bss_end = .;
    } > RAM

    /* Small-data anchor for gp-relative addressing. */
    . = ALIGN(16);
    __global_pointer$ = . + 0x800;

    /* Boot stack (the trap path after task start uses task stacks). */
    . = ALIGN(16);
    _boot_stack_bottom = .;
    . += 16K;
    _boot_stack_top = .;

    _image_end = .;
}
