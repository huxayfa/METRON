# METRON experiment report

Generated: 2026-12-23T09:54:35+00:00  
Git revision: `da9002b` (dirty working tree)

- Host: Linux-7.3.8-300.fc45.x86_64-x86_64-with-glibc2.44
- Host compiler: cc (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)
- Clang (RISC-V target): clang version 23.1.6 (Fedora 23.1.6-1.fc45)
- QEMU RISC-V32: QEMU emulator version 11.1.3 (qemu-11.1.3-1.fc45)

> Host simulator results are SIMULATION results with modeled time. QEMU results are EMULATION measurements at 100 ns mtime resolution, not hardware measurements.

## Host simulation results (deterministic, modeled time)

| metric | value |
|---|---|
| `defer_accepted` | 64 |
| `defer_dropped_counter` | 10 |
| `defer_executed` | 64 |
| `defer_refused` | 10 |
| `eq_rr_off_order` | AAAABBBBCCCC |
| `eq_rr_on_order` | ABCABCABCABC |
| `interference_hp0_low_max_resp_ns` | 2000 |
| `interference_hp1_low_max_resp_ns` | 3000 |
| `interference_hp2_low_max_resp_ns` | 4000 |
| `interference_hp3_low_max_resp_ns` | 5000 |
| `inversion_pi_off_high_wait_ns` | 19600 |
| `inversion_pi_on_high_wait_ns` | 4500 |
| `miss_u030` | 0 |
| `miss_u040` | 0 |
| `miss_u050` | 0 |
| `miss_u060` | 0 |
| `miss_u070` | 0 |
| `miss_u080` | 0 |
| `miss_u085` | 2 |
| `miss_u090` | 2 |
| `miss_u095` | 4 |
| `sched_n2_jobs` | 10 |
| `sched_n2_max_resp_ns` | 2000 |
| `sched_n2_misses` | 0 |
| `sched_n2_switches` | 18 |
| `sched_n4_jobs` | 20 |
| `sched_n4_max_resp_ns` | 2000 |
| `sched_n4_misses` | 0 |
| `sched_n4_switches` | 33 |
| `sched_n6_jobs` | 30 |
| `sched_n6_max_resp_ns` | 2000 |
| `sched_n6_misses` | 0 |
| `sched_n6_switches` | 49 |
| `sched_n8_jobs` | 40 |
| `sched_n8_max_resp_ns` | 2000 |
| `sched_n8_misses` | 0 |
| `sched_n8_switches` | 62 |

## QEMU RISC-V32 target results (emulation, 100 ns mtime)

| metric | value |
|---|---|
| `dispatch_lateness_ns_max` | 1362400 |
| `dispatch_lateness_ns_median` | 363800 |
| `dispatch_lateness_ns_min` | 210800 |
| `dispatch_lateness_ns_n` | 64 |
| `dispatch_lateness_ns_p95` | 552200 |
| `dispatch_lateness_ns_p99` | 1362400 |
| `pingpong_per_switch_ns` | 142430 |
| `pingpong_switches` | 400 |
| `pingpong_total_ns` | 56972000 |
| `timer_lateness_ns_max` | 1553200 |
| `timer_lateness_ns_median` | 212700 |
| `timer_lateness_ns_min` | 89400 |
| `timer_lateness_ns_n` | 128 |
| `timer_lateness_ns_p95` | 331100 |
| `timer_lateness_ns_p99` | 511700 |
| `trace_bare_loop_ns` | 217600 |
| `trace_loop_ns` | 3729700 |
| `trace_overhead_per_event_ns` | 7024 |

## Plots

![deadline_misses_vs_utilization.png](plots/deadline_misses_vs_utilization.png)

![priority_inversion.png](plots/priority_inversion.png)

![interference.png](plots/interference.png)

![switches_vs_tasks.png](plots/switches_vs_tasks.png)

![target_lateness.png](plots/target_lateness.png)

## Interpretation limits

- Simulation numbers characterize scheduler policy, not CPU speed.
- QEMU numbers are dominated by emulation overhead and do not
  predict hardware behavior; they are not WCET evidence.
- Response-time analysis gives a bound under a model; finite
  measurements can neither prove nor refute it.
