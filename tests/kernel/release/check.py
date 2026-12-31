"""Read-only R8 evidence reconciliation. See README.txt for the input contract."""
import argparse
import csv
import hashlib
from pathlib import Path
import re
import sys


INPUTS = Path(__file__).with_name("inputs.csv")
TARGETS = ("win-x64", "wasm32")
KEY = ("target", "group", "case_id", "backend")
IDENTITY = ("package", "patch", "reference", "implementation", "application")
PLAN = KEY + IDENTITY + ("expected",)
REPORT = KEY + IDENTITY + (
    "plan", "runner", "actual_backend", "status", "gaps", "observed", "trace",
)
RECEIPT = ("plan", "target", "package", "runner", "backend", "raw")


def rows(path, fields):
    with path.open(encoding="utf-8", newline="") as source:
        records = csv.DictReader(source, strict=True)
        if records.fieldnames != list(fields):
            raise ValueError(f"{path.name}: expected header {','.join(fields)}")
        for record in records:
            if None in record or not all(value and value == value.strip() for value in record.values()):
                raise ValueError(f"{path.name}:{records.line_num}: missing, extra or blank field")
            yield record


def required(targets):
    groups = {}
    for row in rows(INPUTS, ("group", "scope", "backend", "required_review")):
        scope = targets if row["scope"] == "all" else [row["scope"]]
        for target in scope:
            for backend in row["backend"].split("|"):
                key = target, row["group"], backend
                if key in groups or target not in targets:
                    raise ValueError(f"invalid inputs.csv row: {key}")
                groups[key] = row["required_review"]
    if not groups:
        raise ValueError("empty inputs.csv")
    return groups


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def check_blob(directory, value, verified):
    if not re.fullmatch("[0-9a-f]{64}", value):
        raise ValueError("invalid SHA-256")
    if value not in verified:
        path = directory / value
        if not path.is_file() or path.is_symlink() or not path.stat().st_size or digest(path) != value:
            raise ValueError(f"missing, empty or mismatched blob: {value}")
        verified.add(value)


def check_trace(root, row, verified, inputs, owners, receipts):
    trace = row["trace"]
    directory = root / "blobs"
    check_blob(directory, trace, verified)
    if trace not in receipts:
        records = rows(directory / trace, RECEIPT)
        first = next(records, None)
        if first is None or next(records, None) is not None:
            raise ValueError(f"expected one capture receipt: {trace}")
        receipts[trace] = first
    receipt = receipts[trace]
    if any(receipt[field] != row[field] for field in RECEIPT[:-1]):
        raise ValueError(f"stale or mismatched capture receipt: {trace}")
    raw = receipt["raw"]
    check_blob(directory, raw, verified)
    owner = row["target"], row["backend"]
    if raw in inputs or owners.setdefault(raw, owner) != owner:
        raise ValueError(f"input or cross-target/backend capture reused: {raw}")


def reconcile(root, pin):
    plan = root / "plan.csv"
    if digest(plan) != pin:
        raise ValueError("plan.csv differs from the independent lock")
    verified = set()
    expected = {}
    targets = {}
    common = set()
    coverage = set()
    for row in rows(plan, PLAN):
        key = tuple(row[name] for name in KEY)
        if key in expected:
            raise ValueError(f"duplicate plan key: {key}")
        if not re.fullmatch(r"10\.0\.[0-9]+", row["patch"]):
            raise ValueError(f"not a .NET 10 patch: {key}")
        for name in ("package", "reference", "implementation", "application"):
            check_blob(root / "blobs", row[name], verified)
        if len({row[name] for name in IDENTITY if name != "patch"}) != 4:
            raise ValueError(f"input role collision: {key}")
        common.add((row["patch"], row["reference"], row["application"]))
        target = row["target"]
        pair = row["package"], row["implementation"]
        if targets.setdefault(target, pair) != pair:
            raise ValueError(f"candidate drift for {target}")
        expected[key] = tuple(row[name] for name in IDENTITY), row["expected"]
        coverage.add((target, row["group"], row["backend"]))

    if len(common) != 1 or not set(TARGETS).issubset(targets):
        raise ValueError("need both targets and one shared patch, reference and application")
    if any(targets["win-x64"][i] == targets["wasm32"][i] for i in (0, 1)):
        raise ValueError("Windows and Wasm cannot share target packages or implementation packs")
    groups = required(targets)
    missing = groups.keys() - coverage
    extra = coverage - groups.keys()
    if missing or extra:
        raise ValueError(f"invalid plan coverage: missing={sorted(missing)}, extra={sorted(extra)}")

    rejected = []
    inputs = verified.copy()
    trace_owners = {}
    receipts = {}
    for row in rows(root / "reports.csv", REPORT):
        key = tuple(row[name] for name in KEY)
        if key not in expected:
            raise ValueError(f"duplicate or unplanned result: {key}")
        identity, oracle = expected.pop(key)
        if row["plan"] != pin or identity != tuple(row[name] for name in IDENTITY):
            raise ValueError(f"foreign candidate or stale report: {key}")
        runner = "review" if row["backend"] == "review" else "NovaCLR"
        if (row["runner"] != runner or row["actual_backend"] != row["backend"]
                or row["status"] != "PASS" or row["gaps"] != "0" or row["observed"] != oracle):
            rejected.append(key)
            continue
        check_trace(root, row, verified, inputs, trace_owners, receipts)
    for key in sorted(expected):
        print("MISSING", *key)
    for key in sorted(rejected):
        print("BLOCKED", *key)
    if expected or rejected:
        print(f"Missing {len(expected)}, blocked {len(rejected)}. No release decision.")
        return 3
    print(f"Evidence inventory reconciled ({len(groups)} groups). Manual review still required.")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bundle", type=Path, help="directory with plan.csv, reports.csv and blobs/")
    parser.add_argument("--plan-sha256", help="independently recorded lowercase SHA-256 of plan.csv")
    args = parser.parse_args()
    if args.bundle is None and args.plan_sha256 is None:
        groups = required(TARGETS)
        for key, detail in groups.items():
            print("NOT_RUN", *key, detail)
        print(f"No candidate supplied. {len(groups)} minimum evidence groups unverified.")
        return 3
    if not args.bundle or not args.plan_sha256:
        parser.error("provide both --bundle and --plan-sha256")
    return reconcile(args.bundle, args.plan_sha256)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, csv.Error, ValueError) as error:
        print(f"INVALID: {error}", file=sys.stderr)
        sys.exit(1)
