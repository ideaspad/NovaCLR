"""Ensure one-step projection cannot lose earlier mixed rows or count controls twice."""
from copy import deepcopy
import unittest

from priority_predicate_matrix import HELPERS, MIXED, RETAINED, Matrix, check_sign_control
from priority_wrapped_signs import WrappedMigration
from test_priority_wrapped_predicates import repeat


class MatrixTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixed = Matrix()
        cls.facade = Matrix(True)

    def test_one_step_projection(self):
        declarations = deepcopy(self.fixed.declarations)
        counts = self.fixed.compare(*repeat(self.fixed))
        delta, tasks = self.fixed.classify(list(declarations.values()), counts)
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 17, "ORIGINAL": 11, "NATIVE+ORIGINAL": 2})
        self.assertEqual({key for key, row in declarations.items() if row["before"] == "NATIVE+ORIGINAL"}, MIXED)
        self.assertEqual({key for key, row in declarations.items() if row["after"] == "NATIVE+ORIGINAL"},
                         set(HELPERS))
        self.assertEqual(sum(int(d["direct"]) for d in delta), 70)
        self.assertEqual(sum(int(d["events"]) for d in delta), 197)
        self.assertEqual(sum(int(d["controls"]) for d in delta), 510)
        self.assertEqual(sum(int(d["nested"]) for d in delta), 19)
        nan = next(d for d in delta if d["name"] == "IsNaN")
        self.assertEqual(nan["nested_site"], "0600147E/IL_0001/5 0600147E/IL_0009/4")
        self.assertEqual(nan["events"], "10")

    def test_fixed_and_facade_remain_separate(self):
        for batch, roots, preserved, events in ((self.fixed, 70, 605, 197), (self.facade, 135, 540, 857)):
            data = repeat(batch)
            visits = batch.compare(*data)
            self.assertEqual((visits.total(), len(data[-1])), (675, events))
            self.assertEqual(sum(n for s, n in visits.items() if s.key in batch.controls), preserved)
            self.assertEqual(sum(int(r["direct"]) for r in batch.changes(visits)), roots)
        with self.assertRaises(ValueError):
            self.facade.classify([], self.facade.expected)
        with self.assertRaises(ValueError):
            self.fixed.compare(*repeat(self.facade))

    def test_six_integer_predicates_remain_native(self):
        for kind in ("Half", "NFloat"):
            for name in RETAINED:
                key = f"{kind}.{name}"
                for batch in (self.fixed, self.facade):
                    site = next(s for s in batch.sites if s.key == key)
                    left, right = batch.routes(site)
                    self.assertEqual(left, right)
                    data = repeat(batch)
                    row = batch.declarations[key]
                    data[1][data[1].index(right)] = site.dispatch("20000", row["tokens"])
                    with self.subTest(key=key, facade=batch.facade), self.assertRaises(ValueError):
                        batch.compare(*data)

    def test_mixed_history_and_prior_state(self):
        for key in MIXED | set(HELPERS):
            declarations = deepcopy(self.fixed.declarations)
            declarations[key]["after"] = "NATIVE" if key in MIXED else "NATIVE+ORIGINAL"
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.fixed.classify(list(declarations.values()), self.fixed.expected)

    def test_facade_prior_contains_only_the_existing_sign_chain(self):
        signs = WrappedMigration(True)
        site, = [s for s in signs.sites if s.key == "NFloat" and s.entry == "NativeFloat25Cases::Integers"]
        before, after = signs.routes(site)
        entry = site.dispatch("28", site.raw)
        prior = ([entry, before] * 5, [])
        history = [row for i in range(5) for row in signs.events(site, i)]
        current = ([entry, after] * 5, history)
        check_sign_control(prior, current)
        for invalid in ((prior[0], history), (current[0], history[:-1]),
                        (current[0], history + history[:6]), (current[0], history[::-1])):
            with self.assertRaises(ValueError):
                check_sign_control(prior, invalid)


if __name__ == "__main__":
    unittest.main()
