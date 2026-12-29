"""Check that field, exception, and control evidence cannot be interchanged."""
import unittest

import verify


class ProbeTests(unittest.TestCase):
    def setUp(self):
        self.row = "\t".join(("Read000", "06000001", "7E0200000A26022A",
                              ",".join([verify.EXCEPTION] * 5), "1,0,-2,-2147483647,2147483646"))

    def test_field_and_control_traces(self):
        for mode, op in verify.MODES.items():
            name = mode + "000"
            row = self.row.replace("7E02", f"{op:02X}02")
            cases, trace, passed = verify.vectors(name, op, 1, [row])
            self.assertEqual(len(cases.splitlines()), 2)
            self.assertEqual(len(trace), 10 if mode == "Handle" else 15)
            self.assertEqual(sum("::Control\t" in line for line in trace), 5)
            self.assertEqual(passed[-1], "NovaCLR priority methods=2 rows=10 exceptions=0")

    def test_reject_inconsistent_evidence(self):
        for before, after in (("Read000", "Read001"), ("06000001", "06000002"),
                              ("7E02", "7F02"), ("7E02", "7E01"), ("26022A", "26002A"),
                              (verify.EXCEPTION, "System.MissingMemberException"), ("1,0,-2", "0,1,-1")):
            with self.subTest(before=before, after=after):
                with self.assertRaises(ValueError):
                    verify.vectors("Load000", 0x7E, 1, [self.row.replace(before, after, 1)])
        with self.assertRaises(ValueError):
            verify.vectors("Load000", 0x7E, 1, [])


if __name__ == "__main__":
    unittest.main()

