"""Batch 32 offline rejection tests. Run from the checkout root with Python 3.11+."""
from collections import Counter
import unittest

from priority_integer_bits import MIGRATION, MIXED, NESTED, check_prior, previous_popcounts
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
    return [row.copy() for row in (*MIGRATION.declarations.values(), NESTED)]


def change(lines, marker, source, replacement):
    index = next(i for i, line in enumerate(lines) if marker in line and source in line)
    lines[index] = lines[index].replace(source, replacement)


class IntegerBitsTests(unittest.TestCase):
    def test_exact_operations_and_declaration_counts(self):
        streams = trace()
        counts = MIGRATION.compare(*streams)
        self.assertEqual((len(counts), counts.total(), len(streams[-1])), (23, 115, 665))
        self.assertEqual(Counter(Counter(s.raw for s in counts).values()), {1: 19, 2: 2})
        self.assertEqual(MIGRATION.edges(counts).total(), 185)
        self.assertEqual(MIGRATION.services.total(), 65)
        self.assertEqual(MIGRATION.details_for("06002CFD", counts)["nested"], "25")
        self.assertEqual(MIGRATION.details_for("06002CFD", counts)["services"], "IL_0000/06007841/25")
        rows = table()
        delta, tasks = MIGRATION.classify(rows, counts)
        self.assertEqual(len(delta), 21)
        self.assertEqual(tasks["TASK-026"]["ORIGINAL"], 12)
        self.assertEqual(tasks["TASK-034"]["ORIGINAL"], 10)
        self.assertEqual(rows[-1], NESTED)
        self.assertEqual({r["tokens"] for r in delta if r["before"] == "NATIVE+ORIGINAL"}, MIXED)
        self.assertEqual(sum(int(r["direct"]) for r in delta), 115)
        self.assertEqual(sum(int(r["prior_nested"]) for r in delta), 15)
        mapping = {r["tokens"]: r for r in delta}
        self.assertEqual(mapping["06002CFE"]["nested"], "35")
        self.assertEqual(mapping["06002CFE"]["services"], "IL_0000/06007843/40")
        self.assertEqual(mapping["06002CFF"]["outgoing"], "IL_0002/06002CFE/25")
        self.assertEqual(mapping["06001866"]["outgoing"], "IL_0002/06002D08/5")
        self.assertEqual(mapping["06002A2A"]["outgoing"], "")
        self.assertNotIn("06002CFD", mapping)
        self.assertNotIn("06007843", mapping)

    def test_prior_signatures_and_visit_counts(self):
        prior = list(previous_popcounts()) * 5
        check_prior(prior)
        for bad in (prior[1:], prior + prior[:1], [line.replace(b"06002CFD", b"06002CFE") for line in prior],
                    [line.replace(b"IL_001F", b"IL_0020") for line in prior]):
            with self.assertRaisesRegex(ValueError, "prior nested"):
                check_prior(bad)

    def test_popcount_width_and_capability(self):
        for marker, source, replacement in (
                (b"06007843\tSystem.", b"06007843", b"06007841"),
                (b"06007841\tSystem.", b"service", b"enter"),
                (b"06002D15\tSystem.", b"IL_0013", b"IL_0012"),
                (b"06002D14\tSystem.", b"06002D14", b"06002D15"),
                (b"06002CFF\tIL_0002", b"06002CFE", b"06002CFD"),
                (b"06001866\tIL_0002", b"06002D08", b"06002D0B"),
                (b"06002D08\tIL_0003", b"06002D07", b"06002D06")):
            with self.subTest(marker=marker):
                streams = trace()
                change(streams[-1], marker, source, replacement)
                with self.assertRaisesRegex(ValueError, "tree"):
                    MIGRATION.compare(*streams)

    def test_omitted_capability_and_nested_fallback(self):
        for marker, length in ((b"\tservice", 1), (b"06002D14\tSystem.", 2)):
            streams = trace()
            i = next(i for i, line in enumerate(streams[-1]) if marker in line)
            del streams[-1][i:i + length]
            with self.assertRaisesRegex(ValueError, "tree"):
                MIGRATION.compare(*streams)

    def test_route_width_and_same_native_handler(self):
        # The old UInt64 and BitOperations(UInt64) routes share a handler.
        for side, marker, old, new, failure in (
                (0, b"10057\t0000002C", b"0000002C", b"0000002D", "prior route"),
                (0, b"100E5\t0000300B", b"100E5", b"10057", "prior route"),
                (1, b"20000\t0600289A", b"0600289A", b"06002CFE", "current route"),
                (1, b"20000\t06001865", b"20000", b"10057", "current route")):
            with self.subTest(marker=marker):
                streams = trace()
                change(streams[side], marker, old, new)
                with self.assertRaisesRegex(ValueError, failure):
                    MIGRATION.compare(*streams)

    def test_wrong_order_and_count(self):
        before, after, prior, current = trace()
        with self.assertRaisesRegex(ValueError, "duplicate"):
            MIGRATION.compare(before[:2] + before, after[:2] + after, prior, current + current)
        with self.assertRaisesRegex(ValueError, "missing"):
            MIGRATION.compare(before[:-2], after[:-2], prior, current)
        with self.assertRaisesRegex(ValueError, "extra managed"):
            MIGRATION.compare(before, after, prior, current + current[:2])
        current[:2] = reversed(current[:2])
        with self.assertRaisesRegex(ValueError, "tree"):
            MIGRATION.compare(before, after, prior, current)

    def test_preserves_previous_managed_observations(self):
        before, after, _, current = trace()
        site = Site("06002D08", "Math21Cases::NativeBits", "06001080", "IL_004F", "0A002D8C")
        name = "System.Numerics.BitOperations::RotateLeft"
        route = [site.dispatch("28", site.raw), site.dispatch("20000", site.key, name)]
        root = (site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, site.key, name)
        child = (site.entry, CORE_SHA, site.key, "IL_0003", "06002D07", CORE_SHA, "06002D07", name)
        prior = [physical((*row, outcome)) for row, outcome in
                 ((root, "enter"), (child, "enter"), (child, "return"), (root, "return"))]
        self.assertEqual(MIGRATION.compare(route + before, route + after, prior, prior + current),
                         MIGRATION.expected)
        damaged = prior + current
        damaged[1] = damaged[1].replace(b"06002D07", b"06002D0A")
        with self.assertRaisesRegex(ValueError, "previous managed"):
            MIGRATION.compare(route + before, route + after, prior, damaged)

    def test_ledger_rejects_wrong_signature_origin_or_missing_nested_row(self):
        for token, field, value in (("06002809", "after", "NATIVE"), ("06002CFE", "after", "ORIGINAL"),
                                    ("06002CFD", "after", "UNKNOWN"), ("06002CFD", "signature", "wrong"),
                                    ("06001865", "handler_ids", "NativeInteger/00000029"),
                                    ("06002A2A", "type", "System.IntPtr")):
            with self.subTest(token=token, field=field):
                rows = table()
                next(row for row in rows if row["tokens"] == token)[field] = value
                with self.assertRaisesRegex(ValueError, "declaration"):
                    MIGRATION.classify(rows, MIGRATION.expected)
        for rows in (table()[:-1], table() + [NESTED.copy()], table()[1:], table() + [table()[0]]):
            with self.assertRaisesRegex(ValueError, "declaration"):
                MIGRATION.classify(rows, MIGRATION.expected)


if __name__ == "__main__":
    unittest.main()
