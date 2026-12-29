"""Guard the complete case ladder, compiler evidence and C11 result classification."""

import unittest

from reference import FEATURES, check_lowering, expected, inspect_report
from verify import compare


GOOD = ("First\tinvoke\t0\t-19\t\n"
        "Second\tinvoke\t0\t22\t\n"
        "MissingHistory\tresolve\t4\t\tresolve: no unique match for the complete signature\n")


def accepted(text):
    return compare({"First": -19, "Second": 22}, {"First": 0x6000001, "Second": 0x6000002}, text)[3]


class HistoryChecks(unittest.TestCase):
    def test_coverage(self):
        self.assertEqual(list(FEATURES), ["7.3", "8.0", "9.0", "10.0", "11.0", "12.0", "13.0", "14.0"])
        previous = {}
        for version, count in zip(FEATURES, (6, 8, 11, 13, 15, 17, 19, 21), strict=True):
            entries = expected(version)
            self.assertEqual(len(entries), count)
            self.assertLess(previous.items(), entries.items())
            previous = entries

    def test_method_group(self):
        target = {"opcode": "ldftn", "target": "Int32 Adjust(Int32)"}
        calls = [target, {"opcode": "newobj"}, {"opcode": "callvirt"}]
        group = {"type": "Language14", "method": "Int32 ConvertGroup(Int32)", "references": calls}
        report = {"methods": [group]}
        check_lowering(report, "10.0")
        with self.assertRaises(ValueError):
            check_lowering(report, "11.0")
        calls.insert(0, {"opcode": "ldsfld", "token": 0x4000001})
        calls.insert(3, {"opcode": "stsfld", "token": 0x4000001})
        check_lowering(report, "11.0")
        calls[3]["token"] += 1
        with self.assertRaises(ValueError):
            check_lowering(report, "11.0")

    def test_identity(self):
        report = {"assembly": "History, Version=0.0.0.0", "runtime": ".NET 10.0.14",
                  "sha256": "ABC", "results": expected("7.3")}
        report["methods"] = [
            {"type": "Language14", "method": f"Int32 {name}()", "token": 0x06000001 + i, "il": "2A"}
            for i, name in enumerate(report["results"])
        ]
        inspect_report(report, "abc", "7.3")
        with self.assertRaises(ValueError):
            inspect_report(report, "def", "7.3")
        report["methods"][1]["token"] -= 1
        with self.assertRaises(ValueError):
            inspect_report(report, "abc", "7.3")

    def test_wrong_result_or_rejection(self):
        self.assertTrue(accepted(GOOD))
        for bad in (GOOD.replace("-19", "19"), GOOD.replace("22\t", "22\tunexpected"),
                    GOOD.replace("invoke\t0\t22\t", "invoke\t5\t\tunsupported"),
                    GOOD.replace("resolve\t4", "resolve\t5"),
                    GOOD.replace("resolve\t4\t\t", "resolve\t4\t0\t")):
            self.assertFalse(accepted(bad))

    def test_incomplete_or_extra_output(self):
        first, second, missing = GOOD.splitlines(keepends=True)
        for bad in (first + second, second + missing, second + first + missing, first + GOOD):
            with self.assertRaises(ValueError):
                accepted(bad)


if __name__ == "__main__":
    unittest.main()
