"""Batch fifteen controls. Run python -B tests/compat/bcl_audit/test_priority_product.py.

The fragments exercise the offline checker, independently of current host output.
Use priority_product.py --verify docs/evidence/bcl-product for the real archive.
"""
from dataclasses import replace
from hashlib import sha256
from pathlib import Path
import tempfile
import unittest

import priority_product as product
from priority_product import CORE_SHA, LinkedFrame, signed


def fragments():
    left, right, frames = [], [], []
    entry = "Numeric23Cases::Products"
    caller = "06001363"
    for _ in range(5):
        for site, raw, handler, name, token, child in (
                ("IL_0003", "0A0037D6", "00000508", "System.Int32::BigMul", "06001658", "0600063B"),
                ("IL_000C", "0A0037D7", "00000509", "System.UInt32::BigMul", "060027DE", "0600063A")):
            call = f"{entry}\t{site}\t28\t{raw}\t{entry}\t{caller}\n".encode()
            native = f"{entry}\t{site}\t100E5\t{handler}\t{entry}\t{caller}\n".encode()
            managed = f"{name}\t{site}\t20000\t{token}\t{entry}\t{caller}\n".encode()
            left.extend([call, native])
            right.extend([call, managed])
            root = (entry, signed.IMAGE, caller, site, raw, CORE_SHA, token, name)
            leaf = (entry, CORE_SHA, token, "IL_0002", child, CORE_SHA, child, "System.Math::BigMul")
            frames.append(LinkedFrame(root, "return", (LinkedFrame(leaf, "return", ()),)))
    return left, right, frames


def change_field(frame, index, value):
    return replace(frame, row=frame.row[:index] + (value,) + frame.row[index + 1:])


class ProductEvidence(unittest.TestCase):
    def test_both_wrappers_enter_math_and_return(self):
        left, right, frames = fragments()
        events = [event.row + (event.event,) for frame in frames for event in frame.events()]
        self.assertEqual(product.compare(left, right, iter(()), product.parse_events(events)),
                         {"0A0037D6": 5, "0A0037D7": 5})
        for damaged in (events[:-1], events[:1] + events[2:], events[:1] + events[3:],
                        events[:4] + events, events[4:] + events[:4]):
            self.assertRaises(ValueError, product.compare, left, right, iter(()), product.parse_events(damaged))

    def test_native_handler_site_and_target_must_agree(self):
        left, right, frames = fragments()
        for index, old, new in ((0, b"0A0037D6", b"0A0037D7"),
                                (1, b"06001658", b"0600063B"),
                                (1, b"Int32", b"UInt32"),
                                (2, b"IL_000C", b"IL_0003"),
                                (3, b"060027DE", b"06001658"),
                                (3, b"20000", b"20001")):
            changed = right.copy()
            changed[index] = right[index].replace(old, new)
            with self.subTest(index=index, old=old):
                self.assertRaises(ValueError, product.compare, left, changed, iter(()), iter(frames))
        for index, old, new in ((1, b"00000508", b"00000509"), (3, b"00000509", b"00000508")):
            changed = left.copy()
            changed[index] = left[index].replace(old, new)
            self.assertRaises(ValueError, product.compare, changed, right, iter(()), iter(frames))
        for old, new, current in ((left, left, []), (left, right[:-1], frames),
                                  (left[:-2], right[:-2], frames[:-1]),
                                  (left + left[:2], right + right[:2], frames + frames[:1]),
                                  (left + left[:1], right + right[:1], frames),
                                  (left, right, frames + frames[:1])):
            self.assertRaises(ValueError, product.compare, old, new, iter(()), iter(current))

    def test_wrong_wrapper_or_nested_math_call_is_rejected(self):
        left, right, frames = fragments()
        for index in (0, 1):
            root = frames[index]
            leaf, = root.children
            other = frames[1 - index].children[0]
            for bad in (root.row, replace(root, outcome="unwind"), replace(root, children=()),
                        replace(root, children=(leaf, leaf)), change_field(root, 1, CORE_SHA),
                        change_field(root, 2, "060006F3"), change_field(root, 4, "0A00162C"),
                        change_field(root, 6, leaf.row[6])):
                changed = frames.copy()
                changed[index] = bad
                self.assertRaises(ValueError, product.compare, left, right, iter(()), iter(changed))
            for bad in (leaf.row, replace(leaf, children=(other,)), replace(leaf, outcome="unwind"),
                        change_field(leaf, 1, signed.IMAGE), change_field(leaf, 2, other.row[2]),
                        change_field(leaf, 3, "IL_0003"), change_field(leaf, 4, other.row[4]),
                        change_field(leaf, 5, signed.IMAGE), change_field(leaf, 6, other.row[6]),
                        change_field(leaf, 7, "System.Math::Mul")):
                changed = frames.copy()
                changed[index] = replace(root, children=(bad,))
                self.assertRaises(ValueError, product.compare, left, right, iter(()), iter(changed))

    def test_other_dispatches_and_prior_trees_remain_in_order(self):
        left, right, frames = fragments()
        entry = "Decimal20Cases::WidenedProduct"
        old = LinkedFrame((entry, signed.IMAGE, "060006F3", "IL_0004", "0A00162C",
                           CORE_SHA, "0600063B", "System.Math::BigMul"), "return", ())
        direct = f"System.Math::BigMul\tIL_0004\t20000\t0600063B\t{entry}\t060006F3\n".encode()
        wide = b"Numeric23Cases::Products\tIL_0026\t100E5\t00002A0A\tNumeric23Cases::Products\t06001363\n"
        left = [direct, *left, wide]
        right = [direct, *right, wide]
        product.compare(left, right, iter([old]), iter([old, *frames]))
        self.assertRaises(ValueError, product.compare, left, right, iter([old]), iter([*frames, old]))
        self.assertRaises(ValueError, product.compare, left, right[:-1] + [wide.replace(b"2A0A", b"2A0B")],
                          iter([old]), iter([old, *frames]))
        # A previous nested pair from the same fourteenth capture.
        ascii_entry = "CharCases::Ascii"
        char = (ascii_entry, signed.IMAGE, "0600034C", "IL_0022", "0A000950",
                CORE_SHA, "06000E2F", "System.Char::IsAsciiDigit")
        between = (ascii_entry, CORE_SHA, "06000E2F", "IL_0005", "06000E35",
                   CORE_SHA, "06000E35", "System.Char::IsBetween")
        nested = LinkedFrame(char, "return", (LinkedFrame(between, "return", ()),))
        left[0] = right[0] = b"System.Char::IsAsciiDigit\tIL_0022\t20000\t06000E2F\tCharCases::Ascii\t0600034C\n"
        product.compare(left, right, iter([nested]), iter([nested, *frames]))
        self.assertRaises(ValueError, product.compare, left, right, iter([nested]),
                          iter([replace(nested, children=()), *frames]))
        self.assertRaises(ValueError, product.compare, left, right, iter([nested, old]), iter([nested, *frames]))

    def test_raw_events_preserve_unrelated_bytes(self):
        _, _, frames = fragments()
        additions = [("\t".join((*event.row, event.event)) + "\n").encode()
                     for frame in frames for event in frame.events()]
        old = [b"unrelated\tsuspend\n", b"unrelated\tresume\n"]
        previous = sha256(b"".join(old)).hexdigest()
        data = old + additions
        self.assertEqual(list(product.managed_lines(data, previous)), [row.decode() for row in data])
        for bad in (additions, old[::-1] + additions, data + old, data[:-1] + [data[-1].replace(b"\n", b"\r\n")]):
            self.assertRaises(ValueError, list, product.managed_lines(bad, previous))

    def test_native_and_math_overloads_have_separate_identity(self):
        unsigned = "cc=00 arity=0 required=2 (UInt32,UInt32)->UInt64"
        prior = [
            dict(signed.DECLARATION, type="System.Int32", tokens="06001658"),
            dict(signed.DECLARATION, type="System.UInt32", tokens="060027DE",
                 signature=unsigned, handler_ids="MathScalar/00000509"),
            dict(signed.DECLARATION, after="ORIGINAL", handler_ids=""),
            dict(signed.DECLARATION, signature=unsigned, tokens="0600063A",
                 before="ORIGINAL", after="ORIGINAL", handler_ids=""),
        ]
        table = [dict(row) for row in prior]
        table.append(dict(prior[0], module="System.Data.Common", after="UNKNOWN", handler_ids=""))
        changes, tasks = product.classify(table, product.EXPECTED)
        self.assertEqual([row["tokens"] for row in changes], ["06001658", "060027DE"])
        self.assertEqual(tasks["TOTAL"], {"ORIGINAL": 4, "UNKNOWN": 1})
        self.assertEqual(table[-1]["after"], "UNKNOWN")
        self.assertEqual(table[2]["before"], "ORIGINAL")
        for index, field, value in ((0, "type", "System.Math"), (0, "signature", unsigned),
                                    (1, "handler_ids", "MathScalar/00000508"),
                                    (1, "module", "System.Data.Common"), (2, "after", "NATIVE"),
                                    (3, "signature", prior[0]["signature"])):
            damaged = [dict(row) for row in prior]
            damaged[index][field] = value
            with self.subTest(index=index, field=field):
                self.assertRaises(ValueError, product.classify, damaged, product.EXPECTED)
        self.assertRaises(ValueError, product.classify, [dict(row) for row in prior + prior[:1]], product.EXPECTED)
        self.assertRaises(ValueError, product.classify, prior, {"0A0037D6": 10})

    def test_compact_tables_separate_nested_hits_from_declarations(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            tasks = list(product.rows(product.SIGNED_TASKS))
            for row in tasks:
                if row["task"] == "TOTAL":
                    row.update(NATIVE="19910", ORIGINAL="165")
                if row["task"] == "TASK-034":
                    row.update(NATIVE="4069", ORIGINAL="133")
            product.ledger.write(folder / "by-task.csv", list(tasks[0]), tasks)
            changes = [p.change(5) for p in product.PRODUCTS]
            product.ledger.write(folder / "changes.csv", list(changes[0]), changes)
            manifest = "".join(f"{sha}  {name}\n" for name, sha in product.OUTPUTS.items())
            (folder / "outputs.sha256").write_text(manifest, encoding="utf8")
            product.verify(folder)
            for name, old, new in (("by-task.csv", "19910", "19900"),
                                   ("changes.csv", "06001658", "0600063B"),
                                   ("changes.csv", "0600063A", "0600063B"),
                                   ("changes.csv", "0A0037D7", "0A0037D6"),
                                   ("changes.csv", "IL_0002,5", "IL_0002,6"),
                                   ("outputs.sha256", "declarations.csv", "lost.csv")):
                path = folder / name
                data = path.read_bytes()
                path.write_bytes(data.replace(old.encode(), new.encode()))
                with self.subTest(name=name, old=old):
                    self.assertRaises(ValueError, product.verify, folder)
                path.write_bytes(data)
            index = folder / "declarations.csv"
            index.write_text("truncated", encoding="utf8")
            self.assertRaises(ValueError, product.verify, folder)
            self.assertRaises(ValueError, product.project, index, product.EXPECTED, folder)


if __name__ == "__main__":
    unittest.main()
