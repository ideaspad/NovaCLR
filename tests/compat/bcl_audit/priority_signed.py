"""Replay batch fourteen against batch thirteen, without launching either host.

Python 3.11 from the checkout root:
python -B tests/compat/bcl_audit/priority_signed.py --input PRIOR --index HEX/declarations.csv
    --before OLD --after NEW --out FRESH
Use --verify DIRECTORY for a compact replay (declarations.csv may be omitted).
Both captures need plain/audit logs, errors and the audit/managed TSV streams.
PRIOR holds Priority.dll, cases.tsv and trace.tsv. Failures exit nonzero.
"""
import argparse
from collections import Counter, defaultdict
import csv
from itertools import zip_longest
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
from priority_hex import IMAGE, RESULT
from priority_widths import (CORE_SHA, LinkedFrame, digest, ledger, parse_events,
                             prior_root, require, rows)


INDEX = "6e43545caeaf3231c755b5212836455581974b8574638fb616cab3337d6ca870"
AUDIT = "fa054ed88fd916eb85d7c8820804294e50cde2feba6fe2b7303d17e12a8b724d"
MANAGED = "9a6adff6671f2f41f1eac9a9eea478ce45aa8001acb097a0167f076b5b9ee475"
INPUTS = {
    "Priority.dll": IMAGE,
    "cases.tsv": "62dcd7023bce5af677fa2656d897c8df0d4ac5e100d90758207b2d043eafe69d",
    "trace.tsv": "38f07b40a7d471e860d337e82adb15e1a68db1e722997a3e7563f609a716e6c5",
}
HEX_TASKS = Path("docs/evidence/bcl-hex/by-task.csv")
# Deterministic expectation from the pinned prior ledger and the sole allowed
# declaration change. Replay still needs matching, independent host captures.
OUTPUTS = {
    "by-task.csv": "0a2345c6ada4e6e58cb89b14f95f2c014bf4db8a530e87a42c7a7e05c090a3b9",
    "changes.csv": "4c8a8534b2f4e65e928d691b4d094f54a308d72b91f19da2ef180dd0d16d9c03",
    "declarations.csv": "9dd70cf2b18d99989ce868f130f8da3bcaa59ab8080eb722d63407e3a1684e77",
}
TOKEN = "0600063B"
TARGET = "System.Math::BigMul"
HANDLER = "MathScalar/00000508"
SITES = {
    "0A00162C": ("Decimal20Cases::WidenedProduct", "060006F3", "IL_0004"),
}
# Int32.BigMul shares the native handler with Math.BigMul, but has its own
# declaration (06001658). Keep this site in the unchanged stream.
INT32 = b"Numeric23Cases::Products\tIL_0003\t28\t0A0037D6\tNumeric23Cases::Products\t06001363\n"
EXPECTED = {raw: 5 for raw in SITES}
DECLARATION = dict(
    task="TASK-034", scope="public",
    assembly_identity="System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a",
    type="System.Math", kind="method", name="BigMul",
    signature="cc=00 arity=0 required=2 (Int32,Int32)->Int64", indexed="1",
    module="System.Private.CoreLib", tokens=TOKEN, static="IL", before="NATIVE",
    after="NATIVE", handler_ids=HANDLER)


def dispatch(raw, opcode, operand, owner=None):
    entry, caller, site = SITES[raw]
    return f"{owner or entry}\t{site}\t{opcode}\t{operand}\t{entry}\t{caller}\n".encode()


def compare(left, right, prior, current):
    calls = {dispatch(raw, "28", raw): raw for raw in SITES}
    counts = Counter()
    aliases = 0
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            entry, caller, site = SITES[pending]
            require(old == dispatch(pending, "100E5", "00000508"), f"wrong prior handler at {line}")
            require(new == dispatch(pending, "20000", TOKEN, TARGET), f"wrong signed dispatch at {line}")
            expected = (entry, IMAGE, caller, site, pending, CORE_SHA, TOKEN, TARGET)
            require(next(current, None) == LinkedFrame(expected, "return", ()),
                    f"wrong managed BigMul leaf at {line}")
            counts[pending] += 1
            pending = None
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        if old == INT32:
            aliases += 1
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            require(list(prior_root(prior, IMAGE)) == list(prior_root(current, IMAGE)),
                    f"prior subtree changed at {line}")
    require(not pending and counts == EXPECTED, "missing or duplicated signed call")
    require(aliases == 5, "missing or duplicated Int32 control")
    require(next(prior, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def replay(inputs, before, after):
    for name, sha in INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong {program} results in {folder}")
    require(digest(before / "audit.tsv") == AUDIT and digest(before / "managed.tsv") == MANAGED,
            "wrong batch-thirteen baseline")
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old, \
            (after / "managed.tsv").open(encoding="utf8", newline="") as new:
        return compare(left, right, parse_events(csv.reader(old, delimiter="\t")),
                       parse_events(csv.reader(new, delimiter="\t")))


def change(counts):
    require(counts == EXPECTED, "wrong signed call counts")
    return dict(DECLARATION, after="ORIGINAL", handler_ids="", prior_handler=HANDLER,
                direct=str(sum(counts.values())),
                sites=" ".join(f"{caller}/{site}/{raw}/{counts[raw]}"
                               for raw, (_, caller, site) in SITES.items()))


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-thirteen declarations")
    table = list(rows(index))
    tasks = defaultdict(Counter)
    changes = []
    for row in table:
        row["before"] = row["after"]
        if row["module"] == DECLARATION["module"] and row["tokens"] == TOKEN:
            require(row == DECLARATION, "wrong BigMul overload or native handler")
            changes.append(change(counts))
            row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(len(changes) == 1, "missing or duplicate BigMul declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(changes[0]), changes)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": c.total(), **{k: c[k] for k in fields}}
                  for task, c in sorted(tasks.items())))
    with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)


def verify(folder):
    require(digest(HEX_TASKS) == "26c2bb8de9dd0d012f5e4bfd631aa68e689396b15f2d97e04aeac12a3e51fa15",
            "wrong previous task totals")
    expected = list(rows(HEX_TASKS))
    for row in expected:
        if row["task"] in ("TASK-034", "TOTAL"):
            row.update(NATIVE=str(int(row["NATIVE"]) - 1), ORIGINAL=str(int(row["ORIGINAL"]) + 1))
    require(list(rows(folder / "by-task.csv")) == expected, "wrong batch-fourteen totals")
    require(list(rows(folder / "changes.csv")) == [change(EXPECTED)], "wrong BigMul change")
    manifest = (folder / "outputs.sha256").read_text(encoding="utf8").splitlines()
    require(manifest == [f"{sha}  {name}" for name, sha in OUTPUTS.items()], "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in (*keys, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    values = [getattr(args, k) for k in keys]
    if args.verify:
        if any(values):
            parser.error("--verify is a separate mode")
        verify(args.verify)
        print("PASS batch fourteen compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch fourteen Priority, 5 Math.BigMul leaves, 5 Int32 controls, prior calls preserved")


if __name__ == "__main__":
    main()
