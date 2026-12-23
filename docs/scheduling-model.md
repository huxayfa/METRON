# METRON scheduling model

Status: implemented (fixed-priority preemptive); round-robin among
equal priorities is optional. EDF and admission control are not
implemented.

## 1. Task model

A task is a single-threaded execution context with:

- a unique id (monotonic, never reused for a different live task),
- an explicit state,
- a **base priority** and an **effective priority** (equal unless
  inherited through a mutex),
- a statically allocated stack,
- an entry function and argument,
- optional period and relative deadline.

Tasks are created in `mt_task_create()` (`src/task/task.c`), which
validates the configuration before anything enters the scheduler:

| Invalid condition | Result |
|---|---|
| NULL entry / NULL out-param | `MT_ERR_INVAL` |
| priority 0 (reserved for idle) or >= `METRON_MAX_PRIORITIES` | `MT_ERR_INVAL` |
| stack size < `METRON_STACK_MIN`, > slot size, or not 16-byte aligned | `MT_ERR_INVAL` |
| deadline > period (when periodic) | `MT_ERR_INVAL` |
| TCB pool exhausted | `MT_ERR_NOMEM` |

## 2. Task states

```
            create
  UNUSED -----------> READY <---------------------+
                        |  \                     |
             dispatch   |   \  suspend           | resume
                        v    v                   |
                     RUNNING  SUSPENDED ---------+
                        |
             block      |       release / wake / timeout
                        v                |
                     BLOCKED ------------+
                        |
             exit       |
                        v
                   TERMINATED --(slot reuse)--> UNUSED
```

| From | To | Trigger |
|---|---|---|
| UNUSED | READY | `mt_task_create` |
| READY | RUNNING | scheduler dispatch |
| RUNNING | READY | preemption, yield, quantum expiry |
| RUNNING | BLOCKED | sleep, mutex/sem/event wait, wait_period |
| BLOCKED | READY | wake-up (object, timeout, release) |
| READY/RUNNING/BLOCKED | SUSPENDED | `mt_task_suspend` (if not blocked) |
| SUSPENDED | READY | `mt_task_resume` |
| any | TERMINATED | `mt_task_terminate` / `mt_task_exit` |

Illegal transitions are rejected by the API (`MT_ERR_STATE`) or would
panic; the invariants are listed in [invariants.md](invariants.md).

## 3. Fixed-priority policy

- **Priority ordering:** larger numeric priority = more urgent.
  Priority 0 is the idle task, which is implicit: it is never in a ready
  queue and runs only when no task is ready.
- **Selection:** highest-priority non-empty ready queue, FIFO within a
  priority. O(number of bitmap words) with a bitmap plus `__builtin_clz`.
- **Preemption:** when a task becomes ready (wake, release, resume,
  create) with priority strictly greater than the running task's
  effective priority, `need_resched` is set and the switch happens at
  the next scheduler entry (IRQ exit on the target, checkpoint/schedule
  in the simulator).
- **Equal priority:** FIFO by default; `mt_sched_yield()` rotates the
  caller to the tail. With round-robin enabled, a one-shot quantum timer
  (`METRON_RR_QUANTUM_NS`, runtime-adjustable) rotates the running task
  after its slice.
- **Idle:** lowest task runs `wfi` on the target; in the simulator it
  advances the virtual clock to the next event.

`mt_sched_next()` (`src/scheduler/sched.c`) is the single decision point
on the target: it returns the task whose saved frame will be resumed.
It updates state, statistics and the ready queue exactly once per real
switch.

## 4. Blocking and wake-up

- A blocking call inserts the task into the object's wait list (priority
  ordered, FIFO within equal priority), records a block reason, arms an
  optional timeout timer, and calls the port's scheduling mechanism.
- Wake-up is performed under interrupts-off by the object that owns the
  wait list: semaphores and mutexes hand the resource directly to the
  highest-priority waiter; events wake all waiters, which re-evaluate
  their condition.
- Timeouts remove the task from the wait list in the timer callback
  before waking it with `MT_ERR_TIMEOUT`.
- A blocked task is never in a ready queue; a ready task is never in a
  wait list (except the transient handoff window inside one critical
  section).

## 5. Periodic task model

`mt_task_create` with `period > 0` gives:

- an initial job at creation (`job_active = true`),
- a periodic release timer,
- a per-job deadline timer (`abs_deadline = release + deadline`),
- `mt_task_wait_period()` to block until the next release,
- `mt_task_job_complete()` to finish the job and check its deadline.

Documented semantics (a small-RTOS model, not a queueing model):

- **One outstanding job per task.** A release while the previous job is
  still active counts a deadline miss and starts the next job; jobs are
  not queued. Releases that arrive while the task is running or ready
  are counted in `pending_releases` and consumed by `wait_period`.
- A deadline miss is counted once per job, by whichever comes first:
  the deadline timer, a late `job_complete`, or the next release.
- Deadline `0` means "no deadline tracking" (period-only releases).
- There is no admission control: creating more work than the CPU can
  handle is allowed and shows up as misses.

## 6. Response-time analysis

`tools/rta.py` implements the classical preemptive fixed-priority
response-time recurrence for independent tasks with unique priorities:

```
R_i = C_i + B_i + sum over j in hp(i) of ceil(R_i / T_j) * C_j
```

where `hp(i)` is the set of tasks with higher priority, `C_j` the
worst-case execution time, `T_j` the period (minimum inter-arrival),
`B_i` the maximum blocking time (e.g. one lower-priority critical
section under PI). Schedulable if the least fixed point `R_i <= D_i`
for every task.

**Assumptions (explicitly required for the bound):** independent
periodic/sporadic tasks, no self-suspension, unique fixed priorities,
preemptive scheduling with zero overhead, `D <= T`, known WCETs, and
bounded blocking. Outside this model (overheads, shared caches, IRQ
interference, non-unique priorities) the numbers are not guarantees.

The test suite cross-checks RTA against an independently written
discrete-event model (`tools/sched_model.py`): if RTA says schedulable
the model must show no miss, and a model miss must imply RTA does not
claim schedulability (`tests/python/test_rta.py`).

## 7. What fixed priority does not give you

A fixed-priority scheduler does not by itself guarantee that every task
meets its deadline. Schedulability depends on the task set (utilization,
periods, deadlines, blocking) and must be argued with analysis, not
observed from a benchmark. METRON makes no hard real-time guarantee for
arbitrary workloads.

## 8. Evidence

- Unit: `tests/unit/test_rq.c` (ready queue/bitmap), `test_waitlist.c`
  (priority-ordered wait lists).
- Integration: `tests/integration/test_preempt.c`,
  `test_sleep.c`, `test_sem.c`, `test_event.c`, `test_mutex_pi.c`,
  `test_periodic.c`.
- Failure: `tests/failure/test_invalid_task.c`.
- Experiments: `benchmarks/host/sim_suite.c` scenarios `sched_n*`,
  `eq_rr_*`, `interference_*`, `miss_u*`; results in
  `experiments/results/`.
