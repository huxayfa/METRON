# Contributing to METRON

METRON is a small research kernel. Contributions should keep it small,
testable and honest.

## Ground rules

1. **Evidence over claims.** Any behavior change needs a test, and any
   timing statement needs a reproducible measurement or a model argument.
   Do not describe simulated behavior as target behavior.
2. **Keep the layering.** Portable kernel code must not touch target
   registers or devices; ports implement `include/metron/arch.h` only.
3. **Document invariants.** If you change scheduler, timer or interrupt
   state transitions, update `docs/invariants.md` and the relevant model
   document.
4. **No hidden failures.** Overflow, exhaustion and loss must be counted
   and reported, never silently dropped.
5. **No new target until the current one works.** QEMU RISC-V32 `virt` is
   the only supported hardware target.

## Workflow

```sh
make test                     # must pass
make qemu-test                # if you touch arch/, trap code or scheduling
make experiments              # if you touch anything timing-related
```

Run `scripts/check-format.sh` if `clang-format` is available.

## Style

- C11, 4-space indent, 80-column soft limit.
- Kernel C: no libc beyond the freestanding subset on the target.
- Public headers in `include/metron/`, internals in `src/kernel/internal.h`.
- Comments explain *why* (invariants, hardware quirks), not *what*.

## Commit messages

Short imperative subject, optional body explaining the reasoning and
the evidence (tests run, measurements). Example:

```
timer: arm per-job deadline timers on release

Previously only the first job of a periodic task was deadline-checked.
Adds a deadline timer per release and a test showing every overrunning
job is counted exactly once.
```

## Reporting issues

Include: what you ran, expected vs actual, platform, compiler, QEMU
version, and (if relevant) the trace CSV. Security issues: see
[SECURITY.md](SECURITY.md).
