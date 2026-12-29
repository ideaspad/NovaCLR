"""Run python -B tests/compat/bcl_audit/test_priority_span_getters.py at the checkout root.

Synthetic counts exercise stream checking only. Real paths require both raw captures.
"""
from collections import Counter, defaultdict
from pathlib import Path
import tempfile
import unittest

import priority_span_getters as audit


def records():
    return [audit.declaration(token) for token in audit.DECLARATIONS]


def fixture(calls):
    # Exercise the real entry and physical site sets with synthetic repetitions.
    # Each site receives at least one visit, enough to test closure accounting.
    groups = defaultdict(list)
    for call in calls.values():
        groups[call.site[3]].append(call)
    counts = Counter()
    for closures in audit.CLOSED.values():
        for _, raw, _, _, _, total in closures:
            group = groups[raw]
            counts.update(group)
            counts[group[0]] += total - len(group)
    before, after, prior, current = [], [], [], []
    for call, count in counts.items():
        site = audit.wire(call.site)
        before.extend([site, call.dispatch(True)] * count)
        after.extend([site, call.dispatch(False)] * count)
        events = [audit.wire(event) for event in call.events()] * count
        current.extend(events)
        if not call.moved:
            prior.extend(events)
    return counts, (before, after, prior, current)


class Replay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.calls = audit.inventory()
        cls.visits, cls.streams = fixture(cls.calls)

    def compare(self, *streams):
        return audit.compare(*streams, self.calls)

    def test_complete_coverage_and_classification(self):
        self.assertEqual(self.compare(*self.streams), self.visits)
        self.assertEqual(len(self.visits), 212)
        self.assertEqual(len({(c.site[5], c.site[1]) for c in self.visits}), 196)
        rows = records()
        rows.append(dict(rows[0], module="Foreign", after="UNKNOWN"))
        changes, totals = audit.classify(rows, self.visits)
        self.assertEqual(totals["TOTAL"], {"ORIGINAL": 4, "UNKNOWN": 1})
        self.assertEqual(len(changes), 4)
        details = {row["tokens"]: row for row in changes}
        prior = details["06001CDA"]
        self.assertEqual((prior["before"], prior["observed_before"], prior["after"]),
                         ("ORIGINAL", "NATIVE+ORIGINAL", "ORIGINAL"))
        self.assertEqual((prior["direct"], prior["retained_direct"]), (2241, 1930))
        self.assertIn("CharSpan/00000004", prior["observed_handlers"].split())
        self.assertEqual(sum(row["events"] for row in changes), 8210)
        self.assertEqual(rows[-1]["after"], "UNKNOWN")

    def test_shared_opcode_cannot_identify_receiver(self):
        old, new, prior, current = self.streams
        # Both concrete Int32 Length members used the same native opcode.
        left = next(i for i, line in enumerate(old) if b"\t28\t0A00272F\t" in line)
        right = next(i for i, line in enumerate(old) if b"\t28\t0A0030A3\t" in line)
        self.assertIn(b"\t10007\t00000000\t", old[left + 1])
        self.assertIn(b"\t10007\t00000000\t", old[right + 1])
        bad = new.copy()
        bad[left + 1] = bad[left + 1].replace(b"06001CDA", b"06001E7A")
        self.assertRaises(ValueError, self.compare, old, bad, prior, current)
        bad = old.copy()
        bad[right + 1] = bad[right + 1].replace(b"10007", b"10017")
        self.assertRaises(ValueError, self.compare, bad, new, prior, current)

    def test_reordered_or_misattributed_events(self):
        old, new, prior, current = self.streams
        pos = next(i for i, line in enumerate(current) if b"\t0A003C78\t" in line)
        for source, wrong in ((b"0A003C78", b"0A003C70"), (b"06001CDA", b"06001CDB"),
                              (audit.CORE_SHA.encode(), audit.signed.IMAGE.encode()), (b"enter", b"return")):
            changed = current.copy()
            changed[pos] = changed[pos].replace(source, wrong, 1)
            self.assertNotEqual(changed[pos], current[pos])
            self.assertRaises(ValueError, self.compare, old, new, prior, changed)
        changed = current.copy()
        changed[pos], changed[pos + 1] = changed[pos + 1], changed[pos]
        self.assertRaises(ValueError, self.compare, old, new, prior, changed)

    def test_retained_nested_byte_getters(self):
        rows = [audit.wire((*audit.NESTED_LENGTH, event)) for event in ("enter", "return")] * 200
        self.assertEqual(list(audit.check_nested(rows)), rows)
        with self.assertRaises(ValueError):
            list(audit.check_nested(rows[:-1]))
        rows[1] = rows[1].replace(b"0A000273", b"0A000275")
        with self.assertRaises(ValueError):
            list(audit.check_nested(rows))

    def test_existing_byte_frames_still_identified(self):
        old, new, prior, current = self.streams
        for collection in (prior, current):
            self.assertIn(b"\t0A00061F\t", collection[0])
        # Even an identical change in both captures must be rejected.
        corrupt = lambda stream: [stream[0].replace(b"0A00061F", b"0A00098D"), *stream[1:]]
        self.assertRaises(ValueError, self.compare, old, new, corrupt(prior), corrupt(current))

    def test_missing_extra_or_unrelated_rows(self):
        old, new, prior, current = self.streams
        self.assertRaises(ValueError, self.compare, old, new, prior, current[:-1])
        self.assertRaises(ValueError, self.compare, old, new, prior, current + current[-1:])
        self.assertRaises(ValueError, self.compare, old, new, prior[:-1], current)
        self.assertRaises(ValueError, self.compare, old, new[:-1], prior, current)
        self.assertRaises(ValueError, self.compare, old[:-2], new[:-2], prior, current[:-2])
        self.assertRaises(ValueError, self.compare, old + [b"kept\n"], new + [b"changed\n"], prior, current)

    def test_declaration_integrity(self):
        for key in ("type", "name", "tokens", "signature", "handler_ids", "after", "assembly_identity"):
            table = records()
            table[0][key] = "changed"
            self.assertRaises(ValueError, audit.classify, table, self.visits)
        self.assertRaises(ValueError, audit.classify, records()[:-1], self.visits)
        self.assertRaises(ValueError, audit.classify, records() + records()[:1], self.visits)

    def test_projection_rechecks_each_closure(self):
        changed = self.visits.copy()
        for raw, delta in (("0A003C78", 1), ("0A003C70", -1)):
            changed[next(c for c in changed if c.site[3] == raw)] += delta
        self.assertEqual(changed.total(), self.visits.total())
        self.assertRaises(ValueError, audit.classify, records(), changed)

    def test_compact_integrity(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            manifest = folder / "outputs.sha256"
            manifest.write_text("wrong\n", encoding="ascii")
            self.assertRaises(ValueError, audit.verify, folder)
            manifest.write_bytes("".join(f"{v}  {k}\n" for k, v in audit.OUTPUTS.items()).encode())
            (folder / "by-task.csv").write_bytes(b"bad\n")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
