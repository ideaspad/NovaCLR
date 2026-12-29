"""Batch fourteen checker controls. Run from the repository root with Python 3.11.

The synthetic fragments below exercise rejection paths. Use priority_signed.py
--verify DIRECTORY for real compact evidence, or its two-capture mode for replay.
"""
from dataclasses import replace
from pathlib import Path
import tempfile
import unittest

import priority_signed as signed


def fragment():
    left, right, frames = [], [], []
    for entry, caller, site, raw in (
            ("Decimal20Cases::WidenedProduct", "060006F3", "IL_0004", "0A00162C"),
            ("Numeric23Cases::Products", "06001363", "IL_0003", "0A0037D6")):
        call = f"{entry}\t{site}\t28\t{raw}\t{entry}\t{caller}\n".encode()
        native = f"{entry}\t{site}\t100E5\t00000508\t{entry}\t{caller}\n".encode()
        actual = f"System.Math::BigMul\t{site}\t20000\t0600063B\t{entry}\t{caller}\n".encode()
        row = (entry, signed.IMAGE, caller, site, raw, signed.CORE_SHA, "0600063B", "System.Math::BigMul")
        left.extend([call, native] * 5)
        if raw == "0A0037D6":
            right.extend([call, native] * 5)
            continue
        right.extend([call, actual] * 5)
        frames.extend([signed.LinkedFrame(row, "return", ())] * 5)
    return left, right, frames


class Evidence(unittest.TestCase):
    def test_archive(self):
        signed.verify(Path("docs/evidence/bcl-signed-bigmul"))

    def test_int32_control(self):
        left, right, frames = fragment()
        redirected = right[:-1] + [right[-1].replace(b"100E5\t00000508", b"20000\t0600063B")]
        self.assertRaises(ValueError, signed.compare, left, redirected, iter(()), iter(frames))
        self.assertRaises(ValueError, signed.compare, left[:-2], right[:-2], iter(()), iter(frames))

    def test_leaf(self):
        left, right, frames = fragment()
        self.assertEqual(signed.compare(left, right, iter(()), iter(frames)),
                         {"0A00162C": 5})
        leaf = frames[0]
        for bad in (leaf.row, replace(leaf, children=(leaf,)), replace(leaf, outcome="unwind"),
                    replace(leaf, row=leaf.row[:6] + ("0600063A", leaf.row[7])),
                    replace(leaf, row=leaf.row[:4] + ("0A0037D6",) + leaf.row[5:])):
            self.assertRaises(ValueError, signed.compare, left, right, iter(()), iter([bad, *frames[1:]]))
        for bad in (frames[:-1], frames + [leaf]):
            self.assertRaises(ValueError, signed.compare, left, right, iter(()), iter(bad))

    def test_dispatch(self):
        left, right, frames = fragment()
        for old, new in ((left, left), (left, right[:-1]), (left[:-2], right[:-2]),
                         (left, [right[0], right[1].replace(b"63B", b"63A"), *right[2:]]),
                         ([left[0], left[1].replace(b"508", b"509"), *left[2:]], right)):
            self.assertRaises(ValueError, signed.compare, old, new, iter(()), iter(frames))
        # The adjacent unsigned overload must keep its earlier managed root.
        prior = signed.LinkedFrame(("Decimal20Cases::WidenedProduct", signed.IMAGE, "060006F3",
                                    "IL_000C", "0A00162D", signed.CORE_SHA, "0600063A",
                                    "System.Math::BigMul"), "return", ())
        unsigned = right[1].replace(b"63B", b"63A").replace(b"IL_0004", b"IL_000C")
        left.append(unsigned)
        right.append(unsigned)
        signed.compare(left, right, iter([prior]), iter(frames + [prior]))
        self.assertRaises(ValueError, signed.compare, left, right, iter([prior]), iter(frames + [frames[0]]))
        self.assertRaises(ValueError, signed.compare, left, right[:-1] + [right[1]],
                          iter([prior]), iter(frames + [prior]))

    def test_compact(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            tasks = list(signed.rows(signed.HEX_TASKS))
            for row in tasks:
                if row["task"] == "TOTAL":
                    row.update(NATIVE="19912", ORIGINAL="163")
                if row["task"] == "TASK-034":
                    row.update(NATIVE="4071", ORIGINAL="131")
            signed.ledger.write(folder / "by-task.csv", list(tasks[0]), tasks)
            change = signed.change({"0A00162C": 5})
            signed.ledger.write(folder / "changes.csv", list(change), [change])
            entries = [f"{sha}  {name}\n" for name, sha in signed.OUTPUTS.items()]
            (folder / "outputs.sha256").write_text("".join(entries), encoding="utf8")
            signed.verify(folder)
            for name, old, new in (("by-task.csv", "19912", "19913"),
                                   ("changes.csv", "0600063B", "0600063A"),
                                   ("changes.csv", "0A00162C", "0A0037D6"),
                                   ("outputs.sha256", entries[-1].strip(), "")):
                path = folder / name
                data = path.read_bytes()
                path.write_bytes(data.replace(old.encode(), new.encode()))
                self.assertRaises(ValueError, signed.verify, folder)
                path.write_bytes(data)
            (folder / "declarations.csv").write_text("truncated", encoding="utf8")
            self.assertRaises(ValueError, signed.verify, folder)


if __name__ == "__main__":
    unittest.main()
