"""Replay local NovaCLR diagnostic archives. Requires docs/development/requirements.txt.

Run python -B tests/replay_native.py from the checkout. A nonzero exit identifies
the failing archive or rejection test. Does not build or retime a workload.
"""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SCALAR = "docs/evidence/scalar-20261218.json"
SDK = "tests/sdk/metrics/local-scalar.json"
MIT_SDK = "tests/sdk/metrics/mit-scalar.json"
BATCH_SDK = "tests/sdk/metrics/batch.json"
PACKAGE_SIZES = "tests/sdk/size/windows-x64.json"
CHECKS = [
    ("benchmarks/native/run.py", "verify", SCALAR),
    ("tests/benchmark_native/rejections.py", SCALAR),
    ("tests/gc/diagnostic.py", "tests/gc/diagnostic-20261218.jsonl"),
    ("tests/dispatch/diagnose.py", "verify", "tests/dispatch/bm301.json"),
    ("tests/collections/replay.py",),
    ("tests/generics/diagnostic.py", "tests/generics/diagnostic-20261218.json"),
    ("tests/semantics/metrics/diagnostic.py", "tests/semantics/metrics/diagnostic-20261218.json"),
    ("tests/semantics/metrics/nested.py", "tests/semantics/metrics/nested-20261218.json"),
    ("tests/aot/metrics/measure.py", "tests/aot/metrics/samples.txt", "--replay"),
    ("tests/aot/metrics/measure.py", "tests/aot/metrics/repeat.txt", "--replay"),
    ("tests/aot/metrics/test_measure.py",),
    ("tests/dhe/metrics/verify.py",),
    ("tests/threading/report.py", "tests/threading/bm502.csv"),
    ("tests/threading/report.py", "tests/threading/bm502-short.csv", "--short"),
    ("tests/sdk/metrics/run.py", "verify", SDK),
    ("tests/sdk/metrics/rejections.py", SDK),
    ("tests/sdk/metrics/run.py", "verify", MIT_SDK),
    ("tests/sdk/metrics/rejections.py", MIT_SDK),
    ("tests/sdk/metrics/run.py", "verify", BATCH_SDK),
    ("tests/sdk/metrics/rejections.py", BATCH_SDK),
    ("tests/sdk/size/measure.py", "verify", PACKAGE_SIZES),
    ("tests/sdk/size/rejections.py", PACKAGE_SIZES),
]


def main():
    for check in CHECKS:
        print("+", *check, flush=True)
        subprocess.run([sys.executable, "-B", *check], cwd=ROOT, timeout=120, check=True)
    print(f"Native diagnostic replay OK: {len(CHECKS)} checks (no timing)")


if __name__ == "__main__":
    main()
