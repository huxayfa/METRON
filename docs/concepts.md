# METRON concepts: real-time systems fundamentals

This document connects each concept to the code, tests or experiments
that realize it. Claims are tagged:

- **Theory** -- background, not specific to METRON.
- **Implemented** -- realized in this repository (with location).
- **Measured** -- observed by an actual run (with source).
- **Future** -- not implemented.

## Hard, firm and soft real-time

**Theory.** A *hard* real-time system must meet every deadline (a miss is
a failure); *firm* systems may miss occasionally with degraded value; in
*soft* systems lateness only reduces quality.

**Implemented.** METRON provides the mechanisms to build such systems
(priorities, deadlines, timers) and can *count* misses, but it makes no
hard real-time guarantee by itself. The periodic model records misses
per job.

## Preemptive scheduling

**Theory.** A scheduler decides which runnable task executes; preemptive
means the decision can interrupt a running task.

**Implemented.** `src/scheduler/sched.c`; preemption on wake-up when a
higher-priority task becomes ready. On the target this happens in the
trap return path (`src/arch/riscv32_virt/arch.c`).

**Measured.** `tests/integration/test_preempt.c` (exact preemption
instant in the simulator), target smoke test (timer preemption on QEMU).

## Fixed-priority scheduling

**Theory.** Every task has a static priority; the highest-priority ready
task runs.

**Implemented.** Ready bitmap + per-priority FIFO queues; larger numeric
priority = more urgent; idle at 0.

**Measured.** `sched_n*` experiments (switches and response times as task
count grows); `eq_rr_*` (equal-priority ordering).

A fixed-priority scheduler alone does not guarantee deadlines.

## Rate-monotonic scheduling

**Theory.** For periodic tasks with `D = T`, assigning higher priority to
shorter periods is optimal among fixed-priority assignments; Liu &
Layland's utilization bound is `n(2^(1/n) - 1)`.

**Implemented.** The kernel accepts any priority assignment; the Python
tooling assigns RM/DM (`tools/taskset_gen.py`) and computes the bound
(`tools/rta.py`).

**Measured.** `miss_u*`: misses stay 0 through 80 % utilization for the
tested set and appear at 85/90/95 % (2/2/4 misses), consistent with the
RM bound (0.743 for n=5) being sufficient, not necessary.

## Response-time analysis

**Theory.** For preemptive fixed priority, the worst-case response time is
the least fixed point of `R = C + B + sum(ceil(R/T_j) C_j)` over
higher-priority tasks.

**Implemented.** `tools/rta.py`; cross-checked against an independent
discrete-event model (`tools/sched_model.py`) in
`tests/python/test_rta.py`.

**Not claimed.** RTA numbers are bounds under a model, not measurements.
WCET inputs are assumed.

## Context switching

**Theory.** Saving one task's execution state and restoring another's
has a cost that counts against schedulability.

**Implemented.** Target: single trap-frame representation in
`trap.S`; every switch is a trap return. Simulator: `swapcontext`.
Per-task statistics count switches (`mt_task_get_stats`).

**Measured.** `pingpong_per_switch_ns` on QEMU (~193 us per switch in
emulation -- an emulator artifact, not silicon).

## Interrupt handling and latency

**Theory.** Interrupt latency is the time from an event until its handler
runs; it adds to every task's response time.

**Implemented.** Non-nested M-mode traps; bounded handlers; deferred work.
See [interrupt-model.md](interrupt-model.md).

**Measured.** Timer lateness and dispatch lateness percentiles on QEMU
(hundreds of microseconds, 100 ns resolution).

## Monotonic clocks

**Theory.** A clock that never goes backwards can order events and
measure intervals; wall-clock time cannot be used for scheduler
correctness.

**Implemented.** `mt_time_t` ns counter, wrap-safe comparisons
(`include/metron/types.h`), CLINT `mtime` on target, virtual clock in the
simulator.

**Measured.** `tests/unit/test_time.c`, `tests/failure/test_timer_wrap.c`
(sleep across the 2^64 wrap).

## Timer resolution and jitter

**Theory.** A timer cannot fire before its deadline and usually fires
some time after; jitter is the distribution of that lateness.

**Implemented.** One-shot deadline programming, sorted timer list,
lateness statistics (`mt_timer_stats`).

**Measured.** `timer_lateness_ns_*` (QEMU: min 79.6 us, median 230.7 us,
p99 606.6 us, max 970 us in the recorded run).

## Deadline semantics

**Theory.** A relative deadline is the latest allowed completion time for
a job; `D <= T` is required by the classic RTA model.

**Implemented.** Per-job absolute deadline, three detection points,
counted once per job; rejected when `D > T`.

## Priority inversion and inheritance

**Theory.** A high-priority task can wait for a low-priority holder that
is preempted by an unrelated medium task. Priority inheritance boosts the
holder while it blocks a higher-priority waiter.

**Implemented.** Mutex PI with cascade over held mutexes; semaphores
deliberately without PI.

**Measured.** Simulation: high task wait 19600 ns without PI vs 4500 ns
with PI. Target smoke test asserts the release-before-medium ordering.

## Critical sections

**Theory.** Code that must run atomically with respect to interrupts/
scheduling; must be short.

**Implemented.** `mt_arch_irq_save/restore` (exact `mstatus` restore on
target); documented rule that time does not advance inside them in the
simulator.

## Stack management

**Implemented.** Fixed slots, fill pattern, canary, high-water scan,
check at every scheduling point, panic on corruption. Limits documented
in [memory-model.md](memory-model.md).

## Deferred interrupt processing

**Theory.** Move non-urgent work out of interrupt context to bound
latency.

**Implemented.** Bounded FIFO, batch draining, counted overflow.

**Measured.** `defer_*` experiment: 64 accepted, 10 refused and counted
when saturated, all accepted items executed.

## Execution tracing

**Implemented.** 16-byte events in a bounded ring, counted loss, CSV
export, Python timeline reconstruction (`tools/trace_analyze.py`).

**Measured.** `trace_overhead_per_event_ns` on QEMU (~6.6 us per event in
emulation; dominated by MMIO timestamp reads under QEMU).

## Measurement uncertainty and WCET

**Theory.** Every measurement has resolution and noise; a finite sample
is not a bound.

**Implemented.** Metadata capture, percentile method documented, no WCET
claims anywhere. See [benchmark-methodology.md](benchmark-methodology.md)
and [timing-model.md](timing-model.md).

## Future topics

- Stack guard via PMP/MPU, nested interrupts, EDF, server tasks for
  aperiodic work, SMP, formal verification of the scheduler model.
