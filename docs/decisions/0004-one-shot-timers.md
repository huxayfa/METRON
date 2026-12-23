# ADR 0004: One-shot (tickless) timer programming

- Status: accepted
- Date: 2026-12-23

## Context

Two classic timer models:

1. **Periodic tick**: a fixed-frequency interrupt updates time and drives
   the scheduler; simple but wastes interrupts when idle and quantizes
   delays to the tick.
2. **One-shot / deadline-driven**: program the hardware for the earliest
   deadline; no interrupt when nothing is pending; exact deadlines.

## Decision

Program the CLINT timer one-shot to the earliest armed deadline
(`mt_timer_reprogram`). The simulator's virtual clock follows the same
deadline list, so both ports share the kernel logic. Periodic release of
tasks is expressed as periodic *timers*, not a global tick.

## Rationale

- Delays are honored with hardware resolution (100 ns on QEMU virt)
  rather than a tick period.
- Idle costs no interrupts.
- The same code path handles sleeping, timeouts, periodic releases and
  round-robin quanta.

## Consequences

- Every timer insertion/cancellation reprograms the hardware; the timer
  list is O(n) sorted (bounded, documented).
- Periodic timers skip whole periods when late, which is visible as
  lateness (no burst).
- A periodic-tick comparison mode is not implemented in the kernel; the
  design trade-off is documented instead. Round-robin still works because
  it is implemented as a one-shot quantum timer.
