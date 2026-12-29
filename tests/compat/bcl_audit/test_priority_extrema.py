"""Offline checker controls only. Synthetic fragments are not capture evidence."""
from pathlib import Path
import tempfile
import unittest

import priority_extrema as audit
from priority_product import SIGNED_TASKS, PRODUCTS


def fragment():
    left, right, events = [], [], []
    for scalar, method, bounds, tag, direct, controls in (
            ("Double", "1369", "1082", "0D",
             [("00B0", "3807", "5D", "128B", "MaxNative"), ("0092", "3806", "5C", "128E", "MinNative")],
             [("0074", "3805", "5E"), ("0127", "2DB4", "44"), ("0107", "2DB3", "45")]),
            ("Single", "1366", "1085", "0C",
             [("0080", "37F0", "5D", "1E13", "MaxNative"), ("006A", "37EF", "5C", "1E16", "MinNative")],
             [("0054", "37EE", "5E"), ("00E7", "2DF4", "44"), ("00CF", "2DF3", "45")])):
        for il, raw, handler, *migrated in [*direct, *controls]:
            numeric = handler not in {"44", "45"}
            entry = f"Numeric23Cases::{scalar}Interpolation" if numeric else f"Math21Cases::{scalar}Bounds"
            caller = "0600" + (method if numeric else bounds)
            call = f"{entry}\tIL_{il}\t28\t0A00{raw}\t{entry}\t{caller}\n".encode()
            prior = f"{entry}\tIL_{il}\t100E5\t0000{handler}{tag}\t{entry}\t{caller}\n".encode()
            replacement = prior
            if migrated:
                token, name = migrated
                owner = f"System.{scalar}::{name}"
                replacement = f"{owner}\tIL_{il}\t20000\t0600{token}\t{entry}\t{caller}\n".encode()
                fields = (entry, audit.signed.IMAGE, caller, "IL_" + il, "0A00" + raw,
                          audit.CORE_SHA, "0600" + token, owner)
                events.extend([("\t".join((*fields, kind)) + "\n").encode()
                               for kind in ("enter", "return")] * 5)
            left.extend([call, prior] * 5)
            right.extend([call, replacement] * 5)
    return left, right, events


class ExtremaTests(unittest.TestCase):
    def test_four_leaves_and_six_controls(self):
        old, new, frames = fragment()
        hits = audit.compare(old, new, (), frames)
        self.assertEqual(hits.total(), 50)
        self.assertEqual([row["tokens"] for row in audit.changes(hits)],
                         ["0600128B", "0600128E", "06001E13", "06001E16"])
        for before, after in ((old, old), (old, new[:-1]), (old[:-2], new[:-2]),
                              (old + old[-2:], new + new[-2:]), (old[:-1], new[:-1])):
            self.assertRaises(ValueError, audit.compare, before, after, (), frames)

    def test_control_and_cross_width_changes(self):
        old, new, frames = fragment()
        for at in (21, 31, 41, 71, 81, 91):
            bad = new.copy()
            bad[at] = bad[at].replace(b"100E5", b"20000")
            self.assertRaises(ValueError, audit.compare, old, bad, (), frames)
        for at, source, other in ((1, b"5D0D", b"5D0C"), (0, b"00B0", b"0092"),
                                  (0, b"3807", b"3806"), (0, b"1369", b"1366"),
                                  (21, b"5E0D", b"5E0C")):
            before, after = old.copy(), new.copy()
            before[at] = before[at].replace(source, other)
            after[at] = after[at].replace(source, other)
            self.assertRaises(ValueError, audit.compare, before, after, (), frames)
        broken = new.copy()
        broken[1] = broken[1].replace(b"128B", b"1E13")
        self.assertRaises(ValueError, audit.compare, old, broken, (), frames)

    def test_leaf_order_identity_and_outcome(self):
        old, new, frames = fragment()
        for broken in (frames[1:], frames + [frames[0]], frames[10:] + frames[:10],
                       [frames[0], *frames[:2], *frames[1:]]):
            self.assertRaises(ValueError, audit.compare, old, new, (), broken)
        for field in range(9):
            parts = frames[1].split(b"\t")
            parts[field] = b"unwind\n" if field == 8 else b"wrong"
            self.assertRaises(ValueError, audit.compare, old, new, (),
                              [frames[0], b"\t".join(parts), *frames[2:]])

    def test_existing_managed_order_and_raw_rows(self):
        old, new, frames = fragment()
        product = PRODUCTS[0]
        dispatch = product.dispatch("20000", product.token, product.owner + "::BigMul")
        previous = [("\t".join((*event.row, event.event)) + "\n").encode()
                    for event in product.frame().events()]
        old.insert(10, dispatch)
        new.insert(10, dispatch)
        actual = frames[:10] + previous + frames[10:]
        audit.compare(old, new, previous, actual)
        for damaged in (previous + frames, frames + previous, frames,
                        frames[:10] + [row.replace(b"\n", b"\r\n") for row in previous] + frames[10:]):
            self.assertRaises(ValueError, audit.compare, old, new, previous, damaged)
        self.assertRaises(ValueError, audit.compare, old, new, previous[:-1], actual)

    def test_projection_and_controls(self):
        def table():
            return [site.declaration() for site in audit.SITES]

        records = table()
        other = dict(records[0], module="Foreign")
        records.append(other)
        delta, totals = audit.classify(records, audit.EXPECTED)
        self.assertEqual((len(delta), totals["TOTAL"]["NATIVE"], totals["TOTAL"]["ORIGINAL"]), (4, 7, 4))
        self.assertEqual(other["after"], "NATIVE")
        for field in ("type", "signature", "handler_ids", "after", "tokens"):
            for item in (0, 4, 9):
                bad = table()
                bad[item][field] = "wrong"
                self.assertRaises(ValueError, audit.classify, bad, audit.EXPECTED)
        self.assertRaises(ValueError, audit.classify, table()[:-1], audit.EXPECTED)
        self.assertRaises(ValueError, audit.classify, table() + table()[:1], audit.EXPECTED)

    def test_compact_archive(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            tasks = list(audit.rows(SIGNED_TASKS))
            for row in tasks:
                if row["task"] == "TASK-032":
                    row.update(NATIVE=str(int(row["NATIVE"]) - 2), ORIGINAL=str(int(row["ORIGINAL"]) + 2))
                elif row["task"] in ("TASK-034", "TOTAL"):
                    counts = (4049, 153, 5, 9305) if row["task"] == "TASK-034" else (19888, 187, 6, 34521)
                    row.update(zip(("NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"), map(str, counts)))
            audit.ledger.write(folder / "by-task.csv", list(tasks[0]), tasks)
            delta = audit.changes(audit.EXPECTED)
            audit.ledger.write(folder / "changes.csv", list(delta[0]), delta)
            manifest = "".join(f"{sha}  {key}\n" for key, sha in audit.OUTPUTS.items())
            (folder / "outputs.sha256").write_text(manifest, encoding="utf8")
            audit.verify(folder)
            for name in ("changes.csv", "by-task.csv", "outputs.sha256"):
                path = folder / name
                value = path.read_bytes()
                path.write_bytes(value + b"\nextra\n")
                self.assertRaises(ValueError, audit.verify, folder)
                path.write_bytes(value)
            (folder / "declarations.csv").write_bytes(b"truncated")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
