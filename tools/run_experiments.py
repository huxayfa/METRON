#!/usr/bin/env python3
"""Run the METRON experiment suite and produce reproducible artifacts.

Artifacts written to --out (default experiments/results):
    results.json   every parsed RESULT plus run metadata
    results.csv    flat name,value table
    report.md      human-readable report with tables
    plots/*.png    charts generated from the measured values

The script never invents data: every number comes from running the
built binaries in this checkout. Host-simulation numbers are labeled as
simulation; QEMU numbers are labeled as emulation. If a prerequisite
(e.g. qemu-system-riscv32) is missing, that section is skipped and the
report says so.
"""

from __future__ import annotations

import argparse
import csv
import datetime
import json
import os
import platform
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QEMU_ENV = "QEMU_RISCV32"


def run(cmd: list[str], env: dict | None = None, timeout: int = 600) -> str:
    full_env = dict(os.environ)
    if env:
        full_env.update(env)
    proc = subprocess.run(
        cmd,
        cwd=ROOT,
        env=full_env,
        capture_output=True,
        text=True,
        timeout=timeout,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"{proc.stdout}\n{proc.stderr}"
        )
    return proc.stdout


def first_line(cmd: list[str]) -> str:
    try:
        out = subprocess.run(cmd, capture_output=True, text=True, timeout=20)
        return (out.stdout or out.stderr).splitlines()[0]
    except (OSError, subprocess.SubprocessError):
        return "unavailable"


def find_qemu() -> str | None:
    candidate = os.environ.get(QEMU_ENV) or shutil.which("qemu-system-riscv32")
    if candidate and os.access(candidate, os.X_OK):
        return candidate
    return None


def metadata(qemu: str | None) -> dict:
    git_rev = "uncommitted"
    git_dirty = True
    try:
        git_rev = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=ROOT, capture_output=True, text=True, check=True,
        ).stdout.strip()
        git_dirty = bool(
            subprocess.run(
                ["git", "status", "--porcelain"],
                cwd=ROOT, capture_output=True, text=True, check=True,
            ).stdout.strip()
        )
    except (OSError, subprocess.SubprocessError):
        pass
    return {
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(
            timespec="seconds"
        ),
        "git_revision": git_rev,
        "git_working_tree_dirty": git_dirty,
        "host_platform": platform.platform(),
        "python": platform.python_version(),
        "host_cc": first_line([os.environ.get("CC", "cc"), "--version"]),
        "clang": first_line([os.environ.get("CLANG", "clang"), "--version"]),
        "qemu_riscv32": first_line([qemu, "--version"]) if qemu else "unavailable",
        "measurement_note": (
            "Host simulator results are SIMULATION results with modeled "
            "time. QEMU results are EMULATION measurements at 100 ns mtime "
            "resolution, not hardware measurements."
        ),
    }


def parse_results(text: str) -> dict:
    out = {}
    for line in text.splitlines():
        if not line.startswith("RESULT "):
            continue
        parts = line.split(None, 2)
        if len(parts) != 3:
            continue
        _, name, value = parts
        try:
            out[name] = int(value)
        except ValueError:
            try:
                out[name] = float(value)
            except ValueError:
                out[name] = value
    return out


def plot_all(results: dict, outdir: str) -> list[str]:
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    plots_dir = os.path.join(outdir, "plots")
    os.makedirs(plots_dir, exist_ok=True)
    written = []
    sim = results.get("simulation", {})
    tgt = results.get("target_qemu", {})

    def save(fig, name):
        path = os.path.join(plots_dir, name)
        fig.tight_layout()
        fig.savefig(path, dpi=120)
        plt.close(fig)
        written.append(path)

    # 1. deadline misses vs utilization
    points = sorted(
        (int(k.removeprefix("miss_u")), v) for k, v in sim.items()
        if k.startswith("miss_u")
    )
    if points:
        fig, ax = plt.subplots(figsize=(6, 3.5))
        ax.plot([p[0] for p in points], [p[1] for p in points], "o-")
        ax.set_xlabel("total utilization (%)")
        ax.set_ylabel("deadline misses")
        ax.set_title("Deadline misses vs utilization (5 tasks, RM priorities)")
        ax.grid(True, alpha=0.3)
        save(fig, "deadline_misses_vs_utilization.png")

    # 2. priority inversion
    if "inversion_pi_on_high_wait_ns" in sim and "inversion_pi_off_high_wait_ns" in sim:
        fig, ax = plt.subplots(figsize=(4.5, 3.5))
        vals = [sim["inversion_pi_off_high_wait_ns"], sim["inversion_pi_on_high_wait_ns"]]
        ax.bar(["without PI", "with PI"], vals, color=["C1", "C0"])
        ax.set_ylabel("high-priority wait (ns, simulated)")
        ax.set_title("Priority inversion: high task wait time")
        for i, v in enumerate(vals):
            ax.text(i, v, str(v), ha="center", va="bottom")
        save(fig, "priority_inversion.png")

    # 3. interference
    inter = sorted(
        (int(k[len("interference_hp"):].split("_")[0]), v)
        for k, v in sim.items()
        if k.startswith("interference_hp") and k.endswith("_low_max_resp_ns")
    )
    if inter:
        fig, ax = plt.subplots(figsize=(5, 3.5))
        ax.plot([i[0] for i in inter], [i[1] for i in inter], "s-")
        ax.set_xlabel("number of higher-priority tasks")
        ax.set_ylabel("low task max response (ns, simulated)")
        ax.set_title("Higher-priority interference")
        ax.grid(True, alpha=0.3)
        save(fig, "interference.png")

    # 4. switches vs task count
    sw = sorted(
        (int(k[len("sched_n"):].split("_")[0]), v)
        for k, v in sim.items()
        if k.startswith("sched_n") and k.endswith("_switches")
    )
    if sw:
        fig, ax = plt.subplots(figsize=(5, 3.5))
        ax.plot([s[0] for s in sw], [s[1] for s in sw], "o-")
        ax.set_xlabel("tasks")
        ax.set_ylabel("context switches")
        ax.set_title("Context switches vs task count (simulated)")
        ax.grid(True, alpha=0.3)
        save(fig, "switches_vs_tasks.png")

    # 5. trace timeline from a real exported trace
    trace_csv = os.path.join(outdir, "trace_demo.csv")
    if os.path.exists(trace_csv):
        try:
            import trace_analyze

            events = trace_analyze.load_trace(trace_csv)
            path = os.path.join(plots_dir, "trace_timeline.png")
            trace_analyze.plot_timeline(events, path)
            written.append(path)
        except (ValueError, OSError):
            pass

    # 6. target lateness percentiles
    names = ["timer_lateness_ns", "dispatch_lateness_ns"]
    if any(f"{n}_median" in tgt for n in names):
        fig, ax = plt.subplots(figsize=(6, 3.5))
        metrics = ["min", "median", "p95", "p99", "max"]
        width = 0.35
        for idx, name in enumerate(names):
            vals = [tgt.get(f"{name}_{m}", 0) for m in metrics]
            xs = [i + (idx - 0.5) * width for i in range(len(metrics))]
            ax.bar(xs, vals, width=width, label=name.replace("_ns", ""))
        ax.set_xticks(range(len(metrics)))
        ax.set_xticklabels(metrics)
        ax.set_ylabel("ns (QEMU emulation)")
        ax.set_title("Interrupt lateness percentiles on QEMU RISC-V32")
        ax.legend()
        save(fig, "target_lateness.png")

    return written


def markdown_report(meta: dict, results: dict, plots: list[str]) -> str:
    lines = ["# METRON experiment report", ""]
    lines.append(f"Generated: {meta['generated_utc']}  ")
    lines.append(f"Git revision: `{meta['git_revision']}`"
                 + (" (dirty working tree)" if meta["git_working_tree_dirty"] else ""))
    lines.append("")
    lines.append(f"- Host: {meta['host_platform']}")
    lines.append(f"- Host compiler: {meta['host_cc']}")
    lines.append(f"- Clang (RISC-V target): {meta['clang']}")
    lines.append(f"- QEMU RISC-V32: {meta['qemu_riscv32']}")
    lines.append("")
    lines.append(f"> {meta['measurement_note']}")
    lines.append("")

    for section, title in (
        ("simulation", "Host simulation results (deterministic, modeled time)"),
        ("target_qemu", "QEMU RISC-V32 target results (emulation, 100 ns mtime)"),
    ):
        data = results.get(section, {})
        lines.append(f"## {title}")
        lines.append("")
        if not data:
            lines.append("_Not run: prerequisite unavailable._")
            lines.append("")
            continue
        lines.append("| metric | value |")
        lines.append("|---|---|")
        for name in sorted(data):
            lines.append(f"| `{name}` | {data[name]} |")
        lines.append("")

    if plots:
        lines.append("## Plots")
        lines.append("")
        for p in plots:
            rel = os.path.relpath(p, os.path.dirname(os.path.dirname(p)))
            lines.append(f"![{os.path.basename(p)}]({rel})")
            lines.append("")

    lines.append("## Interpretation limits")
    lines.append("")
    lines.append("- Simulation numbers characterize scheduler policy, not CPU speed.")
    lines.append("- QEMU numbers are dominated by emulation overhead and do not")
    lines.append("  predict hardware behavior; they are not WCET evidence.")
    lines.append("- Response-time analysis gives a bound under a model; finite")
    lines.append("  measurements can neither prove nor refute it.")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", default=os.path.join(ROOT, "experiments", "results"))
    parser.add_argument("--skip-target", action="store_true")
    parser.add_argument("--skip-sim", action="store_true")
    args = parser.parse_args()

    outdir = os.path.abspath(args.out)
    os.makedirs(outdir, exist_ok=True)

    qemu = find_qemu()
    meta = metadata(qemu)
    results = {"metadata": meta, "simulation": {}, "target_qemu": {}}

    if not args.skip_sim:
        print("== building and running host simulation suite")
        run(["make", "build/host/benchmarks/sim_suite"])
        out = run([os.path.join("build", "host", "benchmarks", "sim_suite")])
        results["simulation"] = parse_results(out)

        run(["make", "build/host/benchmarks/trace_demo"])
        trace_csv = os.path.join(outdir, "trace_demo.csv")
        out = run(
            [os.path.join("build", "host", "benchmarks", "trace_demo")],
            env={"METRON_TRACE_OUT": trace_csv},
        )
        results["simulation"].update(parse_results(out))

    if not args.skip_target:
        if qemu is None:
            print(f"== skipping target: {QEMU_ENV} / qemu-system-riscv32 not found")
        else:
            print("== building and running target benchmark under QEMU")
            run(["make", "build/riscv32/benchmarks/target_bench"])
            out = run(
                ["scripts/run-qemu.sh", "build/riscv32/benchmarks/target_bench", "120"],
                env={QEMU_ENV: qemu},
                timeout=300,
            )
            results["target_qemu"] = parse_results(out)

    with open(os.path.join(outdir, "results.json"), "w", encoding="utf-8") as f:
        json.dump(results, f, indent=2)
        f.write("\n")

    with open(os.path.join(outdir, "results.csv"), "w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(["section", "metric", "value"])
        for section in ("simulation", "target_qemu"):
            for name, value in sorted(results[section].items()):
                writer.writerow([section, name, value])

    plots = plot_all(results, outdir)
    with open(os.path.join(outdir, "report.md"), "w", encoding="utf-8") as f:
        f.write(markdown_report(meta, results, plots))

    print(f"wrote {outdir}/results.json, results.csv, report.md, {len(plots)} plots")
    return 0


if __name__ == "__main__":
    sys.exit(main())
