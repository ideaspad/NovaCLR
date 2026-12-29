"""Reject losses, forged nested frames and handler aliases in the wide integer replay."""
from collections import Counter
import unittest

from priority_wide_create import BEFORE, CONTROLS, EXCEPTION, ICTOR, RAISE, ROOTS, UCTOR, migration


def table():
    return [row.copy() for row in BEFORE.values()]


def fixture():
    old, new, events = [], [], []
    for site, count in migration.expected.items():
        call = site.dispatch(site.opcode, site.raw)
        for visit in range(count):
            prior, route = migration.routes(site, visit)
            old.extend((call, prior))
            new.extend((call, route))
            events.extend(migration.events(site, visit))
    return old, new, [], events


class WideCreateReplay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.streams = fixture()

    def test_all_roots_and_controls(self):
        counts = migration.compare(*self.streams)
        self.assertEqual((len(counts), counts.total()), (1271, 10741))
        self.assertEqual(sum(n for site, n in counts.items() if site.raw in CONTROLS), 10711)
        events = Counter(row.rstrip().split(b"\t")[-1] for row in self.streams[-1])
        self.assertEqual(events, {b"enter": 1205, b"return": 1197, b"throw": 2, b"service": 2, b"unwind": 8})
        changes, tasks = migration.classify(table(), counts)
        self.assertEqual(Counter(row["after"] for row in changes), {"ORIGINAL": 6, "NATIVE+ORIGINAL": 9})
        self.assertEqual(sum(tasks["TOTAL"].values()), len(BEFORE))

    def test_prior_declarations(self):
        for key in ("type", "name", "signature", "handler_ids", "task", "after"):
            data = table()
            data[0][key] = "wrong"
            self.assertRaises(ValueError, migration.classify, data, migration.expected)
        for data in (table()[:-1], table() + table()[:1]):
            self.assertRaises(ValueError, migration.classify, data, migration.expected)

    def test_methodspec_native_control_and_alias(self):
        old, new, prior, events = self.streams
        for raw in (*ROOTS, *CONTROLS):
            site = next(s for s in migration.sites if s.raw == raw)
            pos = old.index(site.dispatch(site.opcode, raw))
            wrong = new.copy()
            wrong[pos + 1] = site.dispatch("100C7", "00010811") if raw != "0A0016D7" else old[pos]
            self.assertRaises(ValueError, migration.compare, old, wrong, prior, events)
            self.assertRaises(ValueError, migration.compare, old[:pos] + old[pos + 2:],
                              new[:pos] + new[pos + 2:], prior, events)
        for original, forged in ((b"\t20001\t", b"\t20000\t"), (b"\t20000\t", b"\t20001\t")):
            wrong = new.copy()
            index = next(i for i, row in enumerate(new) if original in row)
            wrong[index] = new[index].replace(original, forged)
            self.assertRaises(ValueError, migration.compare, old, wrong, prior, events)

    def test_changed_parent_site_service_throw_and_unwind(self):
        old, new, prior, events = self.streams
        for target, kind, column, replacement in (
                (ICTOR, "enter", 6, UCTOR), (UCTOR, "return", 7, "System.Int128::.ctor"),
                ("0600293B", "enter", 4, "0600293A"), ("0600296D", "enter", 3, "IL_01AF"),
                (EXCEPTION, "service", 8, "enter"), (RAISE, "throw", 4, EXCEPTION),
                (RAISE, "unwind", 8, "return"), ("0600297F", "unwind", 8, "return"),
                ("060017F6", "enter", 1, "wrong"), ("06002980", "enter", 2, "06000001")):
            index = next(i for i, row in enumerate(events)
                         if row.rstrip().split(b"\t")[6::2] == [target.encode(), kind.encode()])
            fields = events[index].rstrip().split(b"\t")
            fields[column] = replacement.encode()
            wrong = events.copy()
            wrong[index] = b"\t".join(fields) + b"\n"
            self.assertRaises(ValueError, migration.compare, old, new, prior, wrong)
        for wrong in (events[1:], events[:-1], events + events[:1]):
            self.assertRaises(ValueError, migration.compare, old, new, prior, wrong)


if __name__ == "__main__":
    unittest.main()
