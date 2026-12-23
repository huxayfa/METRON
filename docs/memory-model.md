# METRON memory model

Status: implemented. Static kernel objects plus a small bounded heap.
No virtual memory, no MMU/MPU isolation, no swapping.

## 1. Address space

Every task runs in the same privileged M-mode address space on the
target. There is no process isolation: a buggy task can corrupt kernel
memory. The mitigations are stack canaries, bounds-checked pools,
validated configurations and a bounded heap with fatal header checks --
not isolation.

## 2. Static kernel objects

All core objects are statically sized at compile time
(`include/metron/config.h`):

| Object | Storage | Default size |
|---|---|---|
| TCB pool | `mt_k.tasks[METRON_MAX_TASKS]` | 16 TCBs |
| Task stacks | one slot per task index | 16 x 4 KiB (RV32) / 64 KiB (host) |
| Idle stack | dedicated array | 2 KiB (RV32) / 16 KiB (host) |
| Trace ring | `METRON_TRACE_SIZE` x 16 B | 2048 events = 32 KiB |
| Heap arena | `METRON_HEAP_SIZE` | 16 KiB |
| Ready queues | per priority, intrusive | bounded by TCB pool |
| Timer list | intrusive, user timers | 32 |

Static allocation means no fragmentation, O(1) task creation with respect
to memory, and no failure after boot for the core objects. Exact section
sizes for a build are in `build/riscv32/tests/target_smoke` (`llvm-size`).

## 3. Task stacks

- Each task owns a fixed slot; a task requesting a smaller stack uses the
  **top** of its slot, so overflow still hits that slot's canary region
  before leaving the slot.
- On the target, the trap frame (136 B) plus the C trap handler run on the
  task's stack.
- `mt_stack_prepare()` fills the stack with `0xA5A5A5A5` and writes a
  canary word at the lowest address.
- `mt_stack_high_water()` scans the fill pattern to bound usage.
- The canary is checked on every scheduling decision; corruption triggers
  `mt_panic` (traced as `stack_overflow`). `mt_task_check_stack()` checks
  a task on demand and `mt_task_check_all_stacks()` checks everything.

Limits of canary detection: it is best-effort, not a hardware guard.
A write that jumps over the canary (wild pointer) is not detected, and
overwriting the canary only triggers a panic at the next scheduling point,
after corruption may already have happened. On RV32 with no MMU there is
no guard page; an MPU/PMP-based guard is future work.

## 4. Bounded heap (`src/memory/pool.c`)

A first-fit allocator over a fixed arena with block headers
(`next`, `size`, `magic`, `free`):

- `mt_kalloc(size)`: rounds up to 8 bytes, first-fit, splits when the
  remainder is large enough, zeroes the payload, returns NULL on
  exhaustion (counted in `mt_mem_stats.alloc_failures`),
- `mt_kfree(ptr)`: marks free, coalesces with adjacent free neighbours
  (both directions),
- invalid frees and corrupted headers are fatal (`mt_panic`), not silent
  corruption,
- O(number of blocks) per operation -- intended for small optional
  objects, not a general-purpose heap,
- IRQ-safe (interrupts disabled during list manipulation).

The task/stack pools do not use the heap: they are static by design.

## 5. Memory consumption measurement

`mt_mem_get_stats()` reports arena size, current/peak heap usage, live
blocks and allocation failures. `mt_task_get_stats()` reports each
task's stack high-water mark. The target smoke test prints switch counts
and the benchmark records timing; static sizes are read from the ELF with
`llvm-size`.

## 6. Failure semantics

| Condition | Behavior |
|---|---|
| heap exhausted | `NULL` returned, failure counted |
| heap header corrupt / invalid free | fatal panic |
| stack canary corrupt | fatal panic at the next scheduling point |
| task/stack pool exhausted | `MT_ERR_NOMEM` from `mt_task_create` |
| trace ring full | oldest event overwritten, loss counted |
| defer queue full | `MT_ERR_FULL`, loss counted |

## 7. Evidence

- Unit: `tests/unit/test_heap.c` (zeroing, reuse, exhaustion,
  coalescing, stats).
- Failure: `tests/failure/test_stack_overflow.c` (canary utilities and a
  controlled kernel panic intercepted with longjmp).
- Integration: every test implicitly exercises the static pools;
  `test_periodic.c` reads stack high-water through task stats.
