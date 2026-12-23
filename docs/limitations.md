# METRON limitations

Status: honest inventory of what exists and what does not. Everything
below is deliberate: the project is small enough to reason about.

## Capability status

| Capability | Simulation (host) | Target (QEMU RV32) | Tested |
|---|---|---|---|
| Boot + console | n/a (host process) | yes | target smoke test |
| Preemptive fixed-priority scheduling | yes | yes | integration + target |
| Round-robin among equal priorities | yes | yes (quantum timer) | simulation experiment |
| Trap-based context switching | modeled (ucontext) | yes | target smoke test |
| Timer interrupts + preemption | modeled | yes | target smoke test |
| Monotonic clock, deadlines, periodic releases | yes | yes | integration |
| Mutex + priority inheritance | yes | yes | integration + target |
| Counting semaphore | yes | yes | integration + target |
| Event flags | yes | not yet exercised on target | integration |
| Deferred work (softirq) | yes | yes (MSIP path exists; smoke test does not yet flood it) | integration + failure |
| Tracing + CSV export | yes | yes | unit + target smoke (dump on failure) |
| Stack canary + high-water | yes | yes | failure test |
| Bounded heap | yes | yes | unit |
| Response-time analysis tool | Python | - | Python tests vs model |
| External interrupt controller (PLIC) | n/a | **no** | - |
| UART receive | n/a | **no** (polled TX only) | - |

## Technical limitations

- **Single core, single address space, M-mode only.** No SMP, no user
  mode, no MMU/MPU isolation. Any task can corrupt the kernel.
- **Non-nested interrupts.** A long handler delays all interrupts; the
  model is simple by choice, not optimal.
- **Fixed-priority only.** No EDF, no deadline-monotonic assignment
  helper in the kernel (the Python tool can assign DM priorities), no
  admission control, no server for aperiodic tasks beyond plain
  priorities.
- **Round-robin requires a quantum timer and equal-priority peers**; it
  rotates only among tasks already ready.
- **One outstanding job per periodic task.** Jobs are not queued; an
  overrunning task loses the backlog (counted as misses).
- **Deadline tracking is best-effort by design** (three checkpoints);
  a job killed by the deadline timer keeps running unless the task exits.
- **Priority inheritance is mutex-only.** Semaphores intentionally
  invert; interrupt handlers are not part of any inheritance chain;
  deadlock (AB-BA) is not detected.
- **Stack overflow detection is canary-based.** No guard page on RV32;
  a wild write can skip the canary. False negatives are possible.
- **Trace ring is lossy by design** (oldest events overwritten, loss
  counted); trace timestamps have platform resolution (100 ns target).
- **The heap is O(blocks) first-fit**, not a general-purpose allocator.
- **The simulator models time**, so its numbers are not speed
  measurements. Its preemption happens at explicit checkpoints, not at
  arbitrary instructions.
- **QEMU is not silicon.** All target timing numbers are emulation
  artifacts at 100 ns resolution; QEMU's `mtime` follows host real time.
- **No WCET analysis.** No measured bound is claimed to be a WCET.
- **RTA is a model bound**, only valid under its stated assumptions
  (independent tasks, zero overhead, known WCETs, D <= T).
- **No watchdog, no fault recovery.** A panic halts.

## What would be needed for real-time claims

A production real-time system would need (at minimum): hardware
validation on the actual SoC, WCET analysis for the target binaries,
interrupt latency measurements on silicon, cache/bus analysis, and a
safety argument. None of that is provided here.

## Not a safety-certified system

METRON is a research project. It is not certified for any safety
standard and must not be used to control safety-critical equipment.
