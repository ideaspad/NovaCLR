"""Offline ninth-batch checks. These do not run a VM or replace a raw-capture replay."""
from collections import Counter
import csv
import hashlib
from pathlib import Path
import unittest


def read(path):
    with path.open(encoding="utf-8", newline="") as source:
        return list(csv.DictReader(source))


def check(folder, changes, tasks):
    old = {r["task"]: r for r in read(Path("docs/evidence/bcl-signed/by-task.csv"))}
    total = old.pop("TOTAL")
    if len(tasks) != len(old) or {r["task"] for r in tasks} != old.keys():
        raise ValueError("incomplete task set")
    counts = Counter()
    moved = Counter()
    tokens = set()
    for row in changes:
        token = row["tokens"]
        if token in tokens or row["module"] != "System.Private.CoreLib" or row["static"] != "IL":
            raise ValueError("ambiguous migrated definition")
        tokens.add(token)
        if row["before"] not in ("NATIVE", "NATIVE+ORIGINAL") or int(row["direct"]) <= 0:
            raise ValueError("missing baseline or direct call")
        task = row["task"]
        if token == "06001CD9":
            if (task, row["after"], row["direct"], row["retained"]) != (
                    "TASK-031", "NATIVE+ORIGINAL", "495", "3913") or not row["handler_ids"]:
                raise ValueError("lost other closed receivers")
        elif task != "TASK-034" or row["after"] != "ORIGINAL" or row["handler_ids"] or int(row["retained"]):
            raise ValueError("wrong scalar transition")
        for field in ("NATIVE", "ORIGINAL"):
            moved[task, field] += int(field in row["after"]) - int(field in row["before"])
        moved[task, "overlap"] += int("+" in row["after"]) - int("+" in row["before"])
    if len(tokens) != 20 or sum(int(row["direct"]) for row in changes) != 3417:
        raise ValueError("incomplete migration")
    for row in tasks:
        task = row["task"]
        for field in ("declared", "NATIVE", "ORIGINAL", "UNKNOWN", "overlap"):
            if int(row[field]) != int(old[task][field]) + moved[task, field]:
                raise ValueError("task drift")
        if int(row["NATIVE"]) != int(row["review_managed_body"]) + int(row["review_boundary"]):
            raise ValueError("unclassified handler")
        counts.update({k: int(v) for k, v in row.items() if k != "task"})
    prior, removed = read(folder / "totals.csv")
    if any(int(prior[k]) != int(total[k]) for k in counts if k in total):
        raise ValueError("baseline drift")
    if any(int(removed[k]) != v for k, v in counts.items()):
        raise ValueError("wrong totals")


class PriorityLedgerTests(unittest.TestCase):
    folder = Path(__file__).resolve().parents[3] / "docs/evidence/bcl-transitions"

    def test_small_tables(self):
        changes = read(self.folder / "changes.csv")
        tasks = read(self.folder / "by-task.csv")
        check(self.folder, changes, tasks)
        for name in ("changes.csv", "by-task.csv", "totals.csv"):
            sha = hashlib.sha256((self.folder / name).read_bytes()).hexdigest()
            self.assertIn(f"{sha}  {name}", (self.folder / "outputs.sha256").read_text().splitlines())
        for bad in (changes[1:], changes[:-1] + [changes[0]],
                    [dict(row, retained="0") for row in changes]):
            with self.assertRaises(ValueError):
                check(self.folder, bad, tasks)
        with self.assertRaises(ValueError):
            check(self.folder, changes, tasks[:-1])


if __name__ == "__main__":
    unittest.main()
