#!/usr/bin/env python3
"""Opt-in performance regression check for the Wave 1-8 gains.

Usage (from the repository root):
    make perf-check
    python3 tools/perf-regression.py [--source .] [--loop-dir DIR] [--reps 3]

Runs tests/audit40/runtime_bench (built by `make bench`) three times per
case, takes the median, and compares it against the thresholds recorded in
docs/audit40/perf-thresholds.json. Exit code 0 means every case is within
its threshold; exit code 1 means at least one case breached it.

The loop cases (4M-step program with and without --trace) run only when
--loop-dir points at a directory holding loop1m.axb and test.pk, e.g. the
Wave 5 workload kept next to the audit logs; otherwise they are skipped,
not failed.

Deliberately NOT part of `make gate`: this repository's stated policy is
that gates impose no timing thresholds (Makefile `bench` comment and
docs/audit80/gates.md). Timing on a shared host varies, so the thresholds
carry generous headroom (roughly 2x the medians measured at the end of
Wave 8) and are a tripwire against large regressions, not a benchmark
suite. The paired before/after record lives in
docs/audit40/benchmark.json, produced by tools/audit40-bench.py.

Only the Python standard library is required.
"""
import argparse
import json
import statistics
import subprocess
import sys
import time
from pathlib import Path

# (case, runtime_bench args, metric field in its JSON output)
RUNTIME_BENCH_CASES = [
    ("vm_5000000", ["vm", "5000000"], "ns"),
    ("alloc_16384_allocate", ["alloc", "16384"], "allocate_ns"),
    ("alloc_16384_free", ["alloc", "16384"], "free_ns"),
    ("alloc_8192_allocate", ["alloc", "8192"], "allocate_ns"),
    ("alloc_8192_free", ["alloc", "8192"], "free_ns"),
    ("asm_1000000", ["asm", "1000000"], "ns"),
    ("asm_250000", ["asm", "250000"], "ns"),
]


def run_case(cmd, reps):
    samples = []
    for _ in range(reps):
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
        if proc.returncode != 0:
            raise RuntimeError(f"{' '.join(map(str, cmd))}: rc={proc.returncode}; "
                               f"{proc.stdout[:200]!r} {proc.stderr[:200]!r}")
        samples.append(proc.stdout)
    return samples


def loop_ms(axi, loop_dir, trace, reps):
    cmd = [str(axi), "run", "loop1m.axb", "main", "0", "--fuel", "20000000",
           "--trusted-key", "test.pk"]
    if trace:
        cmd.append("--trace")
    samples = []
    for _ in range(reps):
        t0 = time.monotonic()
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120,
                              cwd=str(loop_dir))
        dt = (time.monotonic() - t0) * 1000.0
        if proc.returncode != 0:
            raise RuntimeError(f"loop trace={int(trace)}: rc={proc.returncode}; "
                               f"{proc.stdout[:200]!r} {proc.stderr[:200]!r}")
        samples.append(dt)
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", default=Path("."), type=Path)
    parser.add_argument("--loop-dir", default=None, type=Path)
    parser.add_argument("--reps", default=3, type=int)
    parser.add_argument("--thresholds", default=None, type=Path)
    args = parser.parse_args()
    source = args.source.resolve()
    thresholds_path = args.thresholds or source / "docs/audit40/perf-thresholds.json"
    thresholds = json.loads(thresholds_path.read_text())
    bench = source / "build/audit40/runtime_bench"
    if not bench.exists():
        parser.error(f"{bench} not found; run `make bench` first")
    if not 1 <= args.reps <= 10:
        parser.error("reps must be between 1 and 10")

    failures = []
    for name, bench_args, field in RUNTIME_BENCH_CASES:
        limit_ms = thresholds[name]
        rows = [json.loads(out) for out in run_case([str(bench), *bench_args], args.reps)]
        median_ms = statistics.median(row[field] for row in rows) / 1e6
        status = "PASS" if median_ms <= limit_ms else "FAIL"
        print(f"{name}: median {median_ms:.3f} ms (limit {limit_ms:.3f} ms) {status}")
        if status == "FAIL":
            failures.append(name)

    loop_dir = args.loop_dir
    if loop_dir is not None and (loop_dir / "loop1m.axb").exists() and (loop_dir / "test.pk").exists():
        axi = source / "build/axi"
        for trace in (False, True):
            name = f"loop_4m_trace_{int(trace)}"
            limit_ms = thresholds[name]
            samples = loop_ms(axi, loop_dir, trace, args.reps)
            median_ms = statistics.median(samples)
            status = "PASS" if median_ms <= limit_ms else "FAIL"
            print(f"{name}: median {median_ms:.1f} ms "
                  f"(samples {[f'{s:.1f}' for s in samples]}, limit {limit_ms:.1f} ms) {status}")
            if status == "FAIL":
                failures.append(name)
    elif loop_dir is not None:
        print(f"loop cases skipped: {loop_dir} lacks loop1m.axb/test.pk")

    if failures:
        print(f"PERF-REGRESSION: FAIL ({', '.join(failures)})")
        return 1
    print("PERF-REGRESSION: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
