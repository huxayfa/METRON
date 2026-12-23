"""Response-time analysis for preemptive fixed-priority scheduling.

Model assumptions (see docs/scheduling-model.md):
  * independent periodic or sporadic tasks,
  * unique fixed priorities, preemptive, no self-suspension,
  * relative deadline D <= period T,
  * worst-case execution times C are known constants,
  * blocking B (e.g. one lower-priority critical section under a
    priority-inheritance mutex) is bounded and known,
  * no overheads (context switch, interrupt) are included in C.

The response time of task i is the least fixed point of:

    R_i = C_i + B_i + sum_{j in hp(i)} ceil(R_i / T_j) * C_j

which is necessary and sufficient for schedulability of task i under
these assumptions (Audsley et al.). If the recurrence exceeds D_i the
task set is unschedulable by this test.

This is an *analysis bound* under a model, not a measurement of a real
system: WCET values must come from elsewhere, and no finite benchmark
can prove a WCET.
"""

from __future__ import annotations

import json
import sys


def utilization(tasks: list[dict]) -> float:
    return sum(t["C"] / t["T"] for t in tasks)


def rm_utilization_bound(n: int) -> float:
    """Liu & Layland rate-monotonic bound n*(2^(1/n)-1)."""
    return n * (2 ** (1.0 / n) - 1)


def response_time(task: dict, higher: list[dict], blocking: int = 0) -> int:
    """Least fixed point R of the response-time recurrence, or None if
    it exceeds the deadline (iteration capped at the deadline)."""
    C = task["C"]
    D = task["D"]
    R = C + blocking
    for _ in range(10_000):
        interference = sum(-(-R // t["T"]) * t["C"] for t in higher)
        R_next = C + blocking + interference
        if R_next == R:
            break
        R = R_next
        if R > D:
            return None
    return R if R <= D else None


def analyze(tasks: list[dict], blocking: dict | None = None) -> dict:
    """Full RTA over a task set. Returns per-task results and the verdict."""
    blocking = blocking or {}
    results = []
    schedulable = True
    for task in sorted(tasks, key=lambda t: -t["prio"]):
        higher = [t for t in tasks if t["prio"] > task["prio"]]
        R = response_time(task, higher, blocking.get(task["name"], 0))
        results.append(
            {
                "name": task["name"],
                "prio": task["prio"],
                "C": task["C"],
                "T": task["T"],
                "D": task["D"],
                "R": R,
                "ok": R is not None,
            }
        )
        if R is None:
            schedulable = False
    U = utilization(tasks)
    return {
        "tasks": results,
        "utilization": U,
        "rm_bound": rm_utilization_bound(len(tasks)),
        "schedulable": schedulable,
        "deadline_monotonic_note": (
            "RTA is sufficient for this model; a task set failing it may "
            "still meet all deadlines in a particular execution."
        ),
    }


def main(argv: list[str]) -> int:
    if len(argv) > 1:
        with open(argv[1], encoding="utf-8") as f:
            tasks = json.load(f)
    else:
        from taskset_gen import generate_task_set

        tasks = generate_task_set(5, 0.7, seed=1)
    result = analyze(tasks)
    print(json.dumps(result, indent=2))
    return 0 if result["schedulable"] else 1


if __name__ == "__main__":
    sys.path.insert(0, __file__.rsplit("/", 1)[0])
    sys.exit(main(sys.argv))
