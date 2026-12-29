"""Offline tests for the power and magnitude Priority replay."""
import unittest

from priority_integer_power import MIGRATION, MIXED, UNCHANGED, check_prior, previous_frames
from priority_replay import CORE_SHA, Site, physical, signed


def trace():
    old, new, managed = [], [], []
    for site, count in MIGRATION.expected.items():
        call = site.dispatch("28", site.raw)
        before, after = MIGRATION.routes(site)
        for visit in range(count):
            old.extend((call, before))
            new.extend((call, after))
            managed.extend(MIGRATION.events(site, visit))
    return old, new, [], managed


def table():
    return [row.copy() for row in (*MIGRATION.declarations.values(), *UNCHANGED.values())]


def change(lines, marker, source, replacement):
    index = next(i for i, line in enumerate(lines) if marker in line and source in line)
    lines[index] = lines[index].replace(source, replacement)


class IntegerPowerTests(unittest.TestCase):
    def test_fixed_roots_and_nested_calls(self):
        streams = trace()
        counts = MIGRATION.compare(*streams)
        self.assertEqual((len(counts), counts.total(), len(streams[-1])), (9, 45, 118))
        self.assertEqual(MIGRATION.edges(counts).total(), 14)
        rows = table()
        changes, tasks = MIGRATION.classify(rows, counts)
        self.assertEqual(len(changes), 9)
        self.assertEqual(tasks["TASK-026"]["ORIGINAL"], 5)
        self.assertEqual(tasks["TASK-034"]["ORIGINAL"], 6)
        self.assertEqual(rows[-2:], list(UNCHANGED.values()))
        self.assertEqual({r["tokens"] for r in changes if r["before"] == "NATIVE+ORIGINAL"}, MIXED)
        self.assertEqual(sum(int(r["direct"]) for r in changes), 45)
        self.assertEqual(sum(int(r["prior_nested"]) for r in changes), 25)
        self.assertEqual(sum(int(r["nested"]) for r in changes), 10)
        mapping = {r["tokens"]: r for r in changes}
        self.assertEqual(mapping["06002CEC"]["prior_nested"], "15")
        self.assertEqual(mapping["06002CF1"]["incoming"], "060029FC/IL_0001/5")
        self.assertEqual(mapping["06001870"]["outgoing"], "IL_0001/06002CF0/5")
        self.assertEqual(mapping["060018A4"]["outgoing"], "IL_002D/0600189B/2")
        self.assertEqual(mapping["060018A6"]["outgoing"], "IL_002D/0600189B/2")
        self.assertFalse(mapping.keys() & UNCHANGED.keys())

    def test_prior_signed_and_unsigned_wrappers(self):
        prior = list(previous_frames()) * 5
        check_prior(prior)
        for bad in (prior[1:], prior + prior[:1], [line.replace(b"06002CEC", b"06002CED") for line in prior],
                    [line.replace(b"IL_0001", b"IL_0002") for line in prior]):
            with self.assertRaisesRegex(ValueError, "prior BitOperations"):
                check_prior(bad)

    def test_wrong_dispatch_route(self):
        for side, marker, old, new, failure in (
                (0, b"100E5\t00002F0A", b"00002F0A", b"00002F0B", "prior route"),
                (0, b"10057\t00000016", b"10057", b"100E5", "prior route"),
                (1, b"20000\t06002CF0", b"06002CF0", b"06002CEE", "current route"),
                (1, b"20000\t060018A6", b"20000", b"10057", "current route")):
            streams = trace()
            change(streams[side], marker, old, new)
            with self.assertRaisesRegex(ValueError, failure):
                MIGRATION.compare(*streams)

    def test_wrong_member_offset_or_outcome(self):
        for marker, old, new in (
                (b"060029FC\tIL_0001", b"06002CF1", b"06002CF0"),
                (b"06001870\tIL_0001", b"06002CF0", b"06002CEE"),
                (b"060018A4\tIL_002D", b"0600189B", b"0600189F"),
                (b"060018A6\tIL_002D", b"IL_002D", b"IL_002C"),
                (b"060018A6\tIL_002D", b"enter", b"service")):
            streams = trace()
            change(streams[-1], marker, old, new)
            with self.assertRaisesRegex(ValueError, "tree"):
                MIGRATION.compare(*streams)

    def test_tie_visit_cannot_move_between_inputs(self):
        # Preserve the number of child frames and change which input observes
        # a tie, moving the second visit's child to the first visit.
        for root in (b"060018A4", b"060018A6"):
            streams = trace()
            rows = streams[-1]
            offset = next(i for i, line in enumerate(rows) if root + b"\tIL_002D" in line)
            child = rows[offset:offset + 2]
            del rows[offset:offset + 2]
            rows[offset - 2:offset - 2] = child
            with self.assertRaisesRegex(ValueError, "tree"):
                MIGRATION.compare(*streams)

    def test_missing_or_duplicate_visit(self):
        before, after, prior, current = trace()
        # Use a leaf to keep the duplicated trace well formed.
        leaf = next(s for s in MIGRATION.sites if s.key == "06002CEC")
        call = leaf.dispatch("28", leaf.raw)
        old, new = MIGRATION.routes(leaf)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            MIGRATION.compare(before + [call, old], after + [call, new], prior, current)
        with self.assertRaisesRegex(ValueError, "missing"):
            MIGRATION.compare(before[:-2], after[:-2], prior, current)
        with self.assertRaisesRegex(ValueError, "extra managed"):
            MIGRATION.compare(before, after, prior, current + current[:2])

    def test_previous_managed_observation_preserved(self):
        before, after, _, current = trace()
        site = Site("0600189B", "NativeIntegerCases::SignedFlags", "06001291", "IL_000A", "0A0035BD")
        name = "System.IntPtr::IsNegative"
        route = [site.dispatch("28", site.raw), site.dispatch("20000", site.key, name)]
        frame = (site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, site.key, name)
        prior = [physical((*frame, outcome)) for outcome in ("enter", "return")]
        self.assertEqual(MIGRATION.compare(route + before, route + after, prior, prior + current),
                         MIGRATION.expected)
        damaged = prior + current
        damaged[0] = damaged[0].replace(b"0600189B", b"0600189F")
        with self.assertRaisesRegex(ValueError, "previous managed"):
            MIGRATION.compare(route + before, route + after, prior, damaged)

    def test_reject_wrong_or_duplicate_declaration(self):
        for token, field, value in (("06002CEC", "after", "NATIVE"), ("06002CEF", "after", "ORIGINAL"),
                                    ("06002CED", "after", "UNKNOWN"), ("0600189B", "signature", "wrong"),
                                    ("06001870", "handler_ids", "NativeInteger/00000017"),
                                    ("060018A4", "type", "System.UIntPtr")):
            rows = table()
            next(row for row in rows if row["tokens"] == token)[field] = value
            with self.assertRaisesRegex(ValueError, "declaration"):
                MIGRATION.classify(rows, MIGRATION.expected)
        for rows in (table()[:-1], table() + [table()[-1]], table()[1:], table() + [table()[0]]):
            with self.assertRaisesRegex(ValueError, "declaration"):
                MIGRATION.classify(rows, MIGRATION.expected)


if __name__ == "__main__":
    unittest.main()
