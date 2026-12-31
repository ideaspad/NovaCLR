"""Offline denominator and failure-classification controls against a reference directory."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from observe import check, compare, require


def rejects(fn, *args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError("Expected a rejected mutation")


def verify_controls(rows):
    check(rows)
    rejects(check, rows[:-1])
    rejects(check, rows + [rows[0]])
    rejects(check, [{**r, "expected": 999} if r["group"] == "original" else r for r in rows])
    rejects(check, [{**r, "argument": 2} if r["argument"] == 1 else r for r in rows])
    rejects(check, [{**r, "optimization": "Debug"} for r in rows])
    case = next(r for r in rows if r["group"] == "original")
    control = next(r for r in rows if r["expected"] == "missing")
    failure = "\t-\tresolve\t6\t-\t6\t0\t4294967295\t4294967295\t0\t0\t1\t1\tmissing\timage-00.dll"
    success = f"\t-\tinvoke\t0\t{case['expected']}\t0\t0\t0\t0\t0\t0\t0\t0\t\t"
    require(compare(control, control["entry"] + failure)["verdict"] == "control", control)
    require(compare(case, case["entry"] + failure)["verdict"] == "rejected", case)
    require(compare(control, control["entry"] + success)["verdict"] == "wrong_control", control)
    require(compare(case, case["entry"] + success)["verdict"] == "match", case)
    wrong = dict(case, expected=case["expected"] + 1)
    require(compare(wrong, case["entry"] + success)["verdict"] == "mismatch", case)
    rejects(compare, case, "Wrong::Entry" + success)
    rejects(compare, case, case["entry"] + failure.replace("\t6\t-", "\t6\t0"))
    print("TEST-050 denominator and ABI comparison controls passed")


if __name__ == "__main__":
    verify_controls(json.loads((Path(sys.argv[1]) / "reference.json").read_text(encoding="utf-8"))["rows"])
