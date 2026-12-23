# METRON target platform

Status: **implemented and tested** on QEMU RISC-V32 `virt` and on the
host simulator (x86-64 Linux). No other target is supported.

## Summary

| Target | Purpose | Status |
|---|---|---|
| `qemu-system-riscv32 -M virt` (RV32IMAC, M-mode) | Real target: traps, timer interrupts, context switching | implemented, tested |
| Host simulator (x86-64 Linux, POSIX ucontext) | Deterministic scheduling/verification experiments | implemented, tested |

There is no silicon target. Nothing in this repository has run on real
hardware.

## Candidate comparison

Three reasonable initial targets were considered (full record in
[decisions/0001-target-selection.md](decisions/0001-target-selection.md)):

1. **Deterministic host-side simulator.** Cheapest to build and debug,
   fully deterministic, but it can only *model* traps and interrupts:
   no real trap frame, no real device interrupts. Kept as a second port
   for verification, not as the only target.
2. **QEMU RISC-V32 (`qemu-system-riscv32 -M virt`).** Simple M-mode
   privileged model, CLINT timer, 16550 UART, a single flat address
   space, and Clang can generate RV32 code out of the box
   (`--target=riscv32-unknown-elf`, `lld` links it). Chosen.
3. **QEMU ARM (Cortex-M, e.g. `mps2-an385`).** Also a sensible
   embedded target, but needs more board-specific startup code, a
   different exception model (NVIC, SysTick), and semihosting for
   console output. No decisive advantage for this project.

## RISC-V32 target details

- **ISA:** RV32IMAC, `ilp32` ABI, soft-float (no FPU used).
- **Privilege:** machine mode only, no user mode, no MMU/PMP usage.
- **Machine:** QEMU `virt` with `-m 128M -nographic -bios none
  -kernel <elf>`. Execution starts at `0x80000000` from the ELF entry.
- **Memory map used:**

  | Region | Address | Use |
  |---|---|---|
  | RAM | `0x80000000` | code, data, bss, boot stack |
  | CLINT/ACLINT | `0x02000000` | `msip` at `+0x0`, `mtimecmp` at `+0x4000`, `mtime` at `+0xBFF8` |
  | UART0 (16550) | `0x10000000` | polled console output |
  | Test finisher | `0x00100000` | `0x5555` = pass, `0x3333` = fail, powers QEMU off |

- **Time base:** 10 MHz (`1 tick = 100 ns`). `mtime` is 64-bit and read
  with the RV32 high-word retry sequence.
- **Interrupts:** `mtvec` direct mode, machine timer (`MTIE`) and
  machine software (`MSIE`) enabled; no PLIC driver yet (UART is polled,
  external interrupts are unused).
- **Trap frame:** 34 words (136 bytes) on the interrupted task's stack;
  see [interrupt-model.md](interrupt-model.md).

## Toolchain

Target builds use Clang with the RISC-V backend and LLD:

```
clang --target=riscv32-unknown-elf -march=rv32imac -mabi=ilp32 ...
ld.lld via -fuse-ld=lld
```

No RISC-V GCC or RISC-V libc is required: the kernel is freestanding and
provides its own `string.h` subset and the two 64-bit division helpers
RV32I lacks (`__udivdi3`, `__umoddi3`).

Host builds use any C11 compiler (tested: GCC 16, Clang).

QEMU: `qemu-system-riscv32` must be installed (e.g. the
`qemu-system-misc` package on Debian/Ubuntu, `qemu-system-riscv` on
Fedora). The exact version used for recorded results is stored in
`experiments/results/results.json`.

## Reproducing

```sh
make                  # host tests (simulator)
make test             # host tests + Python tests
make target           # RISC-V32 test ELFs in build/riscv32/
make qemu-test        # run them under qemu-system-riscv32
make qemu-bench       # target timing benchmarks
QEMU_RISCV32=/path/to/qemu-system-riscv32 make qemu-test  # explicit binary
make experiments      # both suites -> experiments/results/
```

`QEMU_RISCV32` may point at any QEMU RISC-V32 binary; `scripts/run-qemu.sh`
is the only place the emulator is invoked.

## What the target verifies

- Real trap entry/exit with saved/restored register state.
- Real timer interrupts from the CLINT and preemption of a running task.
- Context switches performed exclusively in the trap return path.
- Mutex priority inheritance, semaphores, deferred work (via the
  machine software interrupt) under emulation.
- Stack canaries and kernel panics over the UART.

## What it does not verify

- Timing on real silicon (QEMU does not model caches, pipelines or
  bus contention; its `mtime` is tied to host real time).
- Any hardware interrupt source other than the CLINT timer/software
  interrupt.
- Floating point, user mode, MMU/PMP isolation.

The host simulator is not the target: results from
`src/arch/posix_sim/` are labeled **simulation** everywhere, and target
results from QEMU are labeled **emulation**.
