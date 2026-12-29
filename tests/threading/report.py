"""Validate and summarize the BM-502 native diagnostic CSV (Python 3.11)."""

import csv
import statistics
import sys
from pathlib import Path


def summarize(path: Path, short: bool) -> None:
    cases = ("private", "read", "write", "allocate")
    columns = "round,case,workers,ops,checksum,wall_ns,acquire_ns,stopped_ns,cpu_ns".split(",")
    records = {}
    with path.open(encoding="ascii", newline="") as raw:
        reader = csv.reader(raw)
        if next(reader, None) != columns:
            raise ValueError("unexpected BM-502 header")
        for row in reader:
            if len(row) != len(columns):
                raise ValueError("unexpected column count")
            test = row[1]
            run, workers, ops, checksum, wall, acquire, stopped, cpu = map(int, row[:1] + row[2:])
            key = test, workers, run
            if test not in cases or workers not in (1, 2, 4) or run not in range(1, 8):
                raise ValueError(f"unexpected combination {key}")
            expected_ops = 65536 if short else (524288 if test == "allocate" else 33554432)
            if ops != expected_ops or checksum != (ops if test == "allocate" else ops * 255 // 2):
                raise ValueError(f"workload mismatch {key}")
            if key in records or not 0 < stopped <= wall or min(cpu, acquire) < 0:
                raise ValueError(f"duplicate or invalid timing {key}")
            records[key] = wall, acquire, stopped, cpu
    if len(records) != 84:
        raise ValueError("need all seven rounds of 12 configurations")
    print("case workers wall_ms acquire_ms stopped_ms cpu_ms speedup relative_MAD")
    median = statistics.median
    for test in cases:
        for workers in (1, 2, 4):
            runs = [records[test, workers, n] for n in range(1, 8)]
            timings = [median(column) / 1e6 for column in zip(*runs)]
            ratios = [records[test, 1, n][0] / sample[0] for n, sample in enumerate(runs, 1)]
            ratio = median(ratios)
            spread = median(abs(value - ratio) for value in ratios) / ratio
            print(test, workers, *(f"{ms:.5f}" for ms in timings), f"{ratio:.3f}", f"{spread:.1%}")
    print("sub-ms batches", sum(sample[0] < 1_000_000 for sample in records.values()))
    print("zero CPU samples", sum(sample[3] == 0 for sample in records.values()))


if __name__ == "__main__":
    if len(sys.argv) != 2 and not (len(sys.argv) == 3 and sys.argv[2] == "--short"):
        sys.exit("usage: python tests/threading/report.py path/to/samples.csv [--short]")
    summarize(Path(sys.argv[1]), len(sys.argv) == 3)
