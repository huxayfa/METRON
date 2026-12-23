# ADR 0002: Trap-frame based context switching on the target

- Status: accepted
- Date: 2026-12-23

## Context

On RISC-V, a context switch can be implemented with a dedicated
callee-saved-register switch routine (like a typical `cpu_switch_to`)
or by saving/restoring full trap frames.

## Decision

Use a single saved representation: the full 136-byte trap frame
(31 registers + `mepc` + `mstatus` + padding) stored on the task's own
stack. All scheduling operations that need to switch do so by trapping
(`ecall`) and letting the trap handler return the address of the frame
to resume. Interrupt-driven preemption uses the same path.

## Rationale

- One mechanism instead of two: no separate "yield switch" and
  "interrupt switch" paths to keep in sync.
- The interrupted state is exactly what `mret` needs: restoring a frame
  returns to the task with its original `MIE`, `MPIE`, `MPP`.
- Simpler reasoning about correctness: a task's saved context is always
  on its own stack, and a blocked task's frame is simply never selected.
- The cost (saving all registers even for a voluntary switch) is
  irrelevant at this scale and keeps the code small.

## Consequences

- `mt_arch_schedule()` is an `ecall`; the caller resumes after the
  `ecall` (whose `mepc` the handler advances by 4).
- Trap frames live on task stacks: stack sizing must include the frame
  and the C handler's stack usage.
- The trap vector must be 4-byte aligned (direct mode).
