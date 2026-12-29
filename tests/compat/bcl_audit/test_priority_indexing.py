"""Check small indexing evidence and reject cross-group or overload substitutions.

Run from the repository root. The full host replay is in priority_receivers.py.
"""
import csv
import hashlib
from pathlib import Path
import unittest


def read(path):
    with path.open(encoding="utf8", newline="") as stream:
        return list(csv.DictReader(stream))


DIRECT = {"060009E1", "06001D30", "06000DB2", "060015FC", "06002783",
          "0600168E", "06002814", "06001720", "060028A5"}
NESTED = {"06002CEC": ("Int32", 15), "06002CED": ("UInt32", 15),
          "06002CEE": ("Int64", 5), "06002CEF": ("UInt64", 5)}


def check(old, tasks, changes):
    expected = {row["task"]: {k: int(v) for k, v in row.items() if k != "task"} for row in old}
    seen = set()
    for row in changes:
        token = row["tokens"]
        if (row["module"] != "System.Private.CoreLib" or token in seen or row["static"] != "IL"
                or row["scope"] != "public" or int(row["unwinds"])):
            raise ValueError("wrong definition")
        seen.add(token)
        expected[row["task"]][row["before"]] -= 1
        expected[row["task"]][row["after"]] += 1
        expected["TOTAL"][row["before"]] -= 1
        expected["TOTAL"][row["after"]] += 1
        values = tuple(int(row[k]) for k in ("direct", "nested", "retained"))
        if token in NESTED:
            kind, count = NESTED[token]
            retained = token != "06002CED"
            prior, current = ("NATIVE", "NATIVE+ORIGINAL") if retained else ("UNKNOWN", "ORIGINAL")
            if (row["type"] != "System.Numerics.BitOperations" or row["name"] != "IsPow2"
                    or row["signature"] != f"cc=00 arity=0 required=1 ({kind})->Boolean"
                    or (row["before"], row["after"]) != (prior, current)
                    or row["handler_ids"] != row["prior_handler"] or bool(row["handler_ids"]) != retained
                    or values != (0, count, 5 if retained else 0)):
                raise ValueError("wrong nested receipt")
        elif (row["before"] != "NATIVE" or row["after"] != "ORIGINAL" or row["handler_ids"]
              or not row["prior_handler"] or values != (258115 if token == "060009E1" else 5, 0, 0)):
            raise ValueError("wrong direct receipt")
    if seen != set(NESTED) | DIRECT:
        raise ValueError("incomplete changes")
    actual = {row["task"]: {k: int(v) for k, v in row.items() if k != "task"} for row in tasks}
    if actual != expected or len(actual) != len(tasks):
        raise ValueError("task drift")


class Evidence(unittest.TestCase):
    def test_compact(self):
        folder = Path("docs/evidence/bcl-indexing")
        old = read(folder.parent / "bcl-receivers/by-task.csv")
        tasks, changes = (read(folder / f"{n}.csv") for n in ("by-task", "changes"))
        for line in (folder / "outputs.sha256").read_text().splitlines():
            digest, name = line.split()
            if name != "declarations.csv":
                self.assertEqual(hashlib.sha256((folder / name).read_bytes()).hexdigest(), digest)
        check(old, tasks, changes)
        self.assertRaises(ValueError, check, old, tasks, changes[:-1])
        bad = [dict(row, retained="0") if row["tokens"] == "06002CEC" else row for row in changes]
        self.assertRaises(ValueError, check, old, tasks, bad)
        bad = [dict(row, before="NATIVE") if row["tokens"] == "06002CED" else row for row in changes]
        self.assertRaises(ValueError, check, old, tasks, bad)
        bad = [dict(row, direct="0") if row["tokens"] == "060009E1" else row for row in changes]
        self.assertRaises(ValueError, check, old, tasks, bad)
        broken = [dict(row, ORIGINAL="160") if row["task"] == "TOTAL" else row for row in tasks]
        self.assertRaises(ValueError, check, old, broken, changes)


if __name__ == "__main__":
    unittest.main()

