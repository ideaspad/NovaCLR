"""Negative controls for the TASK-054 floating-point evidence, without rerunning a host.

python -B tests/compat/bcl_audit/test_float_bits.py
"""
import unittest
from unittest.mock import patch

import float_cases
import minmax_cases
import signed_cases
from float_bits import minmax_bits


class FloatBitsTests(unittest.TestCase):
    def test_missing_classes_with_unchanged_inventory(self):
        for module, count in ((float_cases, 57), (signed_cases, 100)):
            self.assertEqual(len(list(module.entries())), count)
            for width, values in module.PATTERNS.items():
                sign = 1 << (width - 1)
                infinity = 0x7F800000 if width == 32 else 0x7FF0000000000000
                quiet = 1 << (22 if width == 32 else 51)
                groups = {
                    "-zero": lambda n: n == sign,
                    "+qNaN": lambda n: infinity + quiet <= n < sign,
                    "-sNaN": lambda n: sign + infinity < n < sign + infinity + quiet,
                }
                for kind, omit in groups.items():
                    with self.subTest(script=module.__name__, width=width, kind=kind):
                        changed = tuple(0x1000 + i if omit(n) else n for i, n in enumerate(values))
                        self.assertEqual(len(set(changed)), len(values))
                        with patch.dict(module.PATTERNS, {width: changed}):
                            with self.assertRaises(ValueError) as error:
                                list(module.entries())
                            self.assertEqual(str(error.exception), f"binary{width} missing {kind}")
            self.assertEqual(len(list(module.entries())), count)

    def test_opposite_operand_is_rejected(self):
        # Each wrong result below is still one of the original operands.
        for key, pair, wrong in (("D_Double_Max", "zZ", 0x8000000000000000),
                                 ("S_Single_Min", "Zz", 0),
                                 ("S_Single_Max", "qp", 0x3FC00000),
                                 ("S_Single_Max", "sp", 0x3FC00000),
                                 ("D_Math_Min", "qQ", 0xFFF8CDEF45670123),
                                 ("D_Math_Max", "Ss", 0x7FF00123456789AB)):
            with self.subTest(method=key, pair=pair):
                name = f"direct_{key}_0_Lo"
                specs = {name: ("direct", key, minmax_cases.PAIRS.index(pair), "Lo")}
                words = {name: [wrong & 0xFFFFFFFF], name[:-2] + "Hi": [wrong >> 32]}
                with self.assertRaisesRegex(ValueError, "wrong Min/Max bits " + name + " " + pair):
                    minmax_cases.bits(None, specs, words)

    def test_disappearing_operand_order(self):
        for pair in ("zZ", "Zz", "qQ", "Qq", "sS", "Ss"):
            changed = tuple("pI" if p == pair else p for p in minmax_cases.PAIRS)
            with self.subTest(pair=pair), patch.object(minmax_cases, "PAIRS", changed):
                with self.assertRaisesRegex(ValueError, "missing Min/Max input pairs"):
                    minmax_cases.bits(None, {}, {})

    def test_bit_order_and_payload(self):
        for width, sign, inf, qnan in ((32, 0x80000000, 0x7F800000, 0x7FC00009),
                                       (64, 0x8000000000000000, 0x7FF0000000000000, 0x7FF8123456789ABC)):
            snan = sign | inf | 1
            ordered = [sign | inf, sign | (inf - 1), sign | 1, sign, 0, 1, inf - 1, inf]
            for i, a in enumerate(ordered):
                for b in ordered[i:]:
                    for left, right in ((a, b), (b, a)):
                        self.assertEqual(minmax_bits(width, "Min", left, right), a)
                        self.assertEqual(minmax_bits(width, "Max", left, right), b)
            for op in ("Min", "Max"):
                for a, b in ((qnan, snan), (snan, qnan)):
                    self.assertEqual(minmax_bits(width, op, a, b), a)
                    self.assertEqual(minmax_bits(width, op, 0, b), b)
                    self.assertEqual(minmax_bits(width, op, a, sign), a)


if __name__ == "__main__":
    unittest.main()
