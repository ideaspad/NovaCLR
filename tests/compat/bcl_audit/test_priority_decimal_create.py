"""Adversarial offline checks for Decimal.Create integer and retained floating paths."""
from collections import Counter
import unittest

from priority_decimal_create import (
    BEFORE, CHECKED, CTOR, EQUAL, IMPLICIT, LONG, SATURATING, SHORT, TO_CHECKED, TRUNCATING, TYPE, U32, U64,
    migration,
)


def table():
    return [row.copy() for row in BEFORE.values()]


def fixture():
    old, new, events = [], [], []
    for site, n in migration.expected.items():
        call = site.dispatch(site.opcode, site.raw)
        before, after = migration.routes(site)
        for i in range(n):
            old.extend((call, before))
            new.extend((call, after))
            events.extend(migration.events(site, i))
    return old, new, [], events


class DecimalCreateReplay(unittest.TestCase):
    def test_all_controls_and_nested_frames(self):
        streams = fixture()
        counts = migration.compare(*streams)
        self.assertEqual((len(counts), counts.total()), (1202, 10412))
        self.assertEqual(len(streams[-1]), 760)
        self.assertEqual(sum(n for site, n in counts.items() if site.raw in migration.controls), 10397)
        edges = migration.edges(counts)
        self.assertEqual(edges[CHECKED, "IL_0036", TO_CHECKED], 5)
        self.assertEqual(edges[TO_CHECKED, "IL_007E", IMPLICIT], 5)
        self.assertEqual(edges[IMPLICIT, "IL_0001", CTOR], 5)
        self.assertEqual(edges[LONG, "IL_0001", U64], 5)
        self.assertEqual(edges[SHORT, "IL_0001", U32], 5)

    def test_mixed_declarations_and_original_only_siblings(self):
        actual = table()
        delta, tasks = migration.classify(actual, migration.expected)
        rows = {r["tokens"]: r for r in actual}
        self.assertEqual({t for t in rows if rows[t]["after"] == "NATIVE+ORIGINAL"},
                         {TYPE, EQUAL, CHECKED, TRUNCATING, U32, U64, CTOR})
        self.assertEqual({t for t in rows if rows[t]["after"] == "ORIGINAL"}, {LONG, SHORT, IMPLICIT})
        self.assertEqual(rows[CHECKED]["handler_ids"], "Decimal/00000038")
        self.assertEqual(rows[TRUNCATING]["handler_ids"], "Decimal/0000003E")
        self.assertEqual(rows[SATURATING], BEFORE[SATURATING])
        self.assertEqual(tasks["TOTAL"], Counter({"NATIVE": 1, "ORIGINAL": 3, "NATIVE+ORIGINAL": 7}))
        self.assertEqual(len(delta), 6)
        self.assertEqual(sum(int(r["events"]) for r in delta), 760)
        self.assertEqual(sum(int(r["native_controls"]) for r in delta), 30)
        for key in ("tokens", "signature", "handler_ids", "task", "kind", "after"):
            wrong = table()
            wrong[0][key] = "wrong"
            self.assertRaises(ValueError, migration.classify, wrong, migration.expected)
        for invalid in (table()[:-1], table() + table()[:1]):
            self.assertRaises(ValueError, migration.classify, invalid, migration.expected)

    def test_reject_changed_and_missing_physical_controls(self):
        old, new, prior, events = fixture()
        for raw in ("2B000133", "2B000134", "2B000135", "2B000136", "0A0015B2", "0A0015B3",
                    "0A00003F", "0A00004D"):
            s = next(site for site in migration.sites if site.raw == raw)
            pos = old.index(s.dispatch(s.opcode, raw))
            wrong = new.copy()
            wrong[pos + 1] = s.dispatch("20000", "06000421", "System.Decimal::CreateChecked")
            self.assertRaises(ValueError, migration.compare, old, wrong, prior, events)
            self.assertRaises(ValueError, migration.compare, old[:pos] + old[pos + 2:],
                              new[:pos] + new[pos + 2:], prior, events)

    def test_wrong_methodspec_constraint_and_type_tests(self):
        old, new, prior, events = fixture()
        for operand, column, replacement in (
                (b"2B000131", 4, b"2B000132"), (b"2B0000A7", 3, b"IL_003C"),
                (b"2B0000A7", 6, b"0600043B"), (b"2B0000A8", 4, b"2B0000A6"),
                (b"06000A81", 5, b"unknown"), (b"06000B35", 2, b"06000001"),
                (b"060003D8", 6, b"060003D3"), (b"06000389", 8, b"service")):
            pos = next(i for i, event in enumerate(events) if event.split(b"\t")[4] == operand)
            wrong = events.copy()
            fields = wrong[pos].rstrip().split(b"\t")
            fields[column] = replacement
            wrong[pos] = b"\t".join(fields) + b"\n"
            self.assertRaises(ValueError, migration.compare, old, new, prior, wrong)
        for wrong in (events[:-1], events + events[-2:], events[1:]):
            self.assertRaises(ValueError, migration.compare, old, new, prior, wrong)


if __name__ == "__main__":
    unittest.main()
