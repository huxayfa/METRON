# METRON invariants

These are the properties the kernel is designed around. Each lists how
it is enforced (code) or verified (tests). "Code" means the implementation
maintains it directly; "test" means a test would fail if it broke.

## Task and scheduler invariants

| # | Invariant | Enforced by |
|---|---|---|
| INV-1 | A task is in at most one ready queue at a time (intrusive links). | `mt_rq_insert`/`mt_rq_remove` (code), `tests/unit/test_rq.c` |
| INV-2 | A task in a ready queue is `MT_TASK_READY`; a blocked task is never in a ready queue. | scheduler transitions (code), integration tests |
| INV-3 | The idle task is never in a ready queue. | `mt_sched_next` (code) |
| INV-4 | The running task is `MT_TASK_RUNNING` and is `mt_k.current`. | `mt_sched_next` (code) |
| INV-5 | The highest-priority ready task always runs next (FIFO within a priority). | `mt_rq_peek` (code), `test_rq.c`, `test_preempt.c` |
| INV-6 | A blocked task is in at most one wait list, and its `wl_head`/`wl_tail` point at that list. | sync primitives (code), `test_waitlist.c` |
| INV-7 | Effective priority >= base priority, and equals base plus inheritance boosts. | `mt_task_recalc_priority` (code), `test_mutex_pi.c` |
| INV-8 | A terminated task is never resumed. | `mt_task_terminate_locked` (code) |
| INV-9 | `suspend_count == 0` before a task runs. | `mt_task_suspend/resume` (code) |

## Interrupt and critical-section invariants

| # | Invariant | Enforced by |
|---|---|---|
| INV-10 | `mt_arch_irq_save`/`restore` are balanced and restore the exact previous state. | all critical sections (code), `test_irq_nesting.c` |
| INV-11 | Interrupt nesting on the target is non-nested: `mstatus.MIE` stays 0 inside a trap handler. | trap entry/`mret` (hardware + code), target tests |
| INV-12 | `mt_irq_enter`/`mt_irq_exit` are paired; exiting without entering panics. | `mt_irq_exit` (code) |
| INV-13 | No blocking in interrupt context. | primitives return `MT_ERR_STATE`; `mt_sched_block` panics |
| INV-14 | Deferred work is never silently lost: overflow is refused and counted. | `mt_defer` (code), `test_defer_full.c` |

## Timer invariants

| # | Invariant | Enforced by |
|---|---|---|
| INV-15 | The timer list is sorted by absolute deadline (stable for ties). | `mt_timer_list_insert` (code) |
| INV-16 | An armed timer is in the list; an inactive timer is not. | `mt_timer_start/cancel/irq` (code) |
| INV-17 | The hardware timer is programmed to the earliest armed deadline (or disarmed). | `mt_timer_reprogram` (code) |
| INV-18 | A deadline more than 2^63-1 ns in the future is rejected. | `mt_timer_start` (code), `test_timer_wrap.c` |
| INV-19 | A deadline miss is counted at most once per job. | `job_missed` flag (code), `test_periodic.c` |

## Memory invariants

| # | Invariant | Enforced by |
|---|---|---|
| INV-20 | Every live heap block is reachable from the arena head exactly once; headers carry a magic. | `pool.c` (code), `test_heap.c` |
| INV-21 | Stack canary intact => the stack did not grow below its slot (best effort). | `mt_stack_check_canary` (code), `test_stack_overflow.c` |
| INV-22 | A task's stack region lies entirely within its slot. | `mt_task_create` bounds check (code), `test_invalid_task.c` |

## Trace invariants

| # | Invariant | Enforced by |
|---|---|---|
| INV-23 | Trace reads are chronological even across ring wrap. | `mt_trace_read` (code), `test_trace.c` |
| INV-24 | Lost events are always visible in the dropped counter. | `mt_trace_event_at` (code), `test_trace.c` |

## Notes

- These invariants are maintained by construction and covered by tests;
  METRON is not formally verified. There is no model checker or proof
  assistant behind any of this.
- Assertions are not compiled out; violations generally end in
  `mt_panic` with a UART message (target) or an interposable halt
  (simulator tests).
