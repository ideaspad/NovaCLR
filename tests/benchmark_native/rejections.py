"""Replay a real diagnostic, then reject corrupt copies without touching the original."""

from copy import deepcopy
import json
from pathlib import Path
import sys

from jsonschema import ValidationError

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "benchmarks/native"))
from run import verify


def reject(original, *path, value):
    data = deepcopy(original)
    item = data
    for part in path[:-1]:
        item = item[part]
    item[path[-1]] = value
    try:
        verify(data)
    except (ValidationError, ValueError):
        return
    raise AssertionError(f"accepted mutation at {path}")


def main(path):
    data = json.loads(path.read_text(encoding="utf-8"))
    verify(data)
    rows = data["processes"]
    reject(data, "backend", value="jit-tiering-off")
    reject(data, "runtime", value="microsoft-dotnet")
    reject(data, "artifacts", "host.exe", value="")
    reject(data, "processes", value=rows[:-1])
    reject(data, "processes", 0, "run_id", value=rows[1]["run_id"])
    reject(data, "processes", 0, "frequency", value=rows[0]["frequency"]+1)
    reject(data, "processes", 0, "round", value=2)
    for i, row in enumerate(rows):
        if row["round"] != 1:
            continue
        if row["path"] == "ir":
            reject(data, "processes", i, "short", "cache_hits", value=127)
            reject(data, "processes", i, "dense", "ir_bytes", value=1)
            for column in (0, 1, 2, 3, 4, 5):
                reject(data, "processes", i, "dense", "rows", 127, column, value=999999)
        elif row["path"] == "startup":
            reject(data, "processes", i, "ticks", 0, value=0)
            reject(data, "processes", i, "results", 1, value=11)
        else:
            reject(data, "processes", i, "ops", value=65535)
            reject(data, "processes", i, "checksum", value=5)
            reject(data, "processes", i, "preflight", value=-1)
    print("BM-101/102/103 replay and rejection controls OK")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: python -B tests/benchmark_native/rejections.py report.json")
    main(Path(sys.argv[1]))
