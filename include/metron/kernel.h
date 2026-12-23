/*
 * METRON kernel lifecycle and diagnostics.
 */
#ifndef METRON_KERNEL_H
#define METRON_KERNEL_H

#include "metron/arch.h"
#include "metron/config.h"
#include "metron/types.h"

/* Initialize all kernel subsystems. Call once at boot, before
 * creating tasks. Interrupts are disabled afterwards. */
mt_status_t mt_kernel_init(void);

/* Start the scheduler and the idle task. On the target this never
 * returns; on the host simulator it returns when the system is
 * quiescent so the test harness can inspect state. */
void mt_kernel_start(void);

/* True after mt_kernel_start() has been called. */
bool mt_kernel_running(void);

/* Monotonic kernel counters. */
uint64_t mt_kernel_switch_count(void);
uint64_t mt_kernel_preemption_count(void);
uint64_t mt_kernel_deadline_miss_count(void);

/* Fatal kernel error: report, trace, and halt. In the host simulator
 * a test harness may intercept this via mt_sim_set_panic_jmp(). */
void mt_panic(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

/* ---- console output ------------------------------------------------ */

void mt_puts(const char *s);
void mt_putc(char c);
/* Minimal formatted output: %s %c %d %u %x %l (decimal), %p, %% */
void mt_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif /* METRON_KERNEL_H */
