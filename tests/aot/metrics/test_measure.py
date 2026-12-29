"""python -B tests/aot/metrics/test_measure.py"""

import unittest

import measure


class DiagnosticTests(unittest.TestCase):
    def test_schedule_is_paired(self):
        grouped = list(measure.schedule())
        self.assertEqual(len(grouped), 35)
        for group in range(1, 8):
            self.assertCountEqual([name for i, name in grouped if i == group], measure.ROUTES)

    def test_parse_excludes_warmups_and_checks_every_checksum(self):
        # 3 * sum(range(65536)) / 2 - 32768 / 2 + 65536
        samples = [f"sample {i} 3221225472" for i in range(1, 17)]
        raw = ["trace III 3 0 2 0", *samples]
        self.assertEqual(measure.parse("III", iter(raw)), list(range(6, 17)))
        for index in (1, 16):
            corrupt = raw.copy()
            corrupt[index] = "sample 1 0"
            with self.assertRaises(ValueError):
                measure.parse("III", iter(corrupt))

    def test_reject_wrong_actual_backend_or_fallback_reason(self):
        for route, trace in [("AAA", "trace AAA 3 5 2 0"),
                             ("AIA", "trace AIA 3 5 2 1"),
                             ("missing", "trace missing 3 5 2 0")]:
            with self.assertRaises(ValueError):
                measure.parse(route, iter([trace]))


if __name__ == "__main__":
    unittest.main()
