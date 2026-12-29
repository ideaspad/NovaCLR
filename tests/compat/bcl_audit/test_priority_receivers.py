"""Check small receiver evidence and reject cross-group or overload substitutions.

Run from the repository root. The full host replay is in priority_receivers.py.
"""
from collections import Counter
import csv
import hashlib
from pathlib import Path
import unittest


def read(path):
    with path.open(encoding="utf8", newline="") as stream:
        return list(csv.DictReader(stream))


def check(old, tasks, changes, profiles):
    expected = {}
    for row in old:
        delta = 2 if row["task"] in ("TASK-034", "TOTAL") else 0
        expected[row["task"]] = {**row, "NATIVE": str(int(row["NATIVE"]) - delta),
                                 "ORIGINAL": str(int(row["ORIGINAL"]) + delta)}
    if len(tasks) != len(expected) or {r["task"]: r for r in tasks} != expected:
        raise ValueError("unexpected changes in the three-image declaration ledger")
    operators = {"060003A2": ("Equals", "Boolean", "0000000B"),
                 "0600039F": ("CompareTo", "Int32", "0000000A")}
    for row in changes:
        name, result, code = operators.pop(row["tokens"], (None, None, None))
        signature = f"cc=20 arity=0 required=1 (valuetype [System.Runtime]System.Decimal)->{result}"
        if (not name or row["type"] != "System.Decimal" or row["signature"] != signature
                or row["name"] != name or row["task"] != "TASK-034" or row["module"] != "System.Private.CoreLib"
                or row["prior_handler"] != "Decimal/" + code or row["direct"] != "5"
                or row["before"] != "NATIVE" or row["after"] != "ORIGINAL" or row["handler_ids"]):
            raise ValueError("wrong receiver or overload")
    if operators:
        raise ValueError("missing receiver")
    seen = {(r["group"], r["operand"]): r for r in profiles}
    moved = {(group, operand): (row["previous"], row["current"], row["visits"])
             for (group, operand), row in seen.items() if row["previous"] != row["current"]}
    if len(seen) != len(profiles) or Counter(g for g, _ in seen) != {"main": 10, "list": 4} or moved != {
            ("main", "0A0015B8"): ("100C7/0000000B", "20000/060003A2", "5"),
            ("main", "0A0015BA"): ("100C7/0000000A", "20000/0600039F", "5"),
            ("list", "0A002BA6"): ("100B8/00000005", "20000/0600A443", "85")}:
        raise ValueError("unexpected change or mixed coverage profiles")
    for group, operand, kind, count in (("main", "0A002BA6", "100B8/00000005", "85"),
                                         ("list", "0A002BDB", "100B8/00000006", "5"),
                                         ("list", "0A0008E6", "20000/0600A445", "90"),
                                         ("main", "0A002D69", "20000/0600063E", "5")):
        record = seen.get((group, operand), {})
        if (record.get("current"), record.get("visits")) != (kind, count):
            raise ValueError("control changed")


class Evidence(unittest.TestCase):
    def test_compact(self):
        folder = Path("docs/evidence/bcl-receivers")
        old = read(folder.parent / "bcl-widths/by-task.csv")
        tasks, changes, profiles = (read(folder / f"{n}.csv") for n in ("by-task", "changes", "profiles"))
        for line in (folder / "outputs.sha256").read_text().splitlines():
            digest, name = line.split()
            if name != "declarations.csv":
                self.assertEqual(hashlib.sha256((folder / name).read_bytes()).hexdigest(), digest)
        check(old, tasks, changes, profiles)
        self.assertRaises(ValueError, check, old, tasks, changes[:-1], profiles)
        wrong = [dict(changes[0], tokens="060003A1"), changes[1]]
        self.assertRaises(ValueError, check, old, tasks, wrong, profiles)
        switched = [dict(row, group="main") if row["group"] == "list" else row for row in profiles]
        self.assertRaises(ValueError, check, old, tasks, changes, switched)
        broken = [dict(row, ORIGINAL="150") if row["task"] == "TOTAL" else row for row in tasks]
        self.assertRaises(ValueError, check, old, broken, changes, profiles)


if __name__ == "__main__":
    unittest.main()

