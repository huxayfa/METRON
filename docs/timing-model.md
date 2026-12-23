# METRON timing model

Status: implemented. Timekeeping, deadlines and timers are real kernel
code; measurement claims are limited to what the two platforms can
actually observe.

## 1. Monotonic clock

- `mt_time_t` is a 64-bit unsigned nanosecond counter.
- `mt_clock_now()` returns `mt_arch_time_now()`; it never goes
  backwards and is never adjusted to wall-clock time.
- All comparisons use signed-difference arithmetic
  (`mt_time_reached`, `mt_time_before` in
  `include/metron/types.h`), so a counter wrap does not invert an
  ordering as long as the compared instants are less than 2^63 ns
  (~292 years) apart.
- The timer API rejects delays beyond `METRON_MAX_SLEEP_NS` (2^63-1).
- One documented sentinel limitation: an absolute deadline of exactly 0
  means "timer disarmed"; a wrapped deadline that computes to exactly 0
  cannot be represented (one instant per 2^64 ns). The wraparound test
  uses a value that wraps to 999 to stay clear of the sentinel.

Sources:

| Port | Source | Resolution |
|---|---|---|
| RISC-V32 QEMU | CLINT `mtime`, 10 MHz | 100 ns |
| Host simulator | virtual clock advanced at checkpoints/idle | 1 ns (modeled) |

## 2. Timer subsystem

`src/timer/timer.c` keeps a singly-linked list sorted by absolute deadline
(stable: equal deadlines expire in insertion order). Insertion is O(n)
for n <= METRON_MAX_TIMERS + kernel timers; a heap is the documented next
step if that grows.

- The hardware timer is programmed **one-shot** for the earliest
  deadline (`mt_arch_timer_set`); this is a tickless design.
- `mt_timer_start(timer, delay, period, fn, arg)` arms or re-arms;
  `mt_timer_cancel` removes; both are IRQ-safe.
- Timer callbacks run in **interrupt context** and must be short and
  non-blocking. They may arm/cancel timers (the expired timer is removed
  before its callback runs).
- A periodic timer that falls behind advances its deadline by whole
  periods until it is in the future: it never bursts, and the skipped
  periods show up as lateness.
- `mt_delay(ns)` blocks the caller with a timeout; the timeout wake-up
  is the *normal* completion of a sleep. `mt_sleep_until(deadline)` is
  the absolute form.
- Task wait timers (sleep/timeout), periodic release timers and deadline
  timers are kernel-owned timers embedded in the TCB; they do not
  consume the user timer pool (`METRON_MAX_TIMERS`).

## 3. Deadline semantics

A job's absolute deadline is `release + relative_deadline`. It is
checked at three points, and a miss is counted exactly once per job:

1. the deadline timer fires while the job is still active,
2. `mt_task_job_complete()` is called late,
3. the next release arrives while the job is still active.

See [scheduling-model.md](scheduling-model.md) §5 for the one
outstanding-job model.

## 4. Jitter and lateness

- **Timer lateness** = `actual interrupt time - programmed deadline`,
  recorded by the timer ISR (`mt_timer_get_stats`, samples in the
  target benchmark).
- **Dispatch lateness** = time from a sleep deadline until the woken
  task actually runs.
- Both are reported with min/median/p95/p99/max over recorded samples.

On the simulator, lateness is exactly 0 by construction (events fire at
their virtual deadline): this is a property of the model, and the
simulation experiment records it as such.

On QEMU RISC-V32, `mtime` advances with host real time while the guest
runs, so lateness reflects emulator scheduling and trap overhead, not
silicon timer behavior. Recorded values (see
`experiments/results/results.json`) are in the hundreds of
microseconds; they are emulation measurements with 100 ns resolution.

## 5. Measurement uncertainty

- mtime resolution: 100 ns (10 MHz); all target numbers are quantized.
- QEMU does not model pipelines, caches or bus contention; lateness
  distributions are dominated by emulation, not by kernel logic.
- The host simulator's "time" is a model parameter (checkpoint cost),
  not a measurement: simulation results describe *policy*, not speed.
- Percentiles use the nearest-rank method on sorted samples
  (`tools/stats.py`); the method is part of the reported methodology.

## 6. Worst-case execution time

METRON does not claim any WCET numbers. Measured execution times are
samples, not bounds; a finite benchmark cannot establish a formal WCET
bound. The RTA tool takes WCETs as *inputs* and clearly labels them as
assumed values.

## 7. Evidence

- Unit: `tests/unit/test_time.c` (wrap-safe comparisons).
- Failure: `tests/failure/test_timer_wrap.c` (sleep across 2^64).
- Integration: `tests/integration/test_sleep.c`, `test_periodic.c`,
  `test_defer.c`.
- Target: `tests/target/target_smoke.c` (timer IRQs observed),
  `benchmarks/target/target_bench.c` (lateness percentiles).
- Experiments: `timer_lateness_ns_*`, `dispatch_lateness_ns_*` in
  `experiments/results/`.
