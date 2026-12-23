# METRON synchronization

Status: implemented and tested (mutex with optional priority
inheritance, counting semaphore, event flags). No condition variables,
no reader/writer locks, no deadlock detection.

## 1. Common semantics

- Objects are statically allocated by the caller and initialized once.
- Wait lists are ordered by **effective priority (descending), FIFO
  within equal priority**.
- Blocking calls require task context; from interrupt context they
  return `MT_ERR_STATE`.
- `timeout == 0` means wait forever; otherwise a timeout returns
  `MT_ERR_TIMEOUT` after removing the task from the wait list.
- All list/state manipulation happens with interrupts disabled, so
  operations from interrupt context that are allowed (e.g.
  `mt_sem_give`, `mt_event_set`) are atomic with respect to tasks.
- Wake-up never happens "spuriously" from the object's point of view:
  the waker either hands over a resource or sets a condition, and the
  woken task revalidates it.

## 2. Mutex (`src/sync/mutex.c`)

- **Ownership:** only the owner may unlock (`MT_ERR_PERM` otherwise).
- **Recursion:** the owner may re-acquire; a recursion counter is kept.
  Unlocking the last level releases the mutex.
- **Handoff:** on unlock the mutex is transferred directly to the
  highest-priority waiter (no barging window).
- **Priority inheritance (optional per mutex):** while a waiter exists,
  the owner's effective priority is the maximum of its base priority and
  the highest waiter's effective priority. It is recomputed whenever a
  waiter arrives, leaves (wake or timeout), or ownership changes, and it
  cascades through chains of owned mutexes (a task can own several).
  When the owner no longer has waiters it drops back to its base
  priority (or to the boost from its other held mutexes).
- **Timeout:** a timed-out waiter is removed from the wait list by the
  timer callback and the owner's priority is recomputed.
- **Deadlock:** acquiring two mutexes in opposite orders can deadlock;
  METRON does **not** detect this. Self-deadlock on the same mutex is
  impossible because acquisition is recursive. Terminating a task that
  holds a mutex is refused (`MT_ERR_BUSY`) or panics on self-exit.

## 3. Counting semaphore (`src/sync/semaphore.c`)

- `count` in `[0, max]`; `take` blocks when 0, `give` wakes the
  highest-priority waiter directly (token handoff) or increments the
  count.
- `give` is allowed from interrupt context.
- **No priority inheritance**: a low-priority holder of the resource
  protected by a semaphore can be preempted by unrelated medium-priority
  tasks. That is genuine unbounded priority inversion and is kept
  deliberately as the comparison case for the inversion experiment.

## 4. Event flags (`src/sync/event.c`)

- 32-bit flag word, wait for ANY or ALL of a mask, optional clear on
  consumption.
- `set` wakes all waiters; each re-evaluates its condition and re-blocks
  with its remaining timeout if still unsatisfied. The herd is bounded
  by `METRON_MAX_TASKS`.
- `set` is allowed from interrupt context.

## 5. Priority inversion and inheritance

Priority inversion is the situation where a high-priority task waits for
a lower-priority task that holds a shared resource, while a
medium-priority task (not needing the resource) preempts the holder.
With a plain lock the high task's wait is unbounded by anything except
the medium task's execution.

Priority inheritance bounds it: the holder temporarily runs at the
highest waiter's priority, so medium-priority work cannot delay the
release.

Evidence (host simulation, deterministic):

| Experiment | Without PI | With PI |
|---|---|---|
| High-priority wait time (`inversion_*_high_wait_ns`) | 19600 ns | 4500 ns |

The integration test `tests/integration/test_mutex_pi.c` additionally
asserts the *ordering* (release before the medium task finishes only with
PI) and that the owner's observed priority is 3 while boosted, 1
otherwise. These are simulation numbers under a modeled workload, not a
guarantee for arbitrary systems; PI does not prevent deadlock and does
not bound inversion caused by semaphores or interrupt handlers.

## 6. Restrictions and failure modes

| Misuse | Behavior |
|---|---|
| unlock by non-owner | `MT_ERR_PERM` |
| lock/unlock uninitialized object | `MT_ERR_INVAL` |
| blocking call from ISR | `MT_ERR_STATE` |
| give an already-full semaphore | `MT_ERR_FULL` |
| wait list priority changes | waiter removed and reinserted in order |
| task exits holding a mutex | refused / panic (bounded policy) |

## 7. Evidence

- Unit: `tests/unit/test_waitlist.c`.
- Integration: `tests/integration/test_sem.c`, `test_event.c`,
  `test_mutex_pi.c`.
- Failure: `tests/failure/test_invalid_task.c` (misuse codes).
- Target: `tests/target/target_smoke.c` (PI ordering on QEMU).
- Experiments: `inversion_pi_on_high_wait_ns`,
  `inversion_pi_off_high_wait_ns`, `defer_*`.
