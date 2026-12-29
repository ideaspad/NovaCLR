"""Validate the archived BM-302 diagnostic offline. Never executes the recorded DLL."""

import argparse
import copy
from datetime import datetime
import hashlib
import json
from pathlib import Path
import re
from statistics import median

from verify import EXPECTED, FIELDS


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
INPUTS = {
    "tests/collections/collections_test.cpp", "tests/collections/verify.py",
    "tests/collections/Collections.cs", "tests/collections/Collections.csproj",
    "src/vm/collections/collections.h", "src/vm/collections/collections.cpp",
}
# Per successful call: result, cold objects/bytes, steady objects/bytes.
CASES = {
    "ListAt": (901, 2, 32, 2, 32),
    "Lookup": (-2, 3, 88, 3, 88),
    "Scan": (-1594394126, 1, 24, 0, 0),
}
KEYS = {
    "scope", "utc", "platform", "sdk", "runtime", "module_sha256", "corelib_sha256",
    "native_sha256", "inputs", "reference_and_actual", "batches",
}
CORE = "76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9"
MODULE = "1c5ce32ede398526b7ca77d001db7a210eb75f99d4005e505a3c3021ff9234ce"


def check(condition, why):
    if not condition:
        raise ValueError(why)


def unique(pairs):
    result = {}
    for name, value in pairs:
        check(name not in result, f"duplicate property {name}")
        result[name] = value
    return result


def validate(data):
    check(isinstance(data, dict) and data.keys() == KEYS, "record keys")
    check(data["scope"] == "BM-302 partial internal diagnostic. Windows x64 MSVC Release. No cross-VM timing.",
          "diagnostic scope")
    check(datetime.fromisoformat(data["utc"]).utcoffset().total_seconds() == 0, "UTC")
    check(data["platform"].startswith("Windows-"), "platform")
    check(data["sdk"] == "10.0.403" and data["runtime"] == "10.0.10", "toolchain")
    check(data["corelib_sha256"] == CORE and data["module_sha256"] == MODULE, "managed identity")
    check(re.fullmatch("[0-9a-f]{64}", data["native_sha256"]), "native digest format")
    check(data["inputs"].keys() == INPUTS, "input set")
    for name in INPUTS:
        digest = hashlib.sha256((ROOT / name).read_bytes()).hexdigest()
        check(digest == data["inputs"][name], f"source changed: {name}")
    check(data["reference_and_actual"] == EXPECTED, "reference rows")
    batches = data["batches"]
    check(isinstance(batches, list) and len(batches) == 3, "three processes")
    for batch in batches:
        check(batch.keys() == CASES.keys(), "case set")
        for name, (value, cold, first_bytes, steady, payload) in CASES.items():
            row = batch[name]
            check(row.keys() == set(FIELDS), f"{name} fields")
            check(all(type(n) is int for n in row.values()), f"{name} integer counters")
            check(all(row[key] > 0 for key in ("bind_ns", "first_ns", "time_ns")), f"{name} elapsed")
            check(row["calls"] == 4096 and row["sum"] == value * 4096, f"{name} workload")
            check(row["first_objects"] == cold and row["first_payload_bytes"] == first_bytes,
                  f"{name} cold allocation")
            check(row["objects_per_call"] == steady and row["payload_bytes"] == payload * 4096,
                  f"{name} steady allocation")


def verify_rejections(good):
    for key, bad in (("sum", 0), ("calls", 4095), ("time_ns", 0), ("first_objects", 0),
                     ("payload_bytes", 1), ("objects_per_call", False)):
        modified = copy.deepcopy(good)
        modified["batches"][2]["Scan"][key] = bad
        try:
            validate(modified)
        except ValueError:
            continue
        raise ValueError(f"accepted corrupted {key}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path, nargs="?", default=HERE / "diagnostic-20261218.json")
    args = parser.parse_args()
    data = json.loads(args.record.read_text(encoding="utf-8"), object_pairs_hook=unique)
    validate(data)
    verify_rejections(data)
    print("BM-302 offline record OK, six corruption checks passed")
    for name in CASES:
        rows = [batch[name] for batch in data["batches"]]
        print(name, "median bind ns", median(r["bind_ns"] for r in rows),
              "first ns", median(r["first_ns"] for r in rows),
              "steady ns/op", round(median(r["time_ns"] / r["calls"] for r in rows), 2),
              "payload B/op", CASES[name][4])


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, ValueError, TypeError, AttributeError) as error:
        raise SystemExit(f"record rejected: {error}") from error
