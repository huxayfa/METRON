"""Parse and analyze METRON trace exports.

The kernel exports CSV lines:

    timestamp_ns,type,task,arg

`type` is a symbolic event name, `task` is a task id (or "-" for
kernel-wide events), `arg` is a type-specific payload (for `switch`:
the id of the task being switched *out*; the `task` column is the task
being switched *in*).

The trace ring keeps the most recent events; events lost to overflow
are reported separately by the kernel (mt_trace_dropped()) and are not
present in the CSV.
"""

from __future__ import annotations

import argparse
import csv
import io
import sys
from collections import Counter, defaultdict

TASKLESS = "-"


def load_trace(source) -> list[dict]:
    """Load a trace from a path or file-like object."""
    if hasattr(source, "read"):
        text = source.read()
    else:
        with open(source, encoding="utf-8") as f:
            text = f.read()
    events = []
    reader = csv.DictReader(io.StringIO(text))
    required = {"timestamp_ns", "type", "task", "arg"}
    if not required.issubset(reader.fieldnames or []):
        raise ValueError(f"missing columns: {required - set(reader.fieldnames or [])}")
    for row in reader:
        events.append(
            {
                "timestamp_ns": int(row["timestamp_ns"]),
                "type": row["type"],
                "task": None if row["task"] == TASKLESS else int(row["task"]),
                "arg": None if row["arg"] == TASKLESS else int(row["arg"]),
            }
        )
    return events


def type_counts(events: list[dict]) -> Counter:
    return Counter(e["type"] for e in events)


def timeline(events: list[dict]) -> list[dict]:
    """Reconstruct running intervals from switch events.

    Each switch event means: at timestamp_ns, `task` starts running
    (it preempted or followed `arg`). Returns [{"task", "start", "end"}]
    ending at the last event's timestamp.
    """
    intervals = []
    running = None
    for ev in events:
        if ev["type"] != "switch":
            continue
        if running is not None:
            intervals.append(
                {"task": running["task"], "start": running["start"], "end": ev["timestamp_ns"]}
            )
        running = {"task": ev["task"], "start": ev["timestamp_ns"]}
    if running is not None and events:
        intervals.append(
            {"task": running["task"], "start": running["start"], "end": events[-1]["timestamp_ns"]}
        )
    return intervals


def per_task_runtime(events: list[dict]) -> dict[int, int]:
    totals = defaultdict(int)
    for iv in timeline(events):
        if iv["task"] is not None:
            totals[iv["task"]] += iv["end"] - iv["start"]
    return dict(sorted(totals.items()))


def summary(events: list[dict]) -> dict:
    switches = sum(1 for e in events if e["type"] == "switch")
    span = events[-1]["timestamp_ns"] - events[0]["timestamp_ns"] if events else 0
    return {
        "events": len(events),
        "span_ns": span,
        "switches": switches,
        "type_counts": dict(sorted(type_counts(events).items())),
        "per_task_runtime_ns": per_task_runtime(events),
        "irq_entries": sum(1 for e in events if e["type"] == "irq_enter"),
        "deadline_misses": sum(1 for e in events if e["type"] == "deadline_miss"),
        "defer_drops": sum(1 for e in events if e["type"] == "defer_drop"),
    }


def format_report(summary_dict: dict) -> str:
    lines = [
        f"events: {summary_dict['events']}  span: {summary_dict['span_ns']} ns  "
        f"switches: {summary_dict['switches']}",
        f"interrupts: {summary_dict['irq_entries']}  "
        f"deadline misses: {summary_dict['deadline_misses']}  "
        f"defer drops: {summary_dict['defer_drops']}",
        "event types:",
    ]
    for name, count in summary_dict["type_counts"].items():
        lines.append(f"  {name:16s} {count}")
    lines.append("per-task runtime (ns):")
    for task, runtime in summary_dict["per_task_runtime_ns"].items():
        lines.append(f"  task {task}: {runtime}")
    return "\n".join(lines)


def plot_timeline(events: list[dict], path: str) -> None:
    """Write a Gantt-style task timeline as a PNG."""
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    intervals = [iv for iv in timeline(events) if iv["task"] is not None]
    if not intervals:
        raise ValueError("no switch events to plot")
    tasks = sorted({iv["task"] for iv in intervals})
    fig, ax = plt.subplots(figsize=(10, 0.6 * len(tasks) + 1.5))
    for iv in intervals:
        y = tasks.index(iv["task"])
        ax.barh(y, iv["end"] - iv["start"], left=iv["start"],
                height=0.6, color=f"C{iv['task'] % 10}")
    ax.set_yticks(range(len(tasks)))
    ax.set_yticklabels([f"task {t}" for t in tasks])
    ax.set_xlabel("time (ns)")
    ax.set_title("METRON task timeline (from trace)")
    fig.tight_layout()
    fig.savefig(path, dpi=120)
    plt.close(fig)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", help="CSV trace file")
    parser.add_argument("--plot", help="write a timeline PNG here")
    parser.add_argument("--json", action="store_true", help="print summary as JSON")
    args = parser.parse_args(argv[1:])

    events = load_trace(args.trace)
    if not events:
        print("empty trace", file=sys.stderr)
        return 1
    s = summary(events)
    if args.json:
        import json

        print(json.dumps(s, indent=2))
    else:
        print(format_report(s))
    if args.plot:
        plot_timeline(events, args.plot)
        print(f"wrote {args.plot}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
