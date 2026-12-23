# ADR 0001: Initial target selection

- Status: accepted
- Date: 2026-12-23

## Context

METRON needs a first target that can exercise real traps, timer
interrupts and context switching, while remaining small enough to
reason about and verify. Candidate environments:

1. Deterministic host-side simulator.
2. QEMU RISC-V32 `virt`.
3. QEMU ARM (Cortex-M) board.

## Decision

Implement the portable kernel once, with two ports:

- **QEMU RISC-V32 `virt` (M-mode)** as the real target, and
- **host simulator (POSIX ucontext)** as a deterministic verification
  and experiment environment.

## Rationale

- The host simulator alone cannot demonstrate a real trap path or a
  real interrupt-driven preemption: results would all be simulation.
  It is kept, but explicitly labeled as simulation, because it makes
  scheduler invariants and deadline behavior testable deterministically
  and quickly.
- RISC-V32 has the simplest possible privileged model for an RTOS:
  one mode (M), a timer (`mtime`/`mtimecmp`), a direct trap vector, and
  a 16550 UART. The toolchain (Clang + LLD) is already capable of
  producing RV32IMA code, and QEMU `virt` is well documented.
- Cortex-M would work too, but adds NVIC/SysTick/board-specific startup
  and semihosting without adding research value at this stage.
- A single hardware target is kept until it demonstrably works; adding
  more targets now would fragment effort.

## Consequences

- All timing numbers from QEMU are emulation numbers, not silicon
  measurements; they are labeled as such.
- The simulator's virtual clock is a model, not wall time; simulation
  results are labeled as such.
- The arch interface (`include/metron/arch.h`) is the only contract
  between the portable kernel and the ports.
