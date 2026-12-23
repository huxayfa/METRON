/*
 * RISC-V 32-bit QEMU virt platform constants.
 */
#ifndef METRON_RISCV32_PLATFORM_H
#define METRON_RISCV32_PLATFORM_H

#include <stdint.h>

/* QEMU virt memory map (see docs/target-platform.md). */
#define MT_UART0_BASE 0x10000000u
#define MT_CLINT_BASE 0x02000000u
#define MT_CLINT_MSIP 0x0000u  /* 4 bytes per hart */
#define MT_CLINT_MTIMECMP 0x4000u
#define MT_CLINT_MTIME 0xBFF8u
#define MT_TEST_FINISHER 0x00100000u

/* QEMU virt timer frequency: 10 MHz (1 tick = 100 ns). */
#define MT_TIMEBASE_HZ 10000000u
#define MT_NS_PER_TICK (1000000000u / MT_TIMEBASE_HZ)

/* mstatus / mie bits used by the port. */
#define MT_MSTATUS_MIE (1u << 3)
#define MT_MSTATUS_MPIE (1u << 7)
#define MT_MSTATUS_MPP_MASK (3u << 11)
#define MT_MSTATUS_MPP_M (3u << 11)
#define MT_MIE_MSIE (1u << 3)
#define MT_MIE_MTIE (1u << 7)
#define MT_MIE_MEIE (1u << 11)

/* Trap causes. */
#define MT_CAUSE_ILLEGAL_INSN 2
#define MT_CAUSE_BREAKPOINT 3
#define MT_CAUSE_LOAD_FAULT 5
#define MT_CAUSE_STORE_FAULT 7
#define MT_CAUSE_ECALL_M 11
#define MT_CAUSE_M_TIMER_IRQ 7
#define MT_CAUSE_M_SOFT_IRQ 3
#define MT_CAUSE_M_EXT_IRQ 11

void mt_uart_init(void);
void mt_uart_putc(char c);

uint64_t mt_clint_time_ticks(void);
uint64_t mt_clint_time_ns(void);
void mt_clint_set_mtimecmp(uint64_t ticks);
void mt_clint_trigger_soft_irq(void);
void mt_clint_clear_soft_irq(void);

#endif /* METRON_RISCV32_PLATFORM_H */
