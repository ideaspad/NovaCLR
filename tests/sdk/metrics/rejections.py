"""python -B tests/sdk/metrics/rejections.py REPORT.json checks offline rejection paths."""

import argparse
import copy
import json
from pathlib import Path

from run import BATCH_SCOPE, SCALAR_SCOPE, verify


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    report = json.loads(parser.parse_args().report.read_text(encoding="utf-8"))
    verify(report)
    changes = [
        (("scope", "backend"), "unsupported"),
        (("manifest", "abi"), 2),
        (("sizes", "probe", "raw", "files", "Probe.dll", 1), "0" * 64),
        (("sizes", "vm", "stripped", "zip_bytes"), 0),
        (("runs", 1, "run_id"), report["runs"][0]["run_id"]),
        (("runs", 0, "width"), 32),
        (("runs", 0, "samples", 0, 1), 1),
        (("runs", 0, "samples", -1, 2), 0),
        (("runs", 1, "samples", 5, -1), 0),
        (("runs", 1, "samples"), []),
        (("runs",), report["runs"][:-1]),
    ]
    if report["scope"] == BATCH_SCOPE:
        grouped = next(i for i, run in enumerate(report["runs"]) if run["width"] == 1024)
        changes.extend([
            (("scope",), SCALAR_SCOPE),
            (("runs", grouped, "samples", 0, 0), 64),
            (("runs", grouped, "samples", 5, 1), 65536),
            (("runs", grouped, "samples", 5, 8), 0),
            (("runs", grouped, "samples", -1, 3), 0),
            (("runs", grouped, "samples", -1, 7), 10**15),
        ])
    for path, value in changes:
        altered = copy.deepcopy(report)
        parent = altered
        for key in path[:-1]:
            parent = parent[key]
        parent[path[-1]] = value
        try:
            verify(altered)
        except ValueError:
            continue
        raise AssertionError(f"accepted modified {path}")
    print(f"TASK-010 SDK metrics {len(changes)} rejections OK")


if __name__ == "__main__":
    main()
