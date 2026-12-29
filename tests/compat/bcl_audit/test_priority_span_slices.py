"""Exercise the batch-35 checker with synthetic streams, never as execution evidence.

Run python -B tests/compat/bcl_audit/test_priority_span_slices.py at the checkout root.
"""
from collections import Counter, defaultdict
from pathlib import Path
import tempfile
import unittest

import priority_span_slices as audit


def records():
    return [audit.declaration(token) for token in audit.TARGETS]


def fixture(calls):
    groups = defaultdict(list)
    for call in calls.values():
        groups[call.site[3]].append(call)
    counts = Counter()
    for closures in audit.CLOSED.values():
        for _, raw, _, total in closures:
            remaining = total
            normal = []
            for call in groups[raw]:
                counts[call] = 5 if call.fault else 1
                remaining -= counts[call]
                if not call.fault:
                    normal.append(call)
            if remaining:
                counts[normal[0]] += remaining
    before, after, current = [], [], []
    for call, count in counts.items():
        site = audit.wire(call.site)
        before.extend([site, call.dispatch(True)] * count)
        after.extend([site, call.dispatch(False)] * count)
        current.extend([audit.wire(event) for event in call.events()] * count)
    return counts, before, after, current


class Replay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.calls = audit.inventory()
        cls.visits, cls.before, cls.after, cls.events = fixture(cls.calls)

    def compare(self, current, before=None, after=None, prior=()):
        return audit.compare(self.before if before is None else before, self.after if after is None else after,
                             prior, current, self.calls)

    def test_four_overloads_and_private_calls(self):
        self.assertEqual(self.compare(self.events), self.visits)
        self.assertEqual(len(self.events), 9690)
        rows = records()
        rows.append(dict(rows[0], module="Other", after="UNKNOWN"))
        changes, tasks = audit.classify(rows, self.visits)
        self.assertEqual(tasks["TOTAL"], {"ORIGINAL": 4, "UNKNOWN": 1})
        self.assertEqual(len(changes), 4)
        self.assertEqual(sum(row["unsafe_add"] for row in changes), 1908)
        self.assertEqual(sum(row["ctor_entries"] for row in changes), 1908)
        self.assertEqual(sum(row["throw_helper"] for row in changes), 25)
        self.assertEqual(sum(row["throws"] for row in changes), 25)
        self.assertEqual(sum(row["exception_service"] for row in changes), 25)
        self.assertEqual({row["ctor"] for row in changes}, {"06001CD8", "06001E78"})
        self.assertTrue(all("SpanSlice/00000000" in row["observed_handlers"] for row in changes))

    def test_same_native_opcode_distinct_overloads(self):
        for source, target in ((b"06001CE9", b"06001CEA"), (b"06001E8B", b"06001CE9")):
            pos = next(i for i, row in enumerate(self.after)
                       if b"\t20000\t" + source in row and self.before[i].split(b"\t")[2] == b"10087")
            after = self.after.copy()
            after[pos] = after[pos].replace(source, target)
            self.assertRaises(ValueError, self.compare, self.events, after=after)
            before = self.before.copy()
            before[pos] = before[pos].replace(b"00040000", b"00030000")
            self.assertRaises(ValueError, self.compare, self.events, before=before)

    def test_constructor_and_byref_provenance(self):
        for source, wrong in ((b"0A000819", b"0A000764"), (b"06001E78", b"06001CD8"),
                              (b"2B0004B3", b"2B0004B5"), (b"06008364", b"06008380"),
                              (b"IL_001B", b"IL_0016"), (b"service", b"return")):
            pos = next(i for i, event in enumerate(self.events)
                       if source in event and (b"::Add\t" in event or b"::.ctor\t" in event))
            events = self.events.copy()
            events[pos] = events[pos].replace(source, wrong, 1)
            self.assertRaises(ValueError, self.compare, events)

    def test_exception_site_and_unwinding(self):
        for source, wrong in ((b"0600244A", b"06002449"), (b"06000C9E", b"060015B8"),
                              (b"throw", b"return"), (b"unwind", b"return")):
            pos = next(i for i, event in enumerate(self.events) if source in event)
            events = self.events.copy()
            events[pos] = events[pos].replace(source, wrong, 1)
            self.assertRaises(ValueError, self.compare, events)
        after = self.after.copy()
        pos = next(i for i, row in enumerate(after) if b"\t20001\t" in row)
        after[pos] = after[pos].replace(b"\t20001\t", b"\t20000\t")
        self.assertRaises(ValueError, self.compare, self.events, after=after)

    def test_preserve_old_rows_and_length(self):
        self.assertRaises(ValueError, self.compare, self.events[:-1])
        self.assertRaises(ValueError, self.compare, self.events + self.events[:1])
        self.assertRaises(ValueError, self.compare, self.events, after=self.after[:-1])
        self.assertRaises(ValueError, self.compare, self.events, before=self.before + [b"kept\n"],
                          after=self.after + [b"changed\n"])
        self.assertRaises(ValueError, self.compare, self.events, prior=[b"unexpected\n"])

    def test_projection_validates_sites_and_declarations(self):
        visits = self.visits.copy()
        fault = next(c for c in visits if c.fault)
        visits[fault] -= 1
        visits[next(c for c in visits if c.site[3] == fault.site[3] and not c.fault)] += 1
        self.assertRaises(ValueError, audit.classify, records(), visits)
        self.assertRaises(ValueError, audit.classify, records()[:-1], self.visits)
        self.assertRaises(ValueError, audit.classify, records() + records()[:1], self.visits)
        for field in ("signature", "type", "tokens", "handler_ids", "after"):
            table = records()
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
