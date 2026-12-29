"""Small adversarial controls for the reviewed .NET 10.0.14 Decimal call paths."""
from collections import Counter
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from returns import reconcile_linked

PRIORITY, RUNTIME = "a" * 64, "b" * 64
CORE = "System.Private.CoreLib"
VALUE = f"valuetype [{CORE}]System.Decimal"
MATH, ABS, COPY, CTOR = "06000636", "06000420", "06000417", "06000398"
UNARY = f"cc=00 arity=0 required=1 ({VALUE})->{VALUE}"
METHODS = {
    MATH: ("System.Math", "Abs", UNARY, 7),
    ABS: ("System.Decimal", "Abs", UNARY, 20),
    COPY: ("System.Decimal", "CopySign", f"cc=00 arity=0 required=2 ({VALUE},{VALUE})->{VALUE}", 33),
    CTOR: ("System.Decimal", ".ctor", f"cc=20 arity=0 required=2 ({VALUE}&,Int32)->Void", 20),
}


def graph():
    methods = {(CORE, token): [owner, name, sig, token, "IL", "", False, size, token != CTOR]
               for token, (owner, name, sig, size) in METHODS.items()}
    return SimpleNamespace(methods=methods, calls=[
        ((CORE, MATH), 1, "call", ABS, "", ABS),
        ((CORE, ABS), 14, "newobj", CTOR, "", CTOR),
        ((CORE, COPY), 27, "newobj", CTOR, "", CTOR),
    ])


def site(entry, caller, offset, token, operand=None):
    return (entry, PRIORITY if operand else RUNTIME, caller, f"IL_{offset:04X}", operand or token,
            RUNTIME, token, "::".join(METHODS[token][:2]))


def trace(*path):
    return [r + ("enter",) for r in path] + [r + ("return",) for r in reversed(path)]


def dispatch(row):
    return row[0], row[2], row[3], row[4], row[6], row[7]


def change(row, column, value):
    return row[:column] + (value,) + row[column + 1:]


A = site("Case::A", "06000001", 16, ABS, "0A0015BF")
B = site("Case::B", "06000002", 30, COPY, "0A0015E0")
C = site("Case::C", "06000003", 16, MATH, "0A001620")
CTOR_A = site(A[0], ABS, 14, CTOR)
A_ROWS = trace(A, CTOR_A)
B_ROWS = trace(B, site(B[0], COPY, 27, CTOR))
C_ROWS = trace(C, site(C[0], MATH, 1, ABS), site(C[0], ABS, 14, CTOR))


def check(rows, roots=(A,), metadata=None, **options):
    return reconcile_linked(metadata or graph(), PRIORITY, {RUNTIME: CORE}, rows,
                            Counter(map(dispatch, roots)), Counter(), **options)


class ValueReturns(unittest.TestCase):
    def test_constructor_is_an_il_frame_and_abs_is_also_nested(self):
        targets, nested, stats = check(A_ROWS + B_ROWS + C_ROWS, (A, B, C))
        self.assertEqual(set(targets), {(CORE, MATH), (CORE, COPY), (CORE, ABS)})
        self.assertEqual(set(nested), {(CORE, ABS), (CORE, CTOR)})
        self.assertEqual(len(nested[CORE, CTOR]), 3)
        self.assertEqual((stats["roots_returned"], stats["frames_returned"], stats["services"]), (3, 7, 0))

    def test_reject_lost_typed_return_wrong_image_site_or_event(self):
        for bad in ([A], trace(A), A_ROWS[:-1], [A_ROWS[0], CTOR_A + ("service",), A_ROWS[-1]],
                    trace(A, change(CTOR_A, 3, "IL_000D")), trace(A, change(CTOR_A, 5, PRIORITY)),
                    trace(A, change(CTOR_A, 7, "System.Math::.ctor")), trace(A, CTOR_A, CTOR_A)):
            with self.subTest(rows=bad), self.assertRaises(ValueError):
                check(bad)

    def test_reject_value_layout_and_constructor_signature_drift(self):
        for token, column, replacement in (
                (ABS, 2, UNARY.replace("System.Decimal", "Other.Decimal")),
                (CTOR, 2, METHODS[CTOR][2].replace("&", "")),
                (CTOR, 2, METHODS[CTOR][2].replace("Int32", "UInt32")),
                (CTOR, 4, "InternalCall"), (CTOR, 7, 0), (CTOR, 7, 19), (CTOR, 8, True)):
            bad = graph()
            bad.methods[CORE, token][column] = replacement
            with self.subTest(replacement=replacement), self.assertRaises(ValueError):
                check(A_ROWS, metadata=bad)
        for col, value in ((2, "call"), (3, "06000397"), (4, "Int32"), (5, ABS)):
            bad = graph()
            bad.calls[1] = change(bad.calls[1], col, value)
            with self.subTest(value=value), self.assertRaises(ValueError):
                check(A_ROWS, metadata=bad)

    def test_wrong_offsets_remain_invalid_when_the_two_records_agree(self):
        bad = graph()
        bad.calls[1] = change(bad.calls[1], 1, 13)
        with self.assertRaises(ValueError):
            check(trace(A, change(CTOR_A, 3, "IL_000D")), metadata=bad)

    def test_reject_wrong_decimal_root_and_wrong_private_child(self):
        for token, name in ((ABS, "Clamp"), (COPY, "Abs"), (COPY, "Clamp")):
            bad = graph()
            bad.methods[CORE, token][1] = name
            root = change(A if token == ABS else B, 7, "System.Decimal::" + name)
            with self.subTest(token=token, name=name), self.assertRaises(ValueError):
                check(trace(root, site(root[0], token, 14 if token == ABS else 27, CTOR)), [root], bad)
        with self.assertRaises(ValueError):
            check(trace(C, site(C[0], MATH, 1, CTOR)), (C,))

    def test_equal_counts_do_not_permit_reordered_root_events(self):
        order = [(dispatch(row), "return") for row in (A, B)]
        check(A_ROWS + B_ROWS, (A, B), order=order)
        with self.assertRaisesRegex(ValueError, "order"):
            check(B_ROWS + A_ROWS, (A, B), order=order)


if __name__ == "__main__":
    unittest.main()
