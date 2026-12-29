"""Controls for direct call site comparison independent of managed declaration totals."""
from collections import Counter
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
from compare_sites import changes, FIELDS


class Changes(unittest.TestCase):
    def setUp(self):
        self.inputs = {"ProbeCases::Run": ("1", "2", "3", "4", "5")}
        self.site = ("ProbeCases::Run", "ProbeCases::Nested", "IL_000A", "28", "f" * 64)
        self.before = self.inputs, Counter({self.site: 2})

    def test_preserve_multiplicity(self):
        names, sites = changes(self.before, (self.inputs, Counter({self.site: 3})))
        self.assertEqual((names, sites), ([], Counter({self.site: 1})))
        with self.assertRaisesRegex(ValueError, "missing prior"):
            changes(self.before, (self.inputs, Counter({self.site: 1})))

    def test_substitution(self):
        for index, label in enumerate(FIELDS):
            altered = list(self.site)
            altered[index] += "_"
            with self.subTest(label=label), self.assertRaisesRegex(ValueError, "missing prior"):
                changes(self.before, (self.inputs, Counter({tuple(altered): 2})))

    def test_removed_or_changed_entry(self):
        for current in ({}, {"ProbeCases::Run": ("1", "1", "3", "4", "5")}):
            with self.assertRaises(ValueError):
                changes(self.before, (current, self.before[1]))

    def test_new_entry(self):
        current = self.inputs | {"ProbeCases::New": tuple("12345")}
        self.assertEqual(changes(self.before, (current, self.before[1])), (["ProbeCases::New"], Counter()))


if __name__ == "__main__":
    unittest.main()
