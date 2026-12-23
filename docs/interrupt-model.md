# METRON interrupt model

Status: implemented on the RISC-V32 target and modeled by the host
simulator. No nested interrupts, no external interrupt controller
driver (PLIC) yet.

## 1. Target trap path

RISC-V M-mode, `mtvec` in direct mode pointing at `mt_trap_entry`
(`src/arch/riscv32_virt/trap.S`).

On trap the hardware:

1. saves the interrupted `pc` in `mepc`,
2. saves `mstatus.MIE` in `MPIE` and clears `MIE`,
3. sets `MPP` to the previous privilege, `mcause`, and jumps to `mtvec`.

The assembly then saves all 31 general-purpose registers (plus the
original `sp`), `mepc` and `mstatus` in a 136-byte frame on the
interrupted task's stack, calls `mt_trap_handler()` in C, and finally
restores the frame returned by the handler and executes `mret`.

Because the handler returns the address of the frame to resume, a
context switch is just "return a different task's frame". `mret`
restores `mstatus` from that frame, so the resumed task continues with
exactly its saved interrupt state.

## 2. Interrupt handling policy

Handlers are **non-nested**. Interrupts stay disabled for the whole trap
handler and are re-enabled only by `mret` restoring the interrupted
task's `MIE` (ADR 0003). Consequences:

- Handlers cannot be preempted by another interrupt: simpler reasoning,
  bounded worst-case handler latency for the handler itself.
- A long handler delays every other interrupt. Handlers must therefore
  be short; work is moved to deferred context.

Handled interrupt causes:

| Cause | Source | Action |
|---|---|---|
| 7 machine timer | CLINT `mtime >= mtimecmp` | `mt_timer_irq()` |
| 3 machine software | CLINT `msip` | clear `msip`, dispatch registered handler |
| 11 machine external | PLIC | dispatch registered handler (no PLIC driver yet) |

Unexpected traps (illegal instruction, load/store faults, breakpoints,
unhandled interrupts) call `mt_panic`, which prints over the UART and
enters `mt_arch_halt` (test finisher device).

`ecall` from M-mode is the kernel's scheduling trap: `mepc` is advanced
by 4 and the scheduler chooses the next task.

## 3. Interrupt context rules

- No blocking: the blocking primitives return `MT_ERR_STATE` in
  interrupt context; `mt_sched_block` panics if reached anyway.
- No unbounded work: handlers are expected to be short; deferred work is
  bounded per exit.
- No dynamic allocation in handlers (heap is IRQ-safe but allocating
  from an ISR is against policy; nothing enforces it beyond review).
- Critical sections use `mt_arch_irq_save/restore`, which on the target
  reads and restores `mstatus` exactly.

## 4. Deferred work

`src/interrupt/deferred.c` implements a bounded FIFO:

- capacity `METRON_DEFER_QUEUE_SIZE` (default 64),
- `mt_defer(fn, arg)` from task or interrupt context,
- overflow is refused with `MT_ERR_FULL` and counted
  (`mt_defer_dropped()`), traced as `defer_drop`; work is never silently
  discarded,
- `mt_irq_exit()` drains at most `METRON_DEFER_DRAIN_BATCH` (default 8)
  items per interrupt exit, leaving the rest for the next exit,
- deferred functions run with interrupts disabled and must not block.

The target smoke test and the saturation experiment exercise the queue.

## 5. Host simulator

There is no hardware trap on the host. The simulator delivers interrupts
at exact virtual times by calling the same kernel ISR entry points
(`mt_irq_enter` / handler / `mt_irq_exit`) nested on the running task's
stack, with the interrupt-disable depth modeled per task. Delivery only
happens at explicit checkpoints and while idle; time does not advance
inside critical sections. This is a model of interrupt behavior,
sufficient for testing kernel logic and ordering, and is labeled as
simulation.

## 6. Latency definitions and what is measured

- **Timer lateness**: programmed deadline -> first instruction of the
  timer ISR. Measured on QEMU.
- **Dispatch lateness**: deadline -> woken task executes. Measured on
  QEMU.
- **Trap round-trip**: entry + handler + exit for an `ecall`, covered by
  the ping-pong benchmark's per-switch number (a trap round trip
  without a task switch is not separately measurable because a yield
  with no ready task goes to idle by design).

Interrupt-entry micro-latency (time from the trap vector's first
instruction to the C handler) is not separately reported: QEMU has no
faithful cycle model, and any number would be an emulator artifact
presented as hardware truth. The measured lateness percentiles include
it.

## 7. Evidence

- `tests/integration/test_defer.c` (deferred work runs at exit, FIFO).
- `tests/failure/test_defer_full.c` (overflow refused and counted).
- `tests/target/target_smoke.c` (timer IRQs, preemption, soft IRQ path).
- `benchmarks/target/target_bench.c` (`timer_lateness_ns_*`,
  `dispatch_lateness_ns_*`).
