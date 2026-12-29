"""Check small hexadecimal predicates evidence and reject cross-group or overload substitutions.

Run from the repository root. The full host replay is in priority_receivers.py.
"""
import csv
import hashlib
from pathlib import Path
import unittest


def read(path):
    with path.open(encoding="utf8", newline="") as stream:
        return list(csv.DictReader(stream))


def check(old, tasks, changes):
    expected = {}
    for row in old:
        delta = 3 if row["task"] in ("TASK-032", "TOTAL") else 0
        expected[row["task"]] = {**row, "NATIVE": str(int(row["NATIVE"]) - delta),
                                 "ORIGINAL": str(int(row["ORIGINAL"]) + delta)}
    if len(tasks) != len(expected) or {r["task"]: r for r in tasks} != expected:
        raise ValueError("wrong declaration totals")
    definitions = {
        "06000E31": ("IsAsciiHexDigit", "IL_002F", "03", "06002B4B", "IsHexChar"),
        "06000E33": ("IsAsciiHexDigitLower", "IL_003C", "04", "06002B4D", "IsHexLowerChar"),
        "06000E32": ("IsAsciiHexDigitUpper", "IL_0049", "05", "06002B4C", "IsHexUpperChar"),
    }
    for row in changes:
        info = definitions.pop(row["tokens"], None)
        if (not info or row["scope"] != "public" or row["static"] != "IL"
                or row["task"] != "TASK-032" or row["module"] != "System.Private.CoreLib"
                or row["type"] != "System.Char" or row["name"] != info[0] or row["site"] != info[1]
                or row["before"] != "NATIVE" or row["after"] != "ORIGINAL" or row["handler_ids"]
                or row["prior_handler"] != "Char/000000" + info[2] or row["helper_token"] != info[3]
                or row["helper"] != "System.HexConverter::" + info[4]
                or row["direct"] != "50" or row["helper_entries"] != "50"):
            raise ValueError("wrong wrapper or helper")
    if definitions:
        raise ValueError("missing wrapper")


class Evidence(unittest.TestCase):
    def test_compact(self):
        folder = Path("docs/evidence/bcl-hex")
        old = read(folder.parent / "bcl-indexing/by-task.csv")
        tasks, changes = (read(folder / f"{n}.csv") for n in ("by-task", "changes"))
        for line in (folder / "outputs.sha256").read_text().splitlines():
            digest, name = line.split()
            if name != "declarations.csv":
                self.assertEqual(hashlib.sha256((folder / name).read_bytes()).hexdigest(), digest)
        check(old, tasks, changes)
        self.assertRaises(ValueError, check, old, tasks, changes[:-1])
        for field, value in (("helper_token", "06000001"), ("direct", "49"), ("helper_entries", "0")):
            changed = [dict(changes[0], **{field: value}), *changes[1:]]
            self.assertRaises(ValueError, check, old, tasks, changed)
        broken = [dict(row, ORIGINAL="160") if row["task"] == "TOTAL" else row for row in tasks]
        self.assertRaises(ValueError, check, old, broken, changes)


if __name__ == "__main__":
    unittest.main()

