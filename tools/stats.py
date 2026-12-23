"""Summary statistics for METRON experiment samples.

Percentiles use the nearest-rank method on the sorted samples:
    p95 of n samples = sorted[ceil(0.95 * n) - 1]
The method is documented so numbers in reports can be reproduced.
"""

from __future__ import annotations


def percentile(sorted_samples: list[float], p: float) -> float:
    """Nearest-rank percentile (p in [0, 100]). Requires non-empty input."""
    if not sorted_samples:
        raise ValueError("percentile of empty sample set")
    if not 0 <= p <= 100:
        raise ValueError(f"percentile out of range: {p}")
    n = len(sorted_samples)
    rank = max(1, min(n, int(-(-p * n // 100))))  # ceil(p*n/100)
    return sorted_samples[rank - 1]


def summarize(samples: list[float]) -> dict:
    """Return min/median/p95/p99/max/mean/n for a sample list."""
    if not samples:
        return {"n": 0}
    s = sorted(samples)
    return {
        "n": len(s),
        "min": s[0],
        "median": percentile(s, 50),
        "p95": percentile(s, 95),
        "p99": percentile(s, 99),
        "max": s[-1],
        "mean": sum(s) / len(s),
    }


def format_summary(name: str, summary: dict, unit: str = "") -> str:
    if summary.get("n", 0) == 0:
        return f"{name}: no samples"
    suffix = f" {unit}" if unit else ""
    return (
        f"{name}: n={summary['n']} min={summary['min']:.0f}{suffix} "
        f"median={summary['median']:.0f}{suffix} "
        f"p95={summary['p95']:.0f}{suffix} p99={summary['p99']:.0f}{suffix} "
        f"max={summary['max']:.0f}{suffix}"
    )
