# METRON

**A small experimental real-time operating system for predictable execution and explicit timing behavior.**

[![CI](https://github.com/Jelvantrix/METRON/actions/workflows/ci.yml/badge.svg)](https://github.com/Jelvantrix/METRON/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

METRON is written in C (kernel) and Python (analysis), with shell scripting
for reproducible workflows. It runs on **QEMU RISC-V32 `virt`** as a real
target (traps, timer interrupts, trap-frame context switching) and on a
**deterministic host simulator** used for verification and scheduling
experiments.

> This is a research project, not a product. It is not safety-certified and
> must not be used to control safety-critical equipment.

---

## Purpose

METRON exists to make real-time kernel behavior *inspectable*: every
scheduling decision, timer expiry, priority change and interrupt is an
explicit, traceable event, and every timing claim is either measured (and
labeled with its environment) or stated as a model assumption.

The question it investigates: *how do preemptive fixed-priority scheduling,
monotonic timekeeping, interrupts, synchronization and priority inheritance
interact, and what can actually be measured about them?*

## Scope and non-goals

**In scope:** preemptive fixed-priority scheduling, one-shot timers,
monotonic clocks, deadline tracking, non-nested interrupt handling,
deferred work, mutexes with priority inheritance, semaphores, event flags,
static memory, stack supervision, execution tracing, response-time analysis.

**Out of scope (deliberately):** SMP, user mode, virtual memory, EDF and
other dynamic policies, admission control, file systems, networking,
device drivers beyond the UART, safety certification. See
[docs/limitations.md](docs/limitations.md).

## Architecture overview

```
        applications / tests / benchmarks
                    |
          public API (include/metron)
                    |
   portable kernel: scheduler | tasks | timers | IRQs |
                    sync | memory | trace
                    |
        arch interface (include/metron/arch.h)
                    |
     +--------------+---------------+
     |                              |
 host simulator (ucontext,     RISC-V32 QEMU virt
 virtual clock,               (trap.S, CLINT, UART,
 deterministic IRQs)          M-mode mstatus/mie)
```

Details: [docs/architecture.md](docs/architecture.md).

## Supported target and emulator

| Target | Status |
|---|---|
| `qemu-system-riscv32 -M virt` (RV32IMAC, M-mode) | **real target**: boot, timer IRQs, preemption, trap-based switching, PI -- tested |
| Host simulator (x86-64 Linux, POSIX ucontext) | **simulation environment**: deterministic scheduling and verification |

The RISC-V toolchain is Clang + LLD (`--target=riscv32-unknown-elf
-march=rv32imac -mabi=ilp32`), freestanding, no libc. The host needs any C11
compiler. See [docs/target-platform.md](docs/target-platform.md).

## Scheduler behavior

Fixed-priority preemptive:

- larger numeric priority = more urgent; idle task at priority 0;
- highest-priority ready task runs; FIFO within a priority;
- optional round-robin quantum among equal priorities (runtime-adjustable);
- preemption when a higher-priority task becomes ready;
- all switches on the target happen in the trap return path.

A fixed-priority scheduler does **not** by itself guarantee deadlines.
[docs/scheduling-model.md](docs/scheduling-model.md) documents the state
machine, the periodic model, and the response-time analysis (with its
assumptions) implemented in `tools/rta.py`.

## Timer and interrupt model

- Monotonic 64-bit nanosecond clock; wrap-safe comparisons; never wall-clock time.
- Sorted timer list, one-shot (tickless) hardware programming; periodic
  releases are periodic timers.
- Non-nested M-mode interrupts on RISC-V (policy documented in ADR 0003);
  short handlers, bounded deferred-work queue, no blocking in ISRs.
- Deadline tracking per periodic job with misses counted once per job.

[docs/timing-model.md](docs/timing-model.md),
[docs/interrupt-model.md](docs/interrupt-model.md).

## Synchronization behavior

- **Mutex**: ownership, recursion, direct handoff, optional priority
  inheritance (cascading over held mutexes), timeouts.
- **Counting semaphore**: priority handoff, IRQ-safe give, deliberately
  *no* inheritance (the inversion comparison case).
- **Event flags**: ANY/ALL waits, clear-on-consume, bounded herd.

[docs/synchronization.md](docs/synchronization.md).

## Build and run

Requirements: `make`, a C11 compiler, Python 3 (with `matplotlib`, `numpy`,
`pytest` for experiments), and for the target `clang`/`lld` plus
`qemu-system-riscv32`.

```sh
make                # build host tests
make test           # host tests + Python tests
make target         # RISC-V32 ELFs
make qemu-test      # run target tests under qemu-system-riscv32
make bench          # host simulation benchmark suite
make qemu-bench     # target timing benchmark
make experiments    # both suites -> experiments/results/
```

If `qemu-system-riscv32` is not on `PATH`, pass
`QEMU_RISCV32=/path/to/qemu-system-riscv32`.

### Quick start

```sh
$ make test
...
== build/host/tests/integration/test_preempt
all checks passed
...
9 passed
$ make qemu-test
== build/riscv32/tests/target_smoke
METRON target smoke test
timebase: 10000000 Hz
timer irqs=14 max_lateness_ns=954100
switches=39
TARGET SMOKE: PASS
```

The target smoke test boots METRON on QEMU, starts four tasks, verifies
timer preemption, context-switch preservation and mutex priority
inheritance, and powers the machine off through the test finisher device.

## Test instructions

```sh
make test        # host unit + integration + failure tests, Python tooling tests
make qemu-test   # target tests in QEMU
```

Categories and what each proves: [docs/testing.md](docs/testing.md).
Deterministic seeds, static analysis flags and sanitizer instructions are
documented there too.

## Benchmark methodology

Two environments, never mixed: host **simulation** (modeled virtual time)
and QEMU **emulation** (100 ns `mtime`). Every run records metadata (git
revision, compiler and QEMU versions, platform, date). Percentiles use
nearest rank. No WCET claims are made.

[docs/benchmark-methodology.md](docs/benchmark-methodology.md).

## Actual experimental results

Reproduced by `make experiments`; raw data and full report in
[`experiments/results/`](experiments/results/report.md). The figures below
are from one recorded run (QEMU 11.1.3, Clang 23.1.6) -- regenerate for your
environment rather than quoting them as constants.

### Simulation (deterministic, modeled time)

| Experiment | Result |
|---|---|
| Equal-priority order, round-robin on | `ABCABCABCABC` |
| Equal-priority order, round-robin off | `AAAABBBBCCCC` |
| Priority inversion, high-task wait, no PI | **19 600 ns** |
| Priority inversion, high-task wait, with PI | **4 500 ns** |
| Low-task response with 0/1/2/3 interferers | 2 000 / 3 000 / 4 000 / 5 000 ns |
| Deadline misses at utilization 30..80 % | 0 |
| Deadline misses at 85 / 90 / 95 % | 2 / 2 / 4 |
| Deferred queue under flood | 64 accepted, 10 refused (counted), 64 executed |

### QEMU RISC-V32 (emulation -- not hardware)

| Metric | min | median | p95 | p99 | max |
|---|---|---|---|---|---|
| Timer lateness (128 samples, ns) | 138 300 | 281 100 | 323 900 | 341 100 | 346 200 |
| Dispatch lateness (64 samples, ns) | 258 100 | 348 000 | 416 500 | 676 900 | 676 900 |

Context switch (semaphore ping-pong, 400 switches): **~109 us/switch** in
emulation. Trace overhead: **~5.7 us/event** in emulation. These QEMU numbers
are dominated by emulator overhead and say nothing about silicon; the 100 ns
timer resolution alone bounds them from below, and QEMU's `mtime` follows the
host clock, so values vary between runs on the same machine.

![Deadline misses vs utilization](experiments/results/plots/deadline_misses_vs_utilization.png)
![Priority inversion](experiments/results/plots/priority_inversion.png)
![Target lateness](experiments/results/plots/target_lateness.png)

Trace timeline reconstructed from a real exported trace:

![Trace timeline](docs/images/trace_timeline.png)

## Technical topics explored

- Hard/firm/soft real-time systems; preemptive and fixed-priority scheduling;
  rate-monotonic priority assignment and the Liu-Layland bound.
- Response-time analysis and the gap between an analytic bound and an
  observed schedule (cross-checked against an independent model).
- Context switching, trap frames, interrupt entry/exit, non-nested interrupts.
- Monotonic clocks, timer resolution, jitter, deadline semantics, wraparound.
- Priority inversion and priority inheritance, with controlled experiments.
- Critical sections, blocking rules in interrupt context, deferred work.
- Stack management and canary-based overflow detection without an MMU.
- Execution tracing, trace reconstruction, measurement uncertainty, and the
  limits of WCET estimation.

Each concept is tied to code, tests or experiments in
[docs/concepts.md](docs/concepts.md).

## Known limitations

- Single core, single address space, M-mode only. No isolation between tasks.
- Non-nested interrupts; fixed-priority only; no admission control.
- Canary-based stack overflow detection (no guard page on RV32).
- QEMU is not silicon: no timing claim transfers to hardware.
- RTA is a model bound, not a measurement; WCET inputs are assumed.
- No PLIC/external IRQ driver yet; UART is polled output only.
- Trace ring is lossy (loss counted).

Full matrix: [docs/limitations.md](docs/limitations.md).

## Roadmap

1. External interrupt support (PLIC) and UART RX.
2. Stack guard via PMP; stronger fault containment.
3. Nested interrupts with a documented lock analysis.
4. EDF comparison and aperiodic server tasks.
5. Randomized kernel testing (schedule fuzzing against the Python model).
6. SMP study (far future; the kernel is single-core by construction).

## Repository layout

```
include/metron/    public API
src/kernel|scheduler|task|timer|interrupt|sync|memory|trace/
src/arch/          posix_sim (host) and riscv32_virt (target)
simulator/         simulator control API
tests/             unit, integration, failure, scheduling, timing, target, python
tools/             RTA, task-set generation, trace analysis, statistics, experiments
benchmarks/        host simulation suite, target timing benchmark, trace demo
experiments/       recorded results (JSON/CSV/Markdown/PNG)
docs/              architecture, models, invariants, decisions, limitations
scripts/           build/test/QEMU helpers
```

## License

MIT. See [LICENSE](LICENSE).
