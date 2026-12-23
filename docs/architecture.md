# METRON architecture

Status: implemented (single core, M-mode, static kernel).

## 1. Purpose and shape

METRON is an experimental real-time kernel built to make timing
behavior explicit and inspectable. It is deliberately small: one core,
one address space, a fixed-priority preemptive scheduler, a monotonic
timer subsystem, bounded interrupt/deferred-work paths, and a handful of
synchronization primitives with documented semantics.

It is **not** a general-purpose OS: there are no processes, no virtual
memory, no user mode, no file system and no device model beyond a UART
and a timer.

## 2. Layering

```
 applications / tests / benchmarks
            |
      public API  (include/metron/*.h)
            |
  portable kernel (src/kernel, src/scheduler, src/task, src/timer,
                   src/interrupt, src/sync, src/memory, src/trace)
            |
      arch interface (include/metron/arch.h)
            |
   +--------+-------------------+
   |                            |
posix_sim port            riscv32_virt port
(ucontext, virtual        (trap.S, CLINT, UART,
 clock, deterministic      M-mode mstatus/mie)
 IRQ delivery)
```

The portable kernel never touches a register, the UART or the timer
device. A port implements exactly the primitives in
[`include/metron/arch.h`](../include/metron/arch.h).

## 3. Module map

| Directory | Responsibility |
|---|---|
| `src/kernel/` | kernel lifecycle, console formatting, panic, shared internal types (`internal.h`) |
| `src/scheduler/` | ready queues, fixed-priority selection, blocking/wake-up, round-robin quantum |
| `src/task/` | TCB pool, lifecycle, priorities, periodic/deadline metadata, stack supervision |
| `src/timer/` | monotonic clock API, sorted timer list, one-shot programming, sleep |
| `src/interrupt/` | interrupt context tracking, handler registry, critical sections, deferred work |
| `src/sync/` | mutex (+ priority inheritance), counting semaphore, event flags |
| `src/memory/` | bounded heap, stack fill/canary/high-water utilities |
| `src/trace/` | bounded event ring, CSV export |
| `src/arch/posix_sim/` | host port: ucontext switches, virtual clock, deterministic IRQs |
| `src/arch/riscv32_virt/` | target port: boot, trap entry/exit, CLINT, UART, linker script |
| `simulator/` | public simulator control API (`sim.h`) |
| `tools/` | Python: RTA, task-set generation, trace analysis, statistics, experiment runner |
| `tests/` | unit, integration, failure, Python, and target tests |
| `benchmarks/` | host simulation suite and target timing benchmark |
| `experiments/results/` | recorded artifacts from actual runs |

## 4. Execution contexts

| Context | Entered by | May block? | May allocate? | Notes |
|---|---|---|---|---|
| Task | scheduler dispatch | yes | yes (bounded heap) | normal kernel calls |
| Interrupt | trap/IRQ delivery | **no** | **no** | short, bounded handlers |
| Deferred | interrupt exit | no | no | drained in bounded batches |
| Idle | task at priority 0 | n/a | no | `wfi` on target, clock advance in sim |
| Boot | reset vector | n/a | before scheduler | `mt_kernel_init` → `mt_app_main` → `mt_kernel_start` |

Blocking calls from interrupt context are rejected (`MT_ERR_STATE` in
the blocking primitives; `mt_sched_block` panics as a last line of
defense).

## 5. Kernel state

A single global instance `mt_k` (`mt_kernel_state_t` in
`src/kernel/internal.h`) holds:

- the TCB pool and per-task metadata,
- one FIFO ready queue per priority plus a bitmap,
- the sorted timer list,
- the current and idle tasks,
- interrupt nesting counter and pending-reschedule flag,
- counters (switches, yields, preemptions, deadline misses).

Concurrency is controlled by disabling interrupts (`mt_irq_save` /
`mt_irq_restore`). On the target, the saved key is `mstatus` (so the
previous MIE state is restored exactly). The host port keeps a per-task
interrupt-disable depth that is saved/restored across `swapcontext`.

Single-core only: no spinlocks, no memory barriers beyond compiler
barriers on the simulator checkpoint.

## 6. Boot sequence

Target (`src/arch/riscv32_virt/boot.S`):

1. disable interrupts, clear `mie`/`mstatus`/`mtvec`
2. set `gp` (small-data anchor), `sp` to the boot stack
3. zero `.bss`
4. `mt_kernel_init()` (arch init → memory → trace → deferred → scheduler → idle task)
5. `mt_app_main()` (application creates tasks)
6. `mt_kernel_start()` → first task resumed via `mret`; never returns

Simulator: `mt_sim_reset()` re-runs `mt_kernel_init()`; `mt_kernel_start()`
returns when the system is quiescent (no ready tasks, no pending timer or
injected IRQ events), so tests can inspect state afterwards.

## 7. Scheduling flow

Task-context scheduling operation (block, yield, suspend, exit):

```
kernel call
  -> update state / queues (IRQs off)
  -> mt_arch_schedule()
       target:  ecall -> trap handler -> mt_sched_next() -> mret with
                the chosen task's saved trap frame
       sim:     pick next -> swapcontext()
  -> returns when the task is scheduled again (or never)
```

Interrupt-driven preemption:

```
timer/IRQ -> trap entry (save frame)
           -> mt_irq_enter; handler; mt_irq_exit (deferred work,
              sets need_resched if a higher-priority task is ready)
           -> mt_sched_next() -> mret with the chosen frame
```

Key rule: **every context switch on the target happens in the trap
return path**; task code, trap code and the scheduler share a single
saved-frame representation. See
[decisions/0002-trap-frame-switching.md](decisions/0002-trap-frame-switching.md).

## 8. Interrupts

Non-nested by design (ADR 0003): the trap entry runs with `mstatus.MIE`
cleared by hardware and interrupts are not re-enabled until `mret`.
Handlers are short and bounded; non-urgent work goes to a bounded
deferred queue drained at exit. Details: [interrupt-model.md](interrupt-model.md).

## 9. Time

Monotonic nanoseconds, never wall-clock time. Target: CLINT `mtime` at
10 MHz (100 ns resolution). Simulator: virtual clock advanced at
checkpoints and while idle. Wrap-safe signed-difference comparisons.
Details: [timing-model.md](timing-model.md).

## 10. Memory

Fully static kernel objects: TCB pool, one fixed stack slot per task,
trace ring, ready queues, heap arena. The bounded heap is first-fit with
splitting/coalescing and may fail (returns NULL). No virtual memory.
Details: [memory-model.md](memory-model.md).

## 11. Observability

Every interesting transition emits a trace event (task create/ready/
block/unblock/terminate, switch, IRQ enter/exit, timer expiry, deadline
miss, mutex block/wake, priority change, deferred enqueue/execute/drop,
stack overflow, panic). The ring keeps the most recent events and counts
losses; CSV export feeds `tools/trace_analyze.py`.

## 12. Explicitly out of scope (for now)

- SMP / multi-core, user mode, MMU/MPU isolation
- EDF or other dynamic-priority policies, admission control
- PLIC/external device drivers beyond polled UART
- Networking, file systems, dynamic loading
- Safety certification of any kind

See [limitations.md](limitations.md) for the complete status matrix.
