"""Offline test fragments for priority_readonly_remaining.py, not host evidence.

Run python -B tests/compat/bcl_audit/test_priority_readonly_remaining.py
from the checkout root with Python 3.11+.
"""
from collections import Counter
from dataclasses import replace
from hashlib import sha256
from io import StringIO
import csv
from pathlib import Path
import tempfile
import unittest

import priority_readonly_remaining as audit
from priority_product import CORE_SHA


def wire(*row):
    return ("\t".join(row) + "\n").encode()


def sample():
    left, right, prior, current = [], [], [], []
    for who, caller, il, ref, op, tag, route in (
            ("ReferenceSpanCases::Objects", "1539", "005C", "3C76", "100AC", "00000007", "return"),
            ("Binary32Cases::ByteWriter", "023C", "004F", "067B", "", "", "old"),
            ("ReferenceSpanCases::Bounds", "153B", "0030", "3C6F", "100AC", "00000007", "unwind"),
            ("BigInteger32Cases::ByteOutput", "021B", "00A0", "05EA", "10087", "000D0000", "keep")):
        site = "IL_" + il
        method, raw, token = "0600" + caller, "0A00" + ref, "06001CD9"
        call = wire(who, site, "28", raw, who, method)
        target = "System.ReadOnlySpan`1::get_Item"
        old = wire(who, site, op, tag, who, method)
        new = wire(target, site, "20001" if route == "unwind" else "20000", token, who, method)
        left.extend((call, new if route == "old" else old))
        right.extend((call, old if route == "keep" else new))
        if route == "keep":
            continue
        frame = (who, audit.signed.IMAGE, method, site, raw, CORE_SHA, token, target)
        events = [wire(*frame, "enter")]
        if route == "unwind":
            helper = "System.ThrowHelper::ThrowIndexOutOfRangeException"
            edge = (who, CORE_SHA, token, "IL_0009", "06002449", CORE_SHA, "06002449", helper)
            events.extend([wire(*edge, "enter"),
                           wire(who, CORE_SHA, "06002449", "IL_0000", "060015B8", CORE_SHA, "060015B8",
                                "System.IndexOutOfRangeException::.ctor", "service"),
                           wire(who, CORE_SHA, "06002449", "IL_0005", "00000000", CORE_SHA, "06002449",
                                helper, "throw"),
                           wire(*edge, "unwind"), wire(*frame, "unwind")])
        else:
            events.extend([wire(who, CORE_SHA, token, "IL_0016", "2B0004B3", CORE_SHA, "06008364",
                                "System.Runtime.CompilerServices.Unsafe::Add", "service"), wire(*frame, "return")])
        if route == "old":
            prior.extend(events)
        current.extend(events)
    return left, right, prior, current


class RemainingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.calls = audit.inventory()
        cls.small = {line: cls.calls[line] for line in sample()[0][::2]}

    def test_wire_order(self):
        left, right, old, new = sample()
        self.assertEqual(audit.compare(left, right, old, new, self.small).total(), 4)
        for before, after in ((left, left), (left, right[:-1]), (left[2:], right[2:]),
                              (left[:-1], right[:-1]), (left[:-2], right[:-2])):
            self.assertRaises(ValueError, audit.compare, before, after, old, new, self.small)
        for damaged in (new[1:], new[:-1], new + new[-1:], new[:3] + new[6:], old + new[:3] + new[6:],
                        new[:3] + [x.replace(b"\n", b"\r\n") for x in old] + new[6:]):
            self.assertRaises(ValueError, audit.compare, left, right, old, damaged, self.small)

    def test_dispatch_and_receiver_identity(self):
        left, right, old, new = sample()
        for index, source, other in ((0, b"3C76", b"3C6F"), (1, b"1CD9", b"1CDA"),
                                     (3, b"20000", b"10087"), (5, b"20001", b"20000"),
                                     (7, b"10087", b"20000")):
            bad = right.copy()
            bad[index] = bad[index].replace(source, other)
            self.assertRaises(ValueError, audit.compare, left, bad, old, new, self.small)
        for i in (1, 5):
            bad = left.copy()
            bad[i] = bad[i].replace(b"100AC", b"100DB")
            self.assertRaises(ValueError, audit.compare, bad, right, old, new, self.small)
        for call in self.calls.values():
            if call.site[3] in audit.MOVED:
                changed = "String" if call.element != "String" else "Object"
                self.assertRaises(ValueError, audit.migrated, replace(call, element=changed))

    def test_all_event_fields_and_unwind_order(self):
        left, right, old, new = sample()
        for i, event in enumerate(new):
            for j in range(9):
                fields = event.split(b"\t")
                fields[j] = b"changed"
                changed = new[:i] + [b"\t".join(fields)] + new[i + 1:]
                self.assertRaises(ValueError, audit.compare, left, right, old, changed, self.small)
        new[-1], new[-2] = new[-2], new[-1]
        self.assertRaises(ValueError, audit.compare, left, right, old, new, self.small)

    def visits(self):
        hits = Counter()
        controls = {"0A0000D9": 495, "0A00098E": 1843, "0A00067B": 1845, "0A00061F": 1930,
                    "0A0005EA": 2102, "0A000620": 852}
        for call in self.calls.values():
            raw = call.site[3]
            if raw in audit.MOVED:
                hits[call] = 25 if call.site[:2] == ("MemoryStats32Cases::GenerationSizes", "IL_0054") else 5
            elif raw in controls:
                hits[call] = controls.pop(raw)
        self.assertFalse(controls)
        return hits

    def test_single_declaration_and_compact_change(self):
        records = [audit.declaration(token) for token in audit.PROPERTIES]
        other = dict(records[0], module="Elsewhere")
        records.append(other)
        delta, totals = audit.classify(records, self.visits())
        self.assertEqual(totals["TOTAL"], {"NATIVE": 2, "ORIGINAL": 2, "NATIVE+ORIGINAL": 1})
        self.assertEqual(other["after"], "NATIVE+ORIGINAL")
        self.assertEqual(len(delta), 1)
        row = delta[0]
        self.assertEqual([row[k] for k in ("tokens", "after", "handler_ids", "direct", "events", "unwinds")],
                         ["06001CD9", "ORIGINAL", "", "225", "810", "45"])
        output = StringIO()
        writer = csv.DictWriter(output, list(row), lineterminator="\n")
        writer.writeheader()
        writer.writerow(row)
        self.assertEqual(sha256(output.getvalue().encode()).hexdigest(), audit.OUTPUTS["changes.csv"])

    def test_reject_wrong_counts_and_keys(self):
        def table():
            return [audit.declaration(token) for token in audit.PROPERTIES]

        hits = self.visits()
        for call in hits:
            bad = hits.copy()
            bad[call] += 1
            self.assertRaises(ValueError, audit.change, bad)
        for i in range(4):
            for key in ("type", "signature", "handler_ids", "after", "tokens", "assembly_identity"):
                records = table()
                records[i][key] = "wrong"
                self.assertRaises(ValueError, audit.classify, records, hits)
        for bad in (table()[1:], table() + table()[:1]):
            self.assertRaises(ValueError, audit.classify, bad, hits)

    def test_archived_digests(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            manifest = folder / "outputs.sha256"
            manifest.write_text("", encoding="utf8")
            self.assertRaises(ValueError, audit.verify, folder)
            manifest.write_text("".join(f"{sha}  {name}\n" for name, sha in audit.OUTPUTS.items()),
                                encoding="utf8")
            (folder / "by-task.csv").write_bytes(b"substituted\n")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
