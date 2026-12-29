"""Failure tests for Priority batch 38, independent of runtime captures."""
from collections import Counter
import unittest

from char_predicates import TARGETS, predicate_events
from priority_char_predicates import MIGRATION as migration, STRINGS
from priority_replay import signed


def trace(op, unit):
    site = next(s for s in migration.sites if s.key == TARGETS[op][0])
    return predicate_events(site.entry, (site.caller, site.offset, site.raw), op, unit, signed.IMAGE)


def roots(rows, token):
    return sum(e[6] == token and e[8] == "enter" for e in rows)


def streams():
    left, right, managed = [], [], []
    for site, count in migration.expected.items():
        before, after = migration.routes(site)
        raw = site.dispatch("28", site.raw)
        for index in range(count):
            left.extend((raw, before))
            right.extend((raw, after))
            managed.extend(migration.events(site, index))
    return left, right, [], managed


class Predicates(unittest.TestCase):
    def test_tables(self):
        for op in TARGETS:
            for unit in (0, 0x7F, 0x80, 0xFF, 0x100, 0xD800, 0xDC00, 0xFFFF):
                events = trace(op, unit)
                unicode = unit >= (128 if op == "IsLetter" else 256)
                self.assertEqual(roots(events, "06003389"), int(unicode), (op, unit))
                self.assertEqual(roots(events, "06007BAF"), 4 * int(unicode), (op, unit))
                self.assertEqual(roots(events, "06000E62"), int(op == "IsSeparator" and unit < 256))
                self.assertEqual(roots(events, "06000E36"), int(
                    op in ("IsPunctuation", "IsSymbol") or
                    (op in ("IsLetter", "IsNumber") and unit >= 128) or
                    (op == "IsSeparator" and unit >= 256)))
                self.assertEqual(roots(events, "06000E35"), int(op == "IsNumber" and unit < 128))

    def test_expected(self):
        counts = migration.compare(*streams())
        self.assertEqual(counts.total(), 605)
        self.assertEqual(sum(n for s, n in counts.items() if s.key in migration.controls), 305)
        self.assertEqual(len(migration.changes(counts)), 6)
        self.assertEqual(sum(n for s, n in counts.items() if s.key == STRINGS["IsLetter"]), 55)
        rows = streams()[3]
        self.assertEqual(len(rows), 7953)
        observed = Counter(row.split(b"\t")[8].strip() for row in rows)
        self.assertEqual(observed, {b"enter": 3547, b"return": 3547, b"service": 859})
        edges = migration.edges(counts)
        self.assertEqual(edges.total(), 3247)
        self.assertEqual(edges["06000E38", "IL_001F", "06003389"], 31)
        self.assertEqual(edges["06000E5E", "IL_0015", "06000E35"], 19)
        self.assertEqual(edges["06000E5D", "IL_0004", "06000E36"], 31)
        self.assertEqual(edges["06003389", "IL_0001", "0600338E"], 151)
        self.assertEqual(sum(n for (_, _, token), n in edges.items() if token == "06007BAF"), 604)

    def test_retained_overloads(self):
        table = [row.copy() for row in migration.declarations.values()]
        changes, tasks = migration.classify(table, migration.expected)
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 6, "ORIGINAL": 6})
        current = {row["tokens"]: row for row in table}
        for delta in changes:
            alias = current[delta["string_token"]]
            self.assertEqual(alias["name"], delta["name"])
            self.assertEqual(alias["handler_ids"], delta["prior_handler"])
            self.assertEqual(alias["after"], "NATIVE")
            self.assertEqual(delta["handler_ids"], "")
            self.assertEqual(delta["after"], "ORIGINAL")
            self.assertEqual(delta["direct"], "50")
            self.assertEqual(delta["retained_native"], "55" if delta["name"] == "IsLetter" else "50")

    def test_wrong_branch_order(self):
        left, right, prior, current = streams()
        # Exchange two complete visits at the same call site while preserving
        # each event, all method frequencies and every frame's nesting.
        marker = b"\t06000E38\tSystem.Char::IsLetter\tenter\n"
        starts = [i for i, row in enumerate(current) if row.endswith(marker)]
        a, b = starts[:2]
        c, d = next((i, j) for i, j in zip(starts[1:], starts[2:]) if j - i != b - a)
        wrong = current[:a] + current[c:d] + current[b:c] + current[a:b] + current[d:]
        self.assertEqual(Counter(current), Counter(wrong))
        with self.assertRaisesRegex(ValueError, "tree"):
            migration.compare(left, right, prior, wrong)

    def test_invalid_index_uses_same_memberref(self):
        left, right, prior, current = streams()
        invalid = next(s for s in migration.sites if s.entry == "CharCases::IndexInvalid")
        good = next(s for s in migration.sites if s.key == invalid.key and s != invalid)
        self.assertEqual(invalid.raw, good.raw)
        i = right.index(invalid.dispatch("28", invalid.raw))
        right[i + 1] = migration.routes(good)[1]
        with self.assertRaises(ValueError):
            migration.compare(left, right, prior, current)

    def test_equal_width_wrong_overload(self):
        left, right, prior, current = streams()
        index = next(i for i, row in enumerate(current) if b"\t06000E36\tSystem.Char::IsBetween\t" in row)
        current[index] = current[index].replace(b"06000E36", b"06000E35")
        with self.assertRaises(ValueError):
            migration.compare(left, right, prior, current)

    def test_changed_service(self):
        left, right, prior, current = streams()
        index = next(i for i, row in enumerate(current) if row.endswith(b"\tservice\n"))
        current[index] = current[index].replace(b"service", b"return")
        with self.assertRaises(ValueError):
            migration.compare(left, right, prior, current)

    def test_removed_and_duplicate_sites(self):
        left, right, prior, current = streams()
        for before, after in ((left[2:], right[2:]), (left + left[:2], right + right[:2])):
            with self.assertRaises(ValueError):
                migration.compare(before, after, prior, current)


if __name__ == "__main__":
    unittest.main()
