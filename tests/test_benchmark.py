"""Replay fixed evidence and test rejection paths without measuring host speed."""
import copy
from pathlib import Path
import sys
import unittest

from jsonschema import ValidationError

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import benchmark as bench

DATA = ROOT / "docs/evidence/benchmark-20261217"


class BenchmarkTests(unittest.TestCase):
    def setUp(self):
        self.a = bench.load(DATA / "reference-a.json")
        self.b = bench.load(DATA / "reference-b.json")

    def test_replay(self):
        self.assertEqual(len(bench.compare(self.a, self.b)), 5)
        self.assertEqual(bench.oracle()["BM-005"], -1127588280)

    def test_warmup_exclusion(self):
        other = copy.deepcopy(self.a)
        for p in other["processes"]:
            p["samples"][0]["ticks"] *= 1000
        self.assertEqual(bench.summary(self.a), bench.summary(other))

    def test_bad_checksum_even_in_warmup(self):
        self.b["processes"][0]["samples"][0]["checksum"] += 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            bench.summary(self.b)

    def test_missing_process(self):
        self.b["processes"].pop()
        with self.assertRaisesRegex(ValueError, "incomplete"):
            bench.summary(self.b)

    def test_negative_clock(self):
        self.b["processes"][0]["samples"][6]["ticks"] = -1
        with self.assertRaises(ValidationError):
            bench.summary(self.b)

    def test_wrong_runtime(self):
        self.b["runtime"] = "novaclr"
        with self.assertRaises(ValidationError):
            bench.summary(self.b)

    def test_mismatch(self):
        for key in ("host_label", "sdk", "dll_sha256", "runner_sha256"):
            altered = copy.deepcopy(self.b)
            altered[key] = "a" * 64
            with self.assertRaisesRegex(ValueError, "incomparable"):
                bench.compare(self.a, altered)

    def test_duplicate(self):
        with self.assertRaisesRegex(ValueError, "same series"):
            bench.compare(self.a, self.a)

    def test_time_regression(self):
        for p in self.b["processes"]:
            if p["case_id"] == "BM-001":
                for s in p["samples"]:
                    s["ticks"] *= 2
        self.assertEqual(bench.compare(self.a, self.b)["BM-001"][1], "REVIEW")

    def test_alloc_regression(self):
        self.b["processes"][0]["samples"][-1]["bytes"] += 200
        case = self.b["processes"][0]["case_id"]
        self.assertEqual(bench.compare(self.a, self.b)[case][1], "REVIEW")

    def test_noise_overrides_time(self):
        for p in self.b["processes"]:
            if p["case_id"] == "BM-003":
                for s in p["samples"]:
                    s["ticks"] *= p["round"]
        self.assertEqual(bench.compare(self.a, self.b)["BM-003"][1], "REMEASURE")

    def test_short_batch(self):
        self.b["processes"][0]["samples"][-1]["ticks"] = 1
        case = self.b["processes"][0]["case_id"]
        self.assertEqual(bench.compare(self.a, self.b)[case][1], "REMEASURE")


if __name__ == "__main__":
    unittest.main()
