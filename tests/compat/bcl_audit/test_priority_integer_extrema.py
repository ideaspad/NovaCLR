"""Focused rejection tests for the batch 28 replay. Run from the checkout root."""

from collections import Counter
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from priority_integer_extrema import AUDIT, INDEX, MANAGED, MIGRATION, SIGN32
from priority_replay import CORE_SHA, TABLES, Site, digest, ledger, physical, signed


def trace():
    left, right, current = [], [], []
    for site, count in MIGRATION.expected.items():
        call = site.dispatch("28", site.raw)
        old, new = MIGRATION.routes(site)
        for visit in range(count):
            left.extend((call, old))
            right.extend((call, new))
            current.extend(MIGRATION.events(site, visit))
    return left, right, [], current


def index():
    return [row.copy() for row in (*MIGRATION.declarations.values(), SIGN32)]


def replace(lines, marker, old, new):
    where = next(i for i, line in enumerate(lines) if marker in line and old in line)
    lines[where] = lines[where].replace(old, new)


class IntegerExtremaTest(unittest.TestCase):
    def test_evidence(self):
        counts = MIGRATION.compare(*trace())
        self.assertEqual((len(counts), counts.total()), (54, 270))
        self.assertEqual(Counter(n for n in Counter(site.raw for site in counts).values()), {1: 44, 2: 5})
        edges = MIGRATION.edges(counts)
        self.assertEqual((len(edges), edges.total()), (24, 135))
        self.assertEqual(edges["0600068F", "IL_0001", "0600068C"], 15)
        self.assertEqual(edges["0600068B", "IL_0001", "0600068C"], 10)
        self.assertEqual(edges["06001887", "IL_0002", "06000669"], 5)
        table = index()
        delta, tasks = MIGRATION.classify(table, counts)
        self.assertEqual(len(delta), 49)
        self.assertEqual(tasks["TASK-026"]["ORIGINAL"], 6)
        self.assertEqual(tasks["TASK-034"]["ORIGINAL"], 44)
        self.assertEqual(table[-1], SIGN32)
        self.assertEqual(len({row["prior_handler"] for row in delta}), 32)
        self.assertEqual(sum(int(row["direct"]) for row in delta), 270)
        by_token = {row["tokens"]: row for row in delta}
        self.assertEqual(by_token["0600068F"]["outgoing"], "IL_0001/0600068C/15")
        self.assertEqual(by_token["06002A17"]["outgoing"], "")
        self.assertNotIn("0600068C", by_token)

    def test_wrong_destination_in_expected_tree(self):
        # An internally balanced trace for a different overload is invalid
        # even when an incorrect fixture would generate the same bytes.
        for parent, offset, child, name in (
                ("06001D49", "IL_0002", "06000663", "Max"),
                ("06001887", "IL_0002", "06000677", "Min"),
                ("0600068B", "IL_0001", "0600068F", "Sign")):
            site = next(s for s in MIGRATION.sites if s.key == parent)
            faulty = [(parent, offset, child, "System.Math::" + name)]
            with self.subTest(token=parent), patch("priority_integer_extrema.children", return_value=faulty):
                with self.assertRaisesRegex(ValueError, "wrong Math overload|wrong narrow Sign"):
                    list(MIGRATION.events(site, 0))

    def test_wrong_module_and_return(self):
        for field in (1, 5, 8):
            with self.subTest(field=field):
                streams = trace()
                events = streams[3]
                i = next(i for i, row in enumerate(events) if b"0600068F\tIL_0001\t0600068C" in row
                         and row.endswith(b"\treturn\n"))
                parts = events[i].split(b"\t")
                parts[field] = b"unwind\n" if field == 8 else signed.IMAGE.encode()
                events[i] = b"\t".join(parts)
                with self.assertRaisesRegex(ValueError, "tree"):
                    MIGRATION.compare(*streams)

    def test_repeated_memberref_cannot_exchange_managed_roots(self):
        streams = trace()
        events = streams[3]
        first = [i for i, row in enumerate(events) if b"0A000842" in row and row.endswith(b"\tenter\n")]
        a, b = first[0], first[-1]
        self.assertNotEqual(events[a], events[b])
        events[a:a + 2], events[b:b + 2] = events[b:b + 2], events[a:a + 2]
        with self.assertRaisesRegex(ValueError, "tree"):
            MIGRATION.compare(*streams)

    def test_wrong_pointer_handler(self):
        for old, new in ((b"10057", b"100E5"), (b"00000006", b"00000007")):
            with self.subTest(field=old):
                streams = trace()
                replace(streams[0], b"10057\t00000006", old, new)
                with self.assertRaisesRegex(ValueError, "prior route"):
                    MIGRATION.compare(*streams)

    def test_same_handler_different_declaration(self):
        streams = trace()
        # Math.Max(SByte,SByte) and SByte.Max share MathScalar/00000304.
        replace(streams[1], b"\t20000\t06001D49", b"06001D49", b"0600066A")
        with self.assertRaisesRegex(ValueError, "current route"):
            MIGRATION.compare(*streams)

    def test_child_identity_and_order(self):
        for old, new in ((b"IL_0001", b"IL_0002"), (b"0600068B", b"0600068F"),
                         (b"0600068C", b"0600068D"), (b"enter", b"return")):
            with self.subTest(field=old):
                streams = trace()
                replace(streams[3], b"0600068B\tIL_0001\t0600068C", old, new)
                with self.assertRaisesRegex(ValueError, "tree"):
                    MIGRATION.compare(*streams)

    def test_missing_nested_pair(self):
        left, right, prior, current = trace()
        i = next(i for i, row in enumerate(current) if b"06001D4D\tIL_0001\t0600068F" in row)
        del current[i + 1:i + 3]
        with self.assertRaisesRegex(ValueError, "tree"):
            MIGRATION.compare(left, right, prior, current)

    def test_missing_repeated_call(self):
        streams = trace()
        i = next(i for i, line in enumerate(streams[0]) if b"0A000842" in line)
        for calls in streams[:2]:
            del calls[i:i + 2]
        j = next(j for j, line in enumerate(streams[3]) if b"0A000842" in line)
        del streams[3][j:j + 2]
        with self.assertRaisesRegex(ValueError, "missing"):
            MIGRATION.compare(*streams)

    def test_duplicate_visit(self):
        left, right, prior, current = trace()
        with self.assertRaisesRegex(ValueError, "duplicate"):
            MIGRATION.compare(left[:2] + left, right[:2] + right, prior, current + current)

    def test_extra_managed_root(self):
        left, right, prior, current = trace()
        with self.assertRaisesRegex(ValueError, "extra managed"):
            MIGRATION.compare(left, right, prior, current + current[:2])

    def test_existing_int32_subtree(self):
        # The legacy Int32 implementation reports the child return first.
        # It belongs to neither the changed calls nor the new nested events.
        left, right, _, current = trace()
        site = Site("060016A7", "Numeric23Cases::CompareInt32", "0600135B", "IL_0022", "0A00379C")
        routes = [site.dispatch("28", site.raw), site.dispatch("20000", site.key, "System.Int32::Max")]
        prior = [physical((site.entry, CORE_SHA, site.key, "IL_0002", "06000667", CORE_SHA,
                           "06000667", "System.Math::Max")),
                 physical((site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA,
                           site.key, "System.Int32::Max"))]
        self.assertEqual(MIGRATION.compare(routes + left, routes + right, prior, prior + current),
                         MIGRATION.expected)
        changed = prior + current
        changed[0] = changed[0].replace(b"06000667", b"06000668")
        with self.assertRaisesRegex(ValueError, "previous managed"):
            MIGRATION.compare(routes + left, routes + right, prior, changed)

    def test_generic_int32_calls_are_outside_the_direct_migration(self):
        # The two constrained INumber<int> calls failed in the first full
        # capture. Preserve the existing dispatch for both on replay.
        left, right, prior, current = trace()
        for method, caller, offset, operation in (("Positive", "060013C5", "IL_0025", "0000004D"),
                                                  ("Range", "060013C1", "IL_001E", "0000004A")):
            entry = "NumericWide32Cases::Generic" + method
            route = physical(("NumericWide32Cases::" + method, offset, "10119", operation, entry, caller))
            self.assertEqual(MIGRATION.compare([route] + left, [route] + right, prior, current),
                             MIGRATION.expected)
            with self.assertRaisesRegex(ValueError, "unrelated dispatch"):
                MIGRATION.compare([route] + left, [route.replace(b"10119", b"20000")] + right, prior, current)

    def test_unsigned_sign_must_remain_leaf(self):
        left, right, prior, current = trace()
        i = next(i for i, row in enumerate(current) if b"06002A17\tSystem.UIntPtr::Sign" in row)
        j = next(j for j, row in enumerate(current) if b"0600188B\tIL_0001\t0600068E" in row)
        current[i + 1:i + 1] = [row.replace(b"0600188B", b"06002A17") for row in current[j:j + 2]]
        with self.assertRaisesRegex(ValueError, "tree"):
            MIGRATION.compare(left, right, prior, current)

    def test_ledger_identity(self):
        for field, value in (("signature", "cc=00"), ("after", "ORIGINAL"), ("handler_ids", ""),
                             ("module", "System.Runtime"), ("type", "System.Int32")):
            with self.subTest(field=field):
                table = index()
                table[0][field] = value
                with self.assertRaisesRegex(ValueError, "declaration"):
                    MIGRATION.classify(table, MIGRATION.expected)
        for mutation in ("duplicate", "missing", "sign32"):
            with self.subTest(mutation=mutation):
                table = index()
                if mutation == "duplicate":
                    table.append(table[0].copy())
                elif mutation == "missing":
                    table.pop(0)
                else:
                    table[-1]["after"] = "NATIVE"
                with self.assertRaisesRegex(ValueError, "declaration"):
                    MIGRATION.classify(table, MIGRATION.expected)

    def test_baseline_and_archive_integrity(self):
        for sha in (AUDIT, MANAGED, INDEX):
            self.assertRegex(sha, r"^[0-9a-f]{64}$")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source, out = root / "index.csv", root / "archive"
            out.mkdir()
            table = index()
            ledger.write(source, list(table[0]), table)
            MIGRATION.project(source, MIGRATION.expected, out)
            outputs = {name: digest(out / name) for name in TABLES}
            MIGRATION.verify(out, outputs)
            for name in (*TABLES, "outputs.sha256"):
                path = out / name
                original = path.read_bytes()
                path.write_bytes(original + b"\n")
                with self.subTest(name=name), self.assertRaises(ValueError):
                    MIGRATION.verify(out, outputs)
                path.write_bytes(original)
            (out / "declarations.csv").unlink()
            MIGRATION.verify(out, outputs)


if __name__ == "__main__":
    unittest.main()
