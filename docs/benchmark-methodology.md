# METRON benchmark methodology

Status: implemented (`benchmarks/`, `tools/run_experiments.py`).

## 1. Principle

Every number in the reports comes from executing the code in this
checkout. Nothing is estimated by hand. Simulation numbers and target
numbers are always kept in separate sections and labeled.

## 2. Two independent measurement environments

| Environment | What it measures | Label |
|---|---|---|
| Host simulator (`benchmarks/host/sim_suite.c`) | scheduler policy, ordering, response times, deadline misses, inversion | **simulation** (modeled time) |
| QEMU RISC-V32 (`benchmarks/target/target_bench.c`) | trap/switch instruction path, timer and dispatch lateness, trace cost | **emulation** (100 ns mtime) |

Simulation time advances in modeled checkpoint units (default cost per
checkpoint, configurable). It characterizes decisions, not speed.
QEMU numbers characterize the emulator + kernel instruction path; they
are not silicon measurements and not WCET evidence.

## 3. Protocol

1. Build with the repository's `Makefile` (recorded compiler versions in
   `results.json`).
2. Run each scenario from a clean `mt_sim_reset()` (simulation) or a
   fresh QEMU process (target).
3. Emit machine-readable `RESULT <name> <value>` lines.
4. `tools/run_experiments.py` parses them, computes summaries, writes
   `results.json`, `results.csv`, `report.md` and PNG plots.
5. Metadata captured with every run: UTC time, git revision and dirty
   flag, host platform, Python version, host compiler, Clang version,
   QEMU version.

Percentiles use the nearest-rank method on sorted samples
(`tools/stats.py`); sample counts are recorded.

## 4. Experiments

### Simulation (`benchmarks/host/sim_suite.c`)

| Name | Scenario | Reported |
|---|---|---|
| `sched_n*` | fixed-priority set with n = 2,4,6,8 tasks, RM priorities | switches, misses, jobs, max response |
| `eq_rr_on_order`, `eq_rr_off_order` | three equal-priority tasks, RR on/off | execution order string |
| `interference_hp*` | low task with 0..3 higher-priority interferers | low task max response |
| `inversion_pi_on/off_high_wait_ns` | classic three-task inversion, PI on/off | high task wait |
| `miss_u*` | five tasks, total utilization 30..95 %, fixed horizon | deadline misses |
| `defer_*` | flood the deferred queue from an ISR | accepted, refused, executed, dropped |

### Target (`benchmarks/target/target_bench.c`)

| Name | Scenario |
|---|---|
| `pingpong_*` | two equal-priority tasks exchanging a semaphore for 200 rounds; total and per-switch time |
| `timer_lateness_ns_*` | 128 one-shot 1 ms timers; lateness percentiles |
| `dispatch_lateness_ns_*` | 64 sleeps; deadline-to-running percentiles |
| `trace_*` | 500 trace events vs a bare loop; overhead per event |

## 5. Reproduction

```sh
make bench            # simulation suite on the host
make qemu-bench       # target benchmark under QEMU
make experiments      # both, producing experiments/results/*
```

`make experiments` uses `QEMU_RISCV32` if set, otherwise
`qemu-system-riscv32` from `PATH`; the target section is skipped (and the
report says so) if QEMU is missing.

## 6. Interpretation rules

- No claim of hard real-time guarantees from benchmark observations.
- No WCET claims: a finite sample is not a bound.
- Distribution shape matters: report min/median/p95/p99/max and n, not
  just the mean.
- Numbers are only comparable within the same environment and build
  configuration; the metadata in `results.json` is part of the result.
