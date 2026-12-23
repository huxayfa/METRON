"""Independent discrete-event model of preemptive fixed-priority
scheduling, used to cross-check response-time analysis.

This is a *model*, not METRON: it assumes zero overhead, exact
preemption, and known execution times. Its purpose is to test the RTA
implementation against an independently written simulator (and vice
versa): if RTA says a task set is schedulable, this model must show no
deadline miss over the simulated interval; if the model shows a miss,
RTA must not claim schedulability.

Priorities: larger number = more urgent (same convention as METRON).
"""

from __future__ import annotations


def simulate(tasks: list[dict], horizon: int, starts_at_zero: bool = True) -> dict:
    """Simulate one interval of length `horizon` (ns).

    Returns {"misses": [(time, task)], "completed": int, "switches": int}.
    Releases happen at k*T (k >= 0) within the horizon; each task's first
    job is released at t=0 when starts_at_zero.
    """
    jobs = []  # {"task": task, "release": int, "deadline": int, "remaining": int}
    misses = []
    completed = 0
    switches = 0
    t = 0
    for task in tasks:
        if starts_at_zero:
            jobs.append(
                {
                    "task": task,
                    "release": 0,
                    "deadline": task["D"],
                    "remaining": task["C"],
                }
            )
    next_release = {id(task): task["T"] for task in tasks}

    while t < horizon:
        # Release any new jobs at time t.
        for task in tasks:
            if next_release[id(task)] == t:
                jobs.append(
                    {
                        "task": task,
                        "release": t,
                        "deadline": t + task["D"],
                        "remaining": task["C"],
                    }
                )
                next_release[id(task)] += task["T"]
        if not jobs:
            t = min(next_release.values())
            continue
        # Pick highest priority (ties: earliest release, then insertion).
        job = max(jobs, key=lambda j: (j["task"]["prio"], -j["release"]))
        # Run until the next release or completion.
        next_event = min(next_release.values())
        run = min(job["remaining"], next_event - t)
        if run <= 0:
            run = min(job["remaining"], 1)
        t += run
        job["remaining"] -= run
        switches += 1
        if job["remaining"] == 0:
            jobs.remove(job)
            completed += 1
        # Check deadlines at t.
        for j in list(jobs):
            if t >= j["deadline"]:
                misses.append((t, j["task"]["name"]))
                jobs.remove(j)
    return {"misses": misses, "completed": completed, "switches": switches}


def hyperperiod(tasks: list[dict]) -> int:
    from math import gcd

    h = 1
    for task in tasks:
        h = h * task["T"] // gcd(h, task["T"])
    return h
