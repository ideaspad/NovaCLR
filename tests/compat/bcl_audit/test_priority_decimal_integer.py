"""Offline integrity checks for the Decimal(Int32) mixed-dispatch replay."""
from collections import Counter
import unittest

from priority_decimal_integer import CORE_SHA, CTOR, IMPLICIT, migration, signed
from priority_replay import physical


def fixture():
    left, right, prior, current = [], [], [], []
    for site, count in migration.expected.items():
        call = site.dispatch(site.opcode, site.raw)
        old, new = migration.routes(site)
        for visit in range(count):
            left.extend((call, old))
            right.extend((call, new))
            current.extend(migration.events(site, visit))
    return left, right, prior, current


def table():
    return [row.copy() for row in migration.declarations.values()]


class DecimalIntegerReplay(unittest.TestCase):
    def test_helpers_and_native_control_visits(self):
        streams = fixture()
        counts = migration.compare(*streams)
        self.assertEqual(len(counts), 80)
        self.assertEqual(Counter({key: sum(n for site, n in counts.items() if site.key == key)
                                  for key in (IMPLICIT, CTOR)}), {IMPLICIT: 630, CTOR: 428})
        self.assertEqual(sum(n for site, n in counts.items() if site.source != site.entry), 700)
        self.assertEqual(sum(n for site, n in counts.items() if site.entry.startswith("Decimal")
                             and site.key == IMPLICIT), 35)
        self.assertEqual(len(streams[3]), 2520)
        self.assertEqual(migration.edges(counts), {(IMPLICIT, "IL_0001", CTOR): 630})

    def test_shared_selector_does_not_merge_entries(self):
        left, right, prior, current = fixture()
        helpers = [site for site in migration.sites if site.caller == "06001F10"]
        self.assertEqual(len(helpers), 2)
        a, b = helpers
        first = left.index(a.dispatch("28", a.raw))
        left[first:first + 2] = [b.dispatch("28", b.raw), migration.routes(b)[0]]
        right[first:first + 2] = [b.dispatch("28", b.raw), migration.routes(b)[1]]
        current[:4] = migration.events(b, 0)
        with self.assertRaises(ValueError):
            migration.compare(left, right, prior, current)

    def test_changed_or_missing_control_routes(self):
        left, right, prior, current = fixture()
        for opcode in ("28", "73"):
            site = next(s for s in migration.sites if s.key == CTOR and s.opcode == opcode)
            pos = left.index(site.dispatch(opcode, site.raw))
            for missing in (True, False):
                old, new = left.copy(), right.copy()
                if missing:
                    del old[pos:pos + 2]
                    del new[pos:pos + 2]
                else:
                    new[pos + 1] = site.dispatch("20000", CTOR, "System.Decimal::.ctor")
                self.assertRaises(ValueError, migration.compare, old, new, prior, current)
        self.assertRaises(ValueError, migration.compare, left, left, prior, current)

    def test_real_constructor_operand_and_ancestry(self):
        old, new, prior, current = fixture()
        frame = current[1].rstrip().split(b"\t")
        self.assertEqual(frame[1:], [CORE_SHA.encode(), IMPLICIT.encode(), b"IL_0001", CTOR.encode(),
                                     CORE_SHA.encode(), CTOR.encode(), b"System.Decimal::.ctor", b"enter"])
        for column in range(9):
            copy = current.copy()
            fields = frame.copy()
            fields[column] = b"wrong"
            copy[1] = b"\t".join(fields) + b"\n"
            self.assertRaises(ValueError, migration.compare, old, new, prior, copy)
        for invalid in (current[:-1], current[1:], current + current[-4:]):
            self.assertRaises(ValueError, migration.compare, old, new, prior, invalid)

    def test_existing_tree_must_be_preserved(self):
        old, new, prior, current = fixture()
        entry = "Decimal16Cases::EqualScales"
        route = physical(("System.Decimal::get_Scale", "IL_004B", "20000", "06000399", entry, "060006BC"))
        frame = (entry, signed.IMAGE, "060006BC", "IL_004B", "0A0015B6",
                 CORE_SHA, "06000399", "System.Decimal::get_Scale")
        history = [physical((*frame, k)) for k in ("enter", "return")]
        self.assertEqual(migration.compare([route] + old, [route] + new, history, history + current),
                         migration.expected)
        self.assertRaises(ValueError, migration.compare, [route] + old, [route] + new, history, current)

    def test_constructor_keeps_handler_and_is_counted_once(self):
        rows = table()
        delta, tasks = migration.classify(rows, migration.expected)
        self.assertEqual(tasks["TOTAL"], Counter({"ORIGINAL": 1, "NATIVE+ORIGINAL": 1}))
        self.assertEqual([(r["tokens"], r["after"], r["handler_ids"]) for r in rows],
                         [(IMPLICIT, "ORIGINAL", ""), (CTOR, "NATIVE+ORIGINAL", "Decimal/00000000")])
        ctor, op = delta
        self.assertEqual((ctor["direct"], ctor["nested"], ctor["native_controls"]), ("0", "630", "428"))
        self.assertEqual((op["direct"], op["nested"], op["native_controls"]), ("630", "0", "0"))
        for invalid in (table()[:1], table() + table()[:1], table() + table()[1:]):
            self.assertRaises(ValueError, migration.classify, invalid, migration.expected)
        for key in ("signature", "handler_ids", "kind", "tokens", "after"):
            invalid = table()
            invalid[1][key] = "wrong"
            self.assertRaises(ValueError, migration.classify, invalid, migration.expected)


if __name__ == "__main__":
    unittest.main()
