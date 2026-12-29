"""Synthetic negative controls for the paired Half.Sign migration."""
from collections import Counter
from copy import deepcopy
import unittest

from priority_wrapped_signs import WrappedMigration, declaration, migration, physical, signed


def traces(batch=migration):
    left, right, prior, current = [], [], [], []
    # An unchanged managed entry separates every pair of physically identical
    # references. Both the dispatch and its original event position matter.
    entry = "Math21Cases::DoubleBounds"
    source, offset, raw = "06001082", "IL_013F", "0A002DB5"
    core = signed.CORE_SHA
    edge = [entry, signed.IMAGE, source, offset, raw, core, "06001290", "System.Double::Sign"]
    control = [physical([entry, offset, "28", raw, entry, source]),
               physical(["System.Double::Sign", offset, "20000", "06001290", entry, source])]
    history = [physical(edge + [state]) for state in ("enter", "return")]
    for site, n in batch.expected.items():
        old, new = batch.routes(site)
        for visit in range(n):
            root = site.dispatch("28", site.raw)
            left.extend([root, old])
            right.extend([root, new])
            current.extend(batch.events(site, visit))
        left.extend(control)
        right.extend(control)
        prior.extend(history)
        current.extend(history)
    return left, right, prior, current


class HalfMigrationTests(unittest.TestCase):
    def test_inventory_and_inner_counts(self):
        counts = migration.compare(*traces())
        self.assertEqual(counts.total(), 35)
        self.assertEqual(sum(n for s, n in counts.items() if s.key == "Half"), 10)
        edges = migration.edges(counts)
        self.assertEqual(edges["0600151C", "IL_0001", "06001482"], 10)
        self.assertEqual(edges["0600151C", "IL_0014", "06001489"], 5)
        self.assertEqual(edges["0600151C", "IL_001E", "06001484"], 4)
        self.assertEqual(edges["0600151C", "IL_0008", "06002182"], 5)
        self.assertEqual(sum(int(r["events"]) for r in migration.changes(counts)), 83)
        self.assertEqual(sum(int(r["throws"]) for r in migration.changes(counts)), 5)

    def test_wrong_route_exit_and_memberref(self):
        for target, old, new in ((1, b"\t20001\t", b"\t20000\t"), (1, b"\t20000\t0600151C", b"\t20001\t0600151C"),
                                 (1, b"0A002E1C", b"0A003513"), (0, b"00000181", b"00000184"),
                                 (1, b"00003981", b"00003D81"), (1, b"00000184", b"00000181")):
            streams = traces()
            rows = streams[target]
            i = next(i for i, row in enumerate(rows) if old in row)
            rows[i] = rows[i].replace(old, new)
            with self.assertRaises(ValueError):
                migration.compare(*streams)

    def test_missing_or_duplicate_roots(self):
        for key in migration.declarations:
            for duplicate in (False, True):
                streams = traces()
                site = next(site for site in migration.sites if site.key == key)
                primary = site.dispatch("28", site.raw)
                for stream in streams[:2]:
                    i = stream.index(primary)
                    stream[i:i+2] = stream[i:i+2] * (2 if duplicate else 0)
                with self.assertRaises(ValueError):
                    migration.compare(*streams)

    def test_nested_failures_and_unchanged_history(self):
        for old, new in ((b"06001482", b"06001489"), (b"06001484", b"06001482"),
                         (b"IL_0012", b"IL_0028"), (b"06000CBA", b"06000CB9"),
                         (b"06002182", b"06001F56"), (b"throw", b"return"),
                         (b"unwind", b"return"), (b"06001290", b"0600068A")):
            streams = traces()
            current = streams[3]
            i = next(i for i, row in enumerate(current) if old in row)
            current[i] = current[i].replace(old, new)
            with self.assertRaises(ValueError):
                migration.compare(*streams)
        streams = traces()
        streams[3].insert(0, streams[3].pop())
        with self.assertRaises(ValueError):
            migration.compare(*streams)

    def test_distinct_facade_group(self):
        extra = WrappedMigration(True)
        counts = extra.compare(*traces(extra))
        self.assertEqual(sum(int(r["events"]) for r in extra.changes(counts)), 168)
        with self.assertRaises(ValueError):
            migration.compare(*traces(extra))
        with self.assertRaises(ValueError):
            extra.classify([], counts)

    def test_declaration_controls(self):
        before = [declaration(key) for key in migration.declarations]
        table = deepcopy(before)
        changes, tasks = migration.classify(table, Counter(migration.expected))
        self.assertEqual({r["name"] for r in changes}, {"IsNaN", "IsNegative", "Sign"})
        self.assertEqual(tasks["TOTAL"], {"ORIGINAL": 1, "NATIVE": 1, "NATIVE+ORIGINAL": 2})
        self.assertEqual(next(r for r in table if r["tokens"] == "06007DED"), declaration("NFloat"))
        self.assertEqual(sum(int(r["native_controls"]) for r in changes), 15)
        for key in ("tokens", "type", "after", "handler_ids", "signature", "assembly_identity", "task"):
            for i in range(len(before)):
                bad = deepcopy(before)
                bad[i][key] += "!"
                with self.assertRaises(ValueError):
                    migration.classify(bad, Counter(migration.expected))
        for table in (before[:-1], before + before[:1]):
            with self.assertRaises(ValueError):
                migration.classify(deepcopy(table), Counter(migration.expected))


if __name__ == "__main__":
    unittest.main()
