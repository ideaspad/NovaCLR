"""Check ownership of MSVC x64 V08 fragments without requiring a compiler."""

import unittest

from verify import owned_ranges


class RangeTests(unittest.TestCase):
    def test_contiguous_chain_preserves_neighbor(self):
        a = (100, 110, 1)
        b = (110, 130, 2)
        c = (130, 140, 3)
        d = (140, 150, 4)
        for parent in (a, b):
            with self.subTest(parent=parent):
                self.assertEqual(owned_ranges(1000, [(a, None), (b, a), (c, parent), (d, None)]),
                                 {1100: 1140, 1140: 1150})

    def test_reject_unproven_ownership(self):
        a = (100, 110, 1)
        b = (110, 130, 2)
        for records in (
            [(a, a)],                                  # Self.
            [(a, b), (b, None)],                       # Future.
            [(a, None), (b, (100, 110, 8))],          # Unwind RVA differs.
            [(a, None), ((109, 130, 2), a)],          # Overlap.
            [(a, None), ((111, 130, 2), a)],          # Gap.
            [(a, None), (b, None), ((130, 140, 3), a)],
            [(a, None), ((110, 110, 2), None)],       # Empty.
        ):
            with self.subTest(records=records):
                with self.assertRaises(ValueError):
                    owned_ranges(1000, records)


if __name__ == "__main__":
    unittest.main()
