"""Run with python -B test_variants.py. No runtime or build required."""

import unittest

from reference import transform
from verify import compare, lost_coverage


class VariantChecks(unittest.TestCase):
    def setUp(self):
        self.entries = {"PartialConstructor": ("Branch13", 0x06000004, -11)}
        self.baseline = {"PartialConstructor": ["IL_0001", "unsupported IL opcode"]}
        self.old = "PartialConstructor\tresolve\t4\t\tresolve: missing method\n"
        self.refusal = ("Branch13\tinvoke\t5\t\tinvoke: 0x06000004 IL_0002: unsupported IL opcode "
                        "[CSharp14.dll!Language14.Branch13]\n")

    def accepted(self, raw, strict=False):
        return compare("Release", "combined", self.entries, raw, self.baseline, strict)[2]

    def test_changed_value_and_old_name(self):
        success = "Branch13\tinvoke\t0\t-11\t\n"
        self.assertTrue(self.accepted(success + self.old, True))
        self.assertFalse(self.accepted(success.replace("-11", "13") + self.old))
        with self.assertRaises(ValueError):
            self.accepted(success + self.old.replace("\t4\t", "\t0\t"))
        with self.assertRaises(ValueError):
            self.accepted(success)

    def test_rejection_must_match_this_token_and_position(self):
        self.assertTrue(self.accepted(self.refusal + self.old))
        self.assertFalse(self.accepted(self.refusal + self.old, True))
        for source, other in (("IL_0002", "IL_0001"), ("06000004", "06000007"),
                              ("Language14.Branch13", "Language14.PartialConstructor")):
            self.assertFalse(self.accepted(self.refusal.replace(source, other) + self.old))

    def test_missing_or_ambiguous_edit_anchor(self):
        for text in ("different", "same same"):
            with self.assertRaises(ValueError):
                transform(text, [("same", "new")], False)

    def test_original_new_pass_cannot_mask_renamed_failure(self):
        actual = {("Debug", "original"): {"FieldProperty"}, ("Debug", "renamed"): set(),
                  ("Release", "original"): set(), ("Release", "changed"): set()}
        self.assertEqual(lost_coverage(actual), {"Debug/renamed": ["FieldProperty"]})


if __name__ == "__main__":
    unittest.main()
