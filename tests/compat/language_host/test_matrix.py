"""Exercise acceptance policy independently of the compiled client."""

import unittest

from verify import compare


class MatrixTests(unittest.TestCase):
    expected = {"First": ["-3"], "Next": ["9"]}
    baseline = {"First": ["pass"], "Next": ["IL_0001", "unsupported IL opcode"]}
    tokens = {"First": "0x06000001", "Next": "0x0600000A"}
    first = "First\tinvoke\t0\t-3\t\n"
    rejection = ("Next\tinvoke\t5\t\tinvoke: 0x0600000A IL_0001: "
                 "unsupported IL opcode [CSharp14.dll!Language14.Next]\n")

    def check(self, text, strict=False):
        return compare(self.expected, self.baseline, self.tokens, text, strict)

    def test_known_rejection_does_not_count_as_execution(self):
        text = self.first + self.rejection
        _, counts, accepted = self.check(text)
        self.assertTrue(accepted)
        self.assertEqual(counts, {"passed": 1, "known-rejection": 1})
        self.assertFalse(self.check(text, strict=True)[2])
        remapped = text.replace("0600000A", "06000018")
        self.assertFalse(self.check(remapped)[2])
        tokens = dict(self.tokens, Next="0x06000018")
        self.assertTrue(compare(self.expected, self.baseline, tokens, remapped, False)[2])

    def test_new_pass_must_be_correct(self):
        text = self.first + "Next\tinvoke\t0\t9\t\n"
        _, counts, accepted = self.check(text, strict=True)
        self.assertTrue(accepted)
        self.assertEqual(counts["new-pass"], 1)
        self.assertFalse(self.check(text.replace("\t9\t", "\t0\t"))[2])

    def test_changed_first_failure_and_regression(self):
        for old, new in (("IL_0001", "IL_0002"), ("opcode", "state"), (".Next", ".First"),
                         ("\t5\t", "\t6\t"), ("\t5\t\t", "\t5\t9\t"),
                         ("\tinvoke\t", "\tresolve\t"), ("0600000A", "06000000")):
            with self.subTest(change=(old, new)):
                self.assertFalse(self.check(self.first + self.rejection.replace(old, new))[2])
        regressed = self.rejection.replace("Next", "First")
        self.assertFalse(self.check(regressed + self.rejection)[2])
        self.assertFalse(self.check(self.first.replace("-3", "-2") + self.rejection)[2])

    def test_no_partial_or_duplicate_evidence(self):
        for text in ("", self.first, self.first * 2, self.rejection + self.first,
                     self.first + self.rejection + "More\tinvoke\t0\t1\t\n"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                self.check(text)


if __name__ == "__main__":
    unittest.main()
