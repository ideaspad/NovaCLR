"""Reject incorrect classifications, routes and altered nested event trees."""
from copy import deepcopy
import unittest

from priority_wrapped_predicates import MIXED, Predicates


def repeat(batch):
    old, new, current = [], [], []
    for site in batch.sites:
        prior, target = batch.routes(site)
        for i in range(batch.expected[site]):
            direct = site.dispatch("28", site.raw)
            old.extend((direct, prior))
            new.extend((direct, target))
            current.extend(batch.events(site, i))
    return old, new, [], current


class PredicateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixed = Predicates()
        cls.facade = Predicates(True)

    def test_fixed_and_extra_are_distinct(self):
        for batch, total, changes in ((self.fixed, 120, 9), (self.facade, 780, 20)):
            streams = repeat(batch)
            counts = batch.compare(*streams)
            self.assertEqual(len(streams[-1]), total)
            self.assertEqual(len(batch.changes(counts)), changes)
            self.assertEqual(counts.total(), 135)
        with self.assertRaises(ValueError):
            self.fixed.compare(*repeat(self.facade))
        with self.assertRaises(ValueError):
            self.facade.classify([], self.facade.expected)

    def test_mixed_and_native_transitions(self):
        table = list(deepcopy(self.fixed.declarations).values())
        before = deepcopy(table)
        changes, tasks = self.fixed.classify(table, self.fixed.expected)
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 13, "ORIGINAL": 9})
        self.assertEqual(sum(int(row["direct"]) for row in changes), 60)
        self.assertEqual(sum(int(row["events"]) for row in changes), 120)
        for current, prior, key in zip(table, before, self.fixed.declarations, strict=True):
            self.assertEqual(current["before"], "NATIVE+ORIGINAL" if key in MIXED else "NATIVE")
            if key in self.fixed.controls:
                self.assertEqual(current, prior)
            else:
                self.assertEqual((current["after"], current["handler_ids"]), ("ORIGINAL", ""))

    def test_mismatched_prior(self):
        for key in MIXED | {"Half.IsFinite", "NFloat.IsFinite", "Half.IsPow2"}:
            for column in ("after", "handler_ids", "tokens", "assembly_identity", "signature", "task"):
                source = deepcopy(self.fixed.declarations)
                row = source[key]
                row[column] = ("NATIVE" if key in MIXED else "NATIVE+ORIGINAL") if column == "after" else "wrong"
                with self.subTest(key=key, column=column), self.assertRaises(ValueError):
                    self.fixed.classify(list(source.values()), self.fixed.expected)

    def test_missing_duplicate_and_misrouted_dispatch(self):
        streams = repeat(self.fixed)
        for delta in (-2, 2):
            left, right, prior, current = streams
            values = [items[:delta] if delta < 0 else items + items[:delta] for items in (left, right)]
            with self.assertRaises(ValueError):
                self.fixed.compare(*values, prior, current)
        for index in (0, 1):
            data = repeat(self.fixed)
            data[index][1] = data[1 - index][1]
            with self.assertRaises(ValueError):
                self.fixed.compare(*data)

    def test_distinct_nested_edges(self):
        for label in (b"::IsNegative\tenter", b"::DoubleToInt64Bits\treturn", b"::BitCast\tservice",
                      b"::IsPow2\tenter", b"::PopCount\treturn", b"::get_IsSupported\tservice"):
            streams = repeat(self.facade)
            index = next(i for i, row in enumerate(streams[-1]) if label in row and b"NativeFloat" in row)
            streams[-1].pop(index)
            with self.subTest(label=label), self.assertRaises(ValueError):
                self.facade.compare(*streams)


if __name__ == "__main__":
    unittest.main()
