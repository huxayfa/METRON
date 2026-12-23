"""Deterministic synthetic periodic task-set generation.

A task is a dict:
    {"name": str, "C": int, "T": int, "D": int, "prio": int}

Time units are nanoseconds. Priorities follow rate-monotonic order by
default (shorter period -> higher priority), matching METRON's
fixed-priority scheduler where a larger numeric priority is more
urgent.

All randomness is seeded; the same seed always yields the same set.
"""

from __future__ import annotations

import random


def uunifast(n: int, utilization: float, rng: random.Random) -> list[float]:
    """Uniformly distributed utilization values summing to `utilization`.

    Classic UUniFast recursion; requires 0 < utilization <= n.
    """
    if not 0 < utilization <= n:
        raise ValueError("utilization must be in (0, n]")
    utils = []
    remaining = utilization
    for i in range(1, n):
        nxt = remaining * (rng.random() ** (1.0 / (n - i)))
        utils.append(remaining - nxt)
        remaining = nxt
    utils.append(remaining)
    return utils


def generate_task_set(
    n: int,
    utilization: float,
    seed: int,
    *,
    periods: list[int] | None = None,
    deadline_ratio: float = 1.0,
    rm_priority: bool = True,
) -> list[dict]:
    """Generate a periodic task set at the given total utilization."""
    rng = random.Random(seed)
    if periods is None:
        periods = [1000 * (i + 2) for i in range(n)]
    if len(periods) < n:
        raise ValueError("not enough periods")
    periods = periods[:n]
    utils = uunifast(n, utilization, rng)
    tasks = []
    for i in range(n):
        T = periods[i]
        C = max(1, round(utils[i] * T))
        D = max(1, int(T * deadline_ratio))
        tasks.append({"name": f"t{i}", "C": C, "T": T, "D": D, "prio": 0})
    assign_rate_monotonic(tasks) if rm_priority else assign_deadline_monotonic(tasks)
    return tasks


def assign_rate_monotonic(tasks: list[dict]) -> None:
    order = sorted(range(len(tasks)), key=lambda i: (tasks[i]["T"], i))
    for rank, idx in enumerate(order):
        tasks[idx]["prio"] = len(tasks) - rank


def assign_deadline_monotonic(tasks: list[dict]) -> None:
    order = sorted(range(len(tasks)), key=lambda i: (tasks[i]["D"], i))
    for rank, idx in enumerate(order):
        tasks[idx]["prio"] = len(tasks) - rank


def utilization(tasks: list[dict]) -> float:
    return sum(t["C"] / t["T"] for t in tasks)
