"""Synthetic evidence controls only. None of these rows count as VM execution."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import CASES, CORE, HEADER, INPUTS, NULL, classify, expected, typed_rows

FX = ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll")


def output(method, x, tail=()):
    lines = ["load Novel.dll framework=0 status=0", *(f"load {f} framework=1 status=0" for f in FX),
             f"invoke {method}({x})", *tail]
    return ("\n".join(lines) + "\n").encode()


FAILURE = "novel.c:166: api->base.invoke_i32(context, method, &input, 1, &result) == NCR_OK"


class Controls(unittest.TestCase):
    def test_coverage(self):
        self.assertEqual((50, 50), (len(CASES), len(set(CASES))))
        self.assertEqual(sum(expected(m, x) == NULL for m, x in CASES), 8)
        self.assertTrue(all((m, x) in CASES for m in CORE for x in INPUTS))
        self.assertEqual(expected("DefaultCase", 13), "14")
        self.assertEqual(expected("DefaultCase", -9), "-8")
        self.assertEqual(expected("Forward", 0), "0")

    def test_p0_cannot_be_replaced_by_rejection(self):
        call = ("DefaultCase", 13, "14")
        ok = (HEADER + "\nDefaultCase,13,14\n").encode()
        log = output("DefaultCase", 13)
        witness = ("value", "14", "0600000e", "00000000", 13)
        self.assertEqual(classify(*call, 0, ok, log, FX, witness), "match")
        self.assertEqual(classify(*call, 0, ok, log, FX), "mismatch")
        for code, text, err in ((1, ok, log), (None, ok, log), (0, ok + ok, log),
                                (0, ok.replace(b"14", b"13"), log), (0, ok, log.replace(b"invoke", b"")),
                                (0, ok, log.replace(b"framework=1", b"framework=0"))):
            self.assertEqual(classify(*call, code, text, err, FX, witness), "mismatch")

    def test_legal_missing_and_controls_stay_separate(self):
        tail = [FAILURE, "status=8 stage=8 effects=0 token=06000005 il=0000000c file=ffffffff steps=0",
                "Unproven null borrow consumer"]
        witness = ("refused", "0", "06000005", "0000000c", 0)
        for method, x, kind in (("BadResult", 13, "guard"), ("BadResult", 0, "missing"),
                                 ("Forward", 13, "mismatch"), ("DefaultCase", 13, "mismatch")):
            args = (method, x, expected(method, x), 1, HEADER.encode())
            err = output(method, x, tail)
            self.assertEqual(classify(*args, err, FX, witness), kind)
            for field in (b"effects=0", b"steps=0", b"il=0000000c", b"stage=8", b"token=06000005"):
                self.assertEqual(classify(*args, err.replace(field, field + b"1"), FX, witness), "mismatch")

    def test_original_rejections_are_no_longer_accepted(self):
        tail = [FAILURE, "status=8 stage=8 effects=0 token=06000001 il=0000000e file=ffffffff steps=0",
                "Unverified borrowed view"]
        for m in ("Read", "Objects", "Forward"):
            self.assertEqual(classify(m, 13, expected(m, 13), 1, HEADER.encode(), output(m, 13, tail), FX),
                             "mismatch")

    def test_typed_exception_requires_matching_evidence(self):
        err = output("WrongBranch", -9, [
            FAILURE, "status=12 stage=9 effects=1 token=06000006 il=00000018 file=ffffffff steps=7",
            "unhandled managed exception"])
        args = ("WrongBranch", -9, NULL, 1, HEADER.encode())
        witness = (NULL, "0", "06000006", "00000018", 7)
        self.assertEqual(classify(*args, err, FX, witness), "exception")
        for bad in (None, ("Exception", *witness[1:]), (NULL, "1", *witness[2:]), (*witness[:4], 8)):
            self.assertEqual(classify(*args, err, FX, bad), "mismatch")
        for flags in (b"0", b"3", b"5"):
            self.assertEqual(classify(*args, err.replace(b"effects=1", b"effects=" + flags), FX, witness), "mismatch")
        for field in (b"effects=1", b"steps=7", b"il=00000018", b"stage=9", b"token=06000006"):
            self.assertEqual(classify(*args, err.replace(field, field + b"1"), FX, witness), "mismatch")
        with self.assertRaises(ValueError):
            typed_rows([(0, b"", b""), (1, b"", b"")])
        with self.assertRaises(ValueError):
            typed_rows([(0, b"", b"")] * 2)


if __name__ == "__main__":
    unittest.main()
