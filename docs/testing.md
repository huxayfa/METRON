# METRON test strategy

Status: implemented. `make test` runs everything below except the
target tests (`make qemu-test`).

## What each category proves -- and what it does not

| Category | Location | Proves | Does not prove |
|---|---|---|---|
| Unit | `tests/unit/` | individual data structures behave (ready queue, wait list, heap, trace ring, time arithmetic) | integration behavior |
| Integration | `tests/integration/` | scheduler, timers, sync and deferred work cooperate on the real kernel in the simulator | anything about the target trap path |
| Failure | `tests/failure/` | invalid input, stack canary, queue saturation, wraparound and panic paths | recovery (there is none) |
| Python | `tests/python/` | tooling correctness (RTA, model, stats, trace parsing) and RTA-vs-model cross-check | kernel behavior |
| Target | `tests/target/` | boot, UART, CLINT timer interrupts, trap-based switching, PI on QEMU RV32 | hardware behavior, timing quality |

## Determinism

The host simulator is single-threaded with a virtual clock; tests do not
depend on wall-clock timing. Workloads use fixed sequences (no random
seeds in C tests); Python generators are seeded. A test that passes once
passes again -- the simulation is deterministic by construction.

## Sanitizers and static checks

- Host builds use `-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
  -Wmissing-prototypes -Wvla -Wformat=2`.
- `scripts/check-format.sh` runs `clang-format --dry-run -Werror` when
  available.
- AddressSanitizer/UBSan can be enabled for host builds:
  `make HOST_CFLAGS="... -fsanitize=address,undefined" clean test`
  (documented, optional; CI runs the plain build plus the target build).
- Target builds are warning-clean with Clang for RV32.

## Running

```sh
make test          # host tests + Python tests
make qemu-test     # target tests under QEMU (requires qemu-system-riscv32)
make qemu-bench    # target benchmarks
```

Target tests determine success from guest output (`TARGET ...: PASS`)
because QEMU always exits 0 after guest shutdown; `scripts/run-qemu.sh`
encodes that rule.

## Known gaps

- No coverage measurement.
- No randomized/property-based kernel testing yet (the scheduling model
  is randomized in Python, the kernel is not).
- No hardware-in-the-loop testing.
- No concurrent stress test with real asynchronous interrupts at high
  rates.
