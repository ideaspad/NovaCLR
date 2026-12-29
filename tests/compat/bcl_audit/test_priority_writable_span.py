"""Negative tests for the batch-36 replay. Synthetic rows do not establish execution.

Run python -B tests/compat/bcl_audit/test_priority_writable_span.py at the checkout root.
"""
from collections import Counter
from pathlib import Path
import tempfile
import unittest

import priority_writable_span as audit


def fixture(calls):
    counts = Counter({c: 5 if c.fault else 1 for c in calls.values()})
    for element, (_, _, _, total) in audit.CLOSED.items():
        selected = [c for c in counts if c.element == element]
        counts[next(c for c in selected if not c.fault)] += total - sum(counts[c] for c in selected)
    before, after, current = [], [], []
    for call, count in counts.items():
        site = audit.wire(call.site)
        before.extend([site, call.dispatch(True)] * count)
        after.extend([site, call.dispatch(False)] * count)
        current.extend([audit.wire(event) for event in call.events()] * count)
    return counts, before, after, current


def replace(rows, source, wrong):
    copy = rows.copy()
    pos = next(i for i, row in enumerate(copy) if source in row)
    copy[pos] = copy[pos].replace(source, wrong, 1)
    return copy


class Replay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.calls = audit.inventory()
        cls.visits, cls.before, cls.after, cls.events = fixture(cls.calls)

    def compare(self, current, before=None, after=None, prior=()):
        return audit.compare(self.before if before is None else before, self.after if after is None else after,
                             prior, current, self.calls)

    def test_closures_and_shared_caller(self):
        self.assertEqual(self.compare(self.events), self.visits)
        self.assertEqual(len(self.events), 38226)
        rows = [audit.declaration(), dict(audit.declaration(), module="Other", after="UNKNOWN")]
        changes, tasks = audit.classify(rows, self.visits)
        self.assertEqual(tasks["TOTAL"], {"ORIGINAL": 1, "UNKNOWN": 1})
        self.assertEqual(len(changes), 1)
        row = changes[0]
        self.assertEqual((row["closures"], row["entry_sites"], row["physical_sites"]), (4, 332, 328))
        self.assertEqual((row["unsafe_add"], row["returns"], row["unwinds"]), (12672, 12672, 35))
        self.assertEqual((row["throw_helper"], row["throws"], row["exception_service"]), (35, 35, 35))
        self.assertEqual(set(row["observed_handlers"].split()), {
            "Binary/000D0000", "CharSpan/00000007", "SpanItem/00000000", "SingleBuffer/00000004"})

    def test_same_native_opcode_or_same_element(self):
        for old, new in ((b"10087\t000D0000", b"10087\t00040000"), (b"10006\t00000000", b"10007\t00000000"),
                         (b"10094\t00000007", b"10094\t00000006"), (b"10114\t00000004", b"10114\t00000005")):
            self.assertRaises(ValueError, self.compare, self.events, before=replace(self.before, old, new))
        for old, new in ((b"06001E79", b"06001CD9"), (b"0A000664", b"0A0005EA"),
                         (b"20001\t", b"20000\t"), (b"System.Span", b"System.ReadOnlySpan")):
            self.assertRaises(ValueError, self.compare, self.events, after=replace(self.after, old, new))

    def test_original_method_and_helper_subtrees(self):
        for old, new in ((b"2B0004B3", b"2B0004B5"), (b"06008364", b"06008380"), (b"IL_0016", b"IL_0017"),
                         (b"06002449", b"0600244A"), (b"060015B8", b"06000C9E"), (b"service", b"return"),
                         (b"throw", b"return"), (b"unwind", b"return")):
            self.assertRaises(ValueError, self.compare, replace(self.events, old, new))

    def test_preserve_prior_rows_and_length(self):
        self.assertRaises(ValueError, self.compare, self.events[:-1])
        self.assertRaises(ValueError, self.compare, self.events + self.events[:1])
        self.assertRaises(ValueError, self.compare, self.events, after=self.after[:-1])
        self.assertRaises(ValueError, self.compare, self.events, before=self.before + [b"kept\n"],
                          after=self.after + [b"changed\n"])
        self.assertRaises(ValueError, self.compare, self.events, prior=[b"unexpected\n"])

    def test_shared_fault_distribution_and_declaration(self):
        visits = self.visits.copy()
        left, right = [c for c in visits if c.physical == ("0600174B", "IL_004E")]
        visits[left] -= 1
        visits[right] += 1
        self.assertRaises(ValueError, audit.classify, [audit.declaration()], visits)
        self.assertRaises(ValueError, audit.classify, [], self.visits)
        self.assertRaises(ValueError, audit.classify, [audit.declaration(), audit.declaration()], self.visits)
        for field in ("signature", "type", "tokens", "handler_ids", "after"):
            table = [audit.declaration()]
            table[0][field] = "changed"
            self.assertRaises(ValueError, audit.classify, table, self.visits)

    def test_compact_tamper(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "outputs.sha256").write_bytes(b"bad\n")
            self.assertRaises(ValueError, audit.verify, folder)
            (folder / "outputs.sha256").write_bytes("".join(f"{v}  {k}\n" for k, v in audit.OUTPUTS.items()).encode())
            (folder / "by-task.csv").write_bytes(b"bad\n")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
