"""Batch-sixteen controls. Synthetic fragments only test the checker."""
from dataclasses import replace
from hashlib import sha256
from pathlib import Path
import tempfile
import unittest

import priority_char_compare as audit


def fragment():
    left, right, frames = [], [], []
    # Independent of the checker's site and overload dictionaries.
    for suffix, caller, site, raw, tag, token, method in (
            ("Character", "06000359", "IL_001B", "0A000983", "23", "06000E1F", "CompareTo"),
            ("Character", "06000359", "IL_0023", "0A000984", "24", None, None),
            ("Character", "06000359", "IL_002D", "0A000985", "25", "06000E1D", "Equals"),
            ("Character", "06000359", "IL_0039", "0A000986", "26", None, None),
            ("WrongBox", "0600035A", "IL_000B", "0A000984", "24", None, None),
            ("WrongBox", "0600035A", "IL_001C", "0A000986", "26", None, None)):
        entry = "CharSpanCases::" + suffix
        call = f"{entry}\t{site}\t28\t{raw}\t{entry}\t{caller}\n".encode()
        old = f"{entry}\t{site}\t10095\t000000{tag}\t{entry}\t{caller}\n".encode()
        left.extend([call, old] * 5)
        if token:
            name = "System.Char::" + method
            new = f"{name}\t{site}\t20000\t{token}\t{entry}\t{caller}\n".encode()
            row = (entry, audit.signed.IMAGE, caller, site, raw, audit.CORE_SHA, token, name)
            frames.extend([audit.LinkedFrame(row, "return", ())] * 5)
        else:
            new = old
        right.extend([call, new] * 5)
    return left, right, frames


class CharCompareTests(unittest.TestCase):
    def test_sites(self):
        left, right, frames = fragment()
        hits = audit.compare(left, right, iter(()), iter(frames))
        self.assertEqual(hits.total(), 30)
        delta = audit.changes(hits)
        self.assertEqual([(r["tokens"], r["prior_handler"], r["direct"], r["sites"]) for r in delta],
                         [("06000E1F", "CharInstance/00000023", "5", "06000359/IL_001B/0A000983/5"),
                          ("06000E1D", "CharInstance/00000025", "5", "06000359/IL_002D/0A000985/5")])
        self.assertRaises(ValueError, audit.compare, left, left, iter(()), iter(()))
        self.assertRaises(ValueError, audit.compare, left[:-2], right[:-2], iter(()), iter(frames))
        self.assertRaises(ValueError, audit.compare, left, right[:-1], iter(()), iter(frames))
        self.assertRaises(ValueError, audit.compare, left + left[-2:], right + right[-2:], iter(()), iter(frames))

    def test_boxed_and_swapped(self):
        left, right, frames = fragment()
        for index in (11, 31, 41, 51):
            bad = right.copy()
            bad[index] = bad[index].replace(b"10095", b"20000")
            self.assertRaises(ValueError, audit.compare, left, bad, iter(()), iter(frames))
        for index, before, after in ((0, b"0983", b"0984"), (0, b"0359", b"035A"),
                                     (1, b"0023", b"0024"), (11, b"0024", b"0023")):
            old, new = left.copy(), right.copy()
            old[index] = old[index].replace(before, after)
            new[index] = new[index].replace(before, after)
            self.assertRaises(ValueError, audit.compare, old, new, iter(()), iter(frames))

    def test_managed_identity(self):
        left, right, frames = fragment()
        leaf = frames[0]
        for bad in (leaf.row, replace(leaf, children=(leaf,)), replace(leaf, outcome="unwind"),
                    replace(leaf, row=leaf.row[:6] + ("06000E1E", leaf.row[7])),
                    replace(leaf, row=leaf.row[:4] + ("0A000984",) + leaf.row[5:])):
            self.assertRaises(ValueError, audit.compare, left, right, iter(()), iter([bad, *frames[1:]]))
        for bad in (frames[:-1], frames + [leaf]):
            self.assertRaises(ValueError, audit.compare, left, right, iter(()), iter(bad))

    def test_previous_tree(self):
        left, right, frames = fragment()
        product = audit.product.PRODUCTS[0]
        previous = product.frame()
        dispatch = product.dispatch("20000", product.token, product.owner + "::BigMul")
        left.append(dispatch)
        right.append(dispatch)
        audit.compare(left, right, iter([previous]), iter([*frames, previous]))
        damaged = replace(previous, children=())
        self.assertRaises(ValueError, audit.compare, left, right, iter([previous]), iter([*frames, damaged]))

    def test_raw_events(self):
        retained = b"previous\tsuspend\n"
        digest = sha256(retained).hexdigest()
        leaf = fragment()[2][0]
        pairs = [("\t".join((*event.row, event.event)) + "\n").encode() for event in leaf.events()]
        self.assertEqual(len(list(audit.managed_lines([*pairs, retained], digest))), 3)
        for bad in (pairs, pairs + [retained + b"\n"], [pairs[0].replace(b"0983", b"0984"), retained]):
            self.assertRaises(ValueError, list, audit.managed_lines(bad, digest))

    def test_tables(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            tasks = list(audit.rows(audit.product.SIGNED_TASKS))
            for row in tasks:
                if row["task"] in ("TOTAL", "TASK-032", "TASK-034"):
                    delta = 4 if row["task"] == "TOTAL" else 2
                    row.update(NATIVE=str(int(row["NATIVE"]) - delta),
                               ORIGINAL=str(int(row["ORIGINAL"]) + delta))
            audit.ledger.write(folder / "by-task.csv", list(tasks[0]), tasks)
            changes = audit.changes(audit.EXPECTED)
            audit.ledger.write(folder / "changes.csv", list(changes[0]), changes)
            manifest = "".join(f"{sha}  {name}\n" for name, sha in audit.OUTPUTS.items())
            (folder / "outputs.sha256").write_text(manifest, encoding="utf8")
            audit.verify(folder)
            for name, old, new in (("by-task.csv", b"19908", b"19909"),
                                   ("changes.csv", b"06000E1F", b"06000E1E"),
                                   ("changes.csv", b"0A000985", b"0A000986"),
                                   ("outputs.sha256", b"declarations", b"other")):
                path = folder / name
                data = path.read_bytes()
                path.write_bytes(data.replace(old, new))
                self.assertRaises(ValueError, audit.verify, folder)
                path.write_bytes(data)
            (folder / "declarations.csv").write_bytes(b"truncated")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
