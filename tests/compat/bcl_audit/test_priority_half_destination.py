"""Exercise Priority batch 48 rejection paths without running the native host."""
from collections import Counter
import unittest

from priority_half_destination import (
    BEFORE, CAST, CHECKED, CTOR, HELPER, INTEGER, MIGRATED, NAN, SINGLE, SITES, TO_HALF,
    TRUNCATING, migration,
)


class HalfReplayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        old, new, events = [], [], []
        for site, n in migration.expected.items():
            dispatch = site.dispatch(site.opcode, site.raw)
            left, right = migration.routes(site)
            for i in range(n):
                old.extend((dispatch, left))
                new.extend((dispatch, right))
                events.extend(migration.events(site, i))
        cls.old, cls.new, cls.events = old, new, events

    def test_changes(self):
        counts = migration.compare(self.old, self.new, [], self.events)
        self.assertEqual((sum(counts.values()), len(self.events)), (10662, 950))
        self.assertEqual(sum(n for s, n in counts.items() if s.raw in MIGRATED), 10)
        rows = {r["tokens"]: r for r in migration.changes(counts)}
        self.assertEqual(set(rows), {CHECKED, TRUNCATING, INTEGER, SINGLE, TO_HALF})
        for token, direct, nested, controls in (
                (CHECKED, "5", "0", "0"), (TRUNCATING, "5", "0", "0"), (INTEGER, "0", "5", "40"),
                (SINGLE, "0", "10", "215"), (TO_HALF, "0", "10", "30")):
            row = rows[token]
            self.assertEqual((row["direct"], row["nested"], row["native_controls"]), (direct, nested, controls))
            self.assertEqual(row["after"], "ORIGINAL" if controls == "0" else "NATIVE+ORIGINAL")
            self.assertEqual(row["handler_ids"], "" if controls == "0" else BEFORE[token]["handler_ids"])
        self.assertEqual(Counter(e.rstrip().split(b"\t")[-1] for e in self.events),
                         {b"enter": 440, b"return": 440, b"service": 70})

    def test_dispatch_rejections(self):
        for raw in SITES:
            site = next(s for s in migration.sites if s.raw == raw)
            pos = self.old.index(site.dispatch("28", raw))
            new = self.new.copy()
            new[pos + 1] = site.dispatch("20001", CHECKED, "System.Half::CreateChecked")
            self.assertRaises(ValueError, migration.compare, self.old, new, [], self.events)
            self.assertRaises(ValueError, migration.compare, self.old[:pos] + self.old[pos + 2:],
                              self.new[:pos] + self.new[pos + 2:], [], self.events)
            old = self.old.copy()
            old[pos + 1] = site.dispatch("100C7", "00000000")
            self.assertRaises(ValueError, migration.compare, old, self.new, [], self.events)

    def test_changed_body_or_service(self):
        for token, stage, field, value in (
                (CHECKED, "enter", 4, "2B000348"), (TRUNCATING, "return", 1, "different"),
                (HELPER, "enter", 4, "2B0002DE"), (INTEGER, "return", 2, TRUNCATING),
                (SINGLE, "enter", 3, "IL_0001"), (NAN, "enter", 5, "different"),
                (TO_HALF, "enter", 6, SINGLE), (CTOR, "enter", 7, "System.Half::op_Explicit"),
                (CAST, "service", 4, "2B00023C"), (CAST, "service", 8, "enter")):
            index = next(i for i, e in enumerate(self.events)
                         if e.rstrip().split(b"\t")[6::2] == [token.encode(), stage.encode()])
            fields = self.events[index].rstrip().split(b"\t")
            self.assertNotEqual(fields[field], value.encode())
            fields[field] = value.encode()
            after = self.events.copy()
            after[index] = b"\t".join(fields) + b"\n"
            self.assertRaises(ValueError, migration.compare, self.old, self.new, [], after)
        for after in (self.events[1:], self.events[:-1], self.events + self.events[:1]):
            self.assertRaises(ValueError, migration.compare, self.old, self.new, [], after)


if __name__ == "__main__":
    unittest.main()
