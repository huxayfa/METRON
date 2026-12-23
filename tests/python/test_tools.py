"""Tests for statistics and trace-analysis tools."""

import io

import stats
import trace_analyze


def test_percentile_nearest_rank():
    s = list(range(1, 101))
    assert stats.percentile(s, 95) == 95
    assert stats.percentile(s, 99) == 99
    assert stats.percentile(s, 50) == 50
    assert stats.percentile([1, 2, 3], 50) == 2


def test_summarize():
    out = stats.summarize([3, 1, 2])
    assert out["n"] == 3
    assert out["min"] == 1
    assert out["max"] == 3
    assert out["median"] == 2


def test_trace_parse_and_timeline():
    csv_text = (
        "timestamp_ns,type,task,arg\n"
        "100,switch,1,-\n"
        "200,switch,2,1\n"
        "500,switch,1,2\n"
        "700,irq_enter,1,0\n"
        "800,irq_exit,1,0\n"
        "900,switch,2,1\n"
    )
    events = trace_analyze.load_trace(io.StringIO(csv_text))
    assert len(events) == 6
    assert events[1]["task"] == 2
    assert events[1]["arg"] == 1

    iv = trace_analyze.timeline(events)
    assert iv[0] == {"task": 1, "start": 100, "end": 200}
    assert iv[1] == {"task": 2, "start": 200, "end": 500}
    assert iv[2] == {"task": 1, "start": 500, "end": 900}
    assert iv[3] == {"task": 2, "start": 900, "end": 900}

    runtime = trace_analyze.per_task_runtime(events)
    assert runtime[1] == (200 - 100) + (900 - 500)
    assert runtime[2] == (500 - 200) + 0

    s = trace_analyze.summary(events)
    assert s["switches"] == 4
    assert s["irq_entries"] == 1
