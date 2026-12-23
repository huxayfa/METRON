/*
 * METRON compile-time configuration.
 *
 * Every constant can be overridden by the build system (-DMETRON_...).
 * The defaults are sized for the RV32 QEMU virt target and the host
 * simulator, which are the only supported platforms (see
 * docs/target-platform.md).
 */
#ifndef METRON_CONFIG_H
#define METRON_CONFIG_H

/* Maximum number of simultaneously existing tasks, including idle. */
#ifndef METRON_MAX_TASKS
#define METRON_MAX_TASKS 16
#endif

/* Number of distinct priorities. Priorities are 0..MAX-1; 0 is the
 * lowest priority and is reserved for the idle task. */
#ifndef METRON_MAX_PRIORITIES
#define METRON_MAX_PRIORITIES 32
#endif

/* Maximum number of timer objects that can be active at once. */
#ifndef METRON_MAX_TIMERS
#define METRON_MAX_TIMERS 32
#endif

/* Per-task stack slot size in bytes (static allocation, one slot per task).
 * Host stacks must hold libc frames for the simulator; target stacks are
 * sized for the kernel and test workloads. */
#ifndef METRON_TASK_STACK_SIZE
#if defined(__riscv)
#define METRON_TASK_STACK_SIZE 4096
#else
#define METRON_TASK_STACK_SIZE 65536
#endif
#endif

/* Stack of the idle task. */
#ifndef METRON_IDLE_STACK_SIZE
#if defined(__riscv)
#define METRON_IDLE_STACK_SIZE 2048
#else
#define METRON_IDLE_STACK_SIZE 16384
#endif
#endif

/* Smallest stack a task may request. */
#ifndef METRON_STACK_MIN
#define METRON_STACK_MIN 512
#endif

/* Size of the bounded kernel heap arena (bytes). */
#ifndef METRON_HEAP_SIZE
#define METRON_HEAP_SIZE (16 * 1024)
#endif

/* Number of trace ring-buffer entries. Each entry is 16 bytes. */
#ifndef METRON_TRACE_SIZE
#define METRON_TRACE_SIZE 2048
#endif

/* Deferred-work queue capacity (entries). */
#ifndef METRON_DEFER_QUEUE_SIZE
#define METRON_DEFER_QUEUE_SIZE 64
#endif

/* Maximum deferred work items drained per interrupt exit. */
#ifndef METRON_DEFER_DRAIN_BATCH
#define METRON_DEFER_DRAIN_BATCH 8
#endif

/* Maximum number of registered interrupt handlers. */
#ifndef METRON_MAX_IRQS
#define METRON_MAX_IRQS 32
#endif

/* Round-robin quantum in nanoseconds for equal-priority tasks.
 * 0 disables round-robin (strict FIFO among equal priorities). */
#ifndef METRON_RR_QUANTUM_NS
#define METRON_RR_QUANTUM_NS 1000000ULL /* 1 ms */
#endif

/* Task name buffer, including the terminating NUL. */
#ifndef METRON_TASK_NAME_MAX
#define METRON_TASK_NAME_MAX 16
#endif

/* Fill pattern used for stack high-water measurement. */
#define METRON_STACK_FILL 0xA5A5A5A5u

#endif /* METRON_CONFIG_H */
