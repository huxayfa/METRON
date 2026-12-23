# ADR 0003: Non-nested interrupts

- Status: accepted
- Date: 2026-12-23

## Context

RISC-V traps clear `mstatus.MIE` on entry. A kernel may re-enable
interrupts inside handlers to allow nesting (better latency for
high-priority interrupts) or keep them disabled (simpler reasoning,
bounded handler-only latency).

## Decision

Keep interrupts disabled for the entire trap handler; they are
re-enabled only by `mret` restoring the interrupted task's state.

## Rationale

- Handler code, deferred work and scheduler bookkeeping run without
  concurrent interrupt interleaving: every kernel data structure is
  protected by the trap itself, and no re-entrancy analysis is needed.
- The wait-list/ready-queue invariants stay simple to state and test.
- For a small research kernel, predictable and easy to verify wins over
  latency optimality.

## Consequences

- A long handler delays all interrupts: handlers must be short and
  push work to the deferred queue.
- Worst-case interrupt latency includes the longest handler plus the
  deferred batch, not just hardware entry.
- Nested interrupts remain future work and would need separate stack
  and locking analysis.
