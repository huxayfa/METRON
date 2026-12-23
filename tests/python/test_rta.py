"""Tests for the RTA tool and its cross-check against the independent
discrete-event scheduling model."""

import rta
from sched_model import hyperperiod, simulate
from taskset_gen import generate_task_set, utilization


def task(name, C, T, D=None, prio=1):
    return {"name": name, "C": C, "T": T, "D": D or T, "prio": prio}


def test_single_task():
    res = rta.analyze([task("a", 1, 5)])
    assert res["schedulable"]
    assert res["tasks"][0]["R"] == 1
    assert res["utilization"] == 0.2


def test_two_tasks_response_times():
    a = task("a", 1, 4, prio=2)
    b = task("b", 2, 6, prio=1)
    res = rta.analyze([a, b])
    by_name = {t["name"]: t for t in res["tasks"]}
    assert by_name["a"]["R"] == 1
    # R = 2 + ceil(R/4)*1: 2 -> 3 -> 3
    assert by_name["b"]["R"] == 3
    assert res["schedulable"]


def test_unschedulable():
    a = task("a", 2, 4, prio=2)
    b = task("b", 3, 5, prio=1)
    res = rta.analyze([a, b])
    assert not res["schedulable"]
    assert res["tasks"][1]["R"] is None


def test_rm_bound_monotonic():
    bounds = [rta.rm_utilization_bound(n) for n in range(1, 8)]
    assert bounds[0] == 1.0
    assert all(bounds[i] > bounds[i + 1] for i in range(len(bounds) - 1))
    assert abs(bounds[-1] - 0.728) < 0.01


def test_rta_sufficient_against_model():
    """If RTA says schedulable, the independent model must show no miss.
    If the model shows a miss, RTA must not claim schedulability."""
    checked = 0
    for seed in range(25):
        u = 0.4 + 0.02 * (seed % 25)  # 0.40 .. 0.88
        ts = generate_task_set(4, u, seed)
        if utilization(ts) >= 1.0:
            continue
        res = rta.analyze(ts)
        h = hyperperiod(ts)
        sim = simulate(ts, horizon=2 * h)
        if res["schedulable"]:
            assert not sim["misses"], (seed, ts, sim["misses"])
        if sim["misses"]:
            assert not res["schedulable"], (seed, ts)
        checked += 1
    assert checked > 15


def test_model_detects_miss():
    # 3 tasks, each 50% CPU, same period => 150% utilization.
    ts = [task("a", 5, 10, prio=3), task("b", 5, 10, prio=2), task("c", 5, 10, prio=1)]
    sim = simulate(ts, horizon=20)
    assert sim["misses"]
    assert not rta.analyze(ts)["schedulable"]
