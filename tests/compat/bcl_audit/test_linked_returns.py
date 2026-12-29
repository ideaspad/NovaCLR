"""Run python -B tests/compat/bcl_audit/test_linked_returns.py from the repository root.

Exit zero checks the Python metadata and attribution rules on synthetic traces.
CoreLib signature and call rows are based on the .NET 10.0.14 Scan.cs output.
"""
from collections import Counter
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from returns import reconcile_linked


APP, FX, OTHER = "a" * 64, "b" * 64, "c" * 64
CORE = "System.Private.CoreLib"
MODULES = {FX: CORE, OTHER: "Other"}
ENTRY = "Caller::Run"
CALLER = "06000656"  # Deliberately shared with System.Math.Clamp.
CLAMP, HELPER, GETTER, RESOURCE, FORMAT, CTOR = (
    "06000656", "06000693", "060020DB", "06001F56", "06001F58", "06000C87")
ABS, INNER, SIGN = "060016AF", "06000632", "060016AB"
DOUBLE, BITS, UNBITS, CAST = "06000637", "06000D4F", "06000D50", "06008369"
METHODS = {
    CLAMP: ("System.Math", "Clamp", "cc=00 arity=0 required=3 (Int32,Int32,Int32)->Int32", 25),
    HELPER: ("System.Math", "ThrowMinMaxException", "cc=10 arity=1 required=2 (!!0,!!0)->Void", 28),
    GETTER: ("System.SR", "get_Argument_MinMaxValue", "cc=00 arity=0 required=0 ()->String", 11),
    RESOURCE: ("System.SR", "GetResourceString", "cc=00 arity=0 required=1 (String)->String", 25),
    FORMAT: ("System.SR", "Format", "cc=00 arity=0 required=3 (String,Object,Object)->String", 73),
    CTOR: ("System.ArgumentException", ".ctor", "cc=20 arity=0 required=1 (String)->Void", 19),
    ABS: ("System.Int32", "Abs", "cc=00 arity=0 required=1 (Int32)->Int32", 7),
    INNER: ("System.Math", "Abs", "cc=00 arity=0 required=1 (Int32)->Int32", 19),
    SIGN: ("System.Int32", "Sign", "cc=00 arity=0 required=1 (Int32)->Int32", 7),
    DOUBLE: ("System.Math", "Abs", "cc=00 arity=0 required=1 (Double)->Double", 22),
    BITS: ("System.BitConverter", "DoubleToUInt64Bits", "cc=00 arity=0 required=1 (Double)->UInt64", 7),
    UNBITS: ("System.BitConverter", "UInt64BitsToDouble", "cc=00 arity=0 required=1 (UInt64)->Double", 7),
    CAST: ("System.Runtime.CompilerServices.Unsafe", "BitCast", "cc=10 arity=2 required=1 (!!0)->!!1", 66),
}


def graph():
    methods = {(CORE, token): [owner, name, sig, token, "IL", "", False, size, token != CTOR]
               for token, (owner, name, sig, size) in METHODS.items()}
    methods["Other", CLAMP] = methods[CORE, CLAMP].copy()
    return SimpleNamespace(methods=methods, calls=[
        ((CORE, ABS), 1, "call", INNER, "", INNER),
        ((CORE, CLAMP), 6, "call", "2B00017B", "Int32", HELPER),
        ((CORE, HELPER), 0, "call", GETTER, "", GETTER),
        ((CORE, HELPER), 17, "call", FORMAT, "", FORMAT),
        ((CORE, HELPER), 22, "newobj", CTOR, "", CTOR),
        ((CORE, GETTER), 5, "call", RESOURCE, "", RESOURCE),
        ((CORE, DOUBLE), 1, "call", BITS, "", BITS),
        ((CORE, DOUBLE), 16, "call", UNBITS, "", UNBITS),
        ((CORE, BITS), 1, "call", "2B000239", "Double,UInt64", CAST),
        ((CORE, UNBITS), 1, "call", "2B00023A", "UInt64,Double", CAST),
    ])


def row(caller, offset, token, operand=None):
    return (ENTRY, APP if caller == CALLER and offset == 10 else FX, caller,
            f"IL_{offset:04X}", operand or token, FX, token, "::".join(METHODS[token][:2]))


def key(r):
    return r[0], r[2], r[3], r[4], r[6], r[7]


LEGACY = row(CALLER, 10, SIGN, "0A000001")
ROOT = row(CALLER, 10, ABS, "0A000002")
CHILD = row(ABS, 1, INNER)
FAIL = row(CALLER, 10, CLAMP, "0A000003")
AUX = row(CLAMP, 6, HELPER, "2B00017B")
LOAD = row(HELPER, 0, GETTER)
NORMAL = [ROOT + ("enter",), CHILD + ("enter",), CHILD + ("return",), ROOT + ("return",)]
FAULT = [FAIL + ("enter",), AUX + ("enter",), LOAD + ("enter",),
         row(GETTER, 5, RESOURCE) + ("service",), LOAD + ("return",),
         row(HELPER, 17, FORMAT) + ("service",), row(HELPER, 22, CTOR) + ("service",),
         row(HELPER, 27, HELPER, "00000000") + ("throw",), AUX + ("unwind",), FAIL + ("unwind",)]


def change(fields, column, value):
    return fields[:column] + (value,) + fields[column + 1:]


def check(rows, success=(), failed=(FAIL,), metadata=None):
    return reconcile_linked(metadata or graph(), APP, MODULES, iter(rows),
                            Counter(map(key, success)), Counter(map(key, failed)))


class LinkedReturnsTests(unittest.TestCase):
    def test_realized_targets_keep_children_and_services_separate(self):
        targets, nested, stats = check([LEGACY, *NORMAL, *FAULT, *NORMAL], [LEGACY, ROOT, ROOT])
        self.assertEqual(set(targets), {(CORE, SIGN), (CORE, ABS), (CORE, CLAMP)})
        self.assertEqual(set(nested), {(CORE, INNER), (CORE, HELPER), (CORE, GETTER)})
        self.assertEqual(nested[CORE, INNER], {(ENTRY, CORE, ABS, "IL_0001")})
        self.assertEqual(targets[CORE, CLAMP], {(ENTRY, "Priority", CALLER, "IL_000A")})
        self.assertEqual((stats["roots_returned"], stats["roots_unwound"]), (2, 1))
        self.assertEqual((stats["services"], stats["throws"], stats["method_specs"]), (3, 1, 1))

    def test_cannot_convert_exception_into_return_or_claim_unobserved_code(self):
        targets, nested, _ = check([FAIL + ("enter",), FAIL + ("return",)], [FAIL], [])
        self.assertEqual(set(targets), {(CORE, CLAMP)})
        self.assertFalse(nested)  # No helper observed on this branch.
        self.assertRaises(ValueError, check, FAULT, [FAIL], [])
        self.assertRaises(ValueError, check, FAULT * 2)
        self.assertRaises(ValueError, check, FAULT[:-1] + [FAIL + ("return",)], [FAIL], [])
        self.assertRaises(ValueError, check, [FAIL], [FAIL], [])
        self.assertRaises(ValueError, check, NORMAL, [], [])

    def test_reject_wrong_image_opcode_generic_argument_or_helper(self):
        for i, col, value in ((1, 4, "2B00017A"), (1, 3, "IL_0007"),
                              (3, 3, "IL_0006"), (6, 7, "System.OverflowException::.ctor"),
                              (7, 3, "IL_001A"), (7, 3, "IL_001C")):
            rows = [change(r, col, value) if r[:8] == FAULT[i][:8] else r for r in FAULT]
            with self.subTest(row=i, column=col, value=value), self.assertRaises(ValueError):
                check(rows)
        for fake in (change(FAIL, 5, OTHER), change(FAIL, 1, OTHER), change(FAIL, 7, "Math::Clamp"),
                     change(FAIL, 5, "f" * 64), LEGACY):
            with self.assertRaises(ValueError):
                check([fake + ("enter",), fake + ("return",)], [fake], [])
        for i, column, value in ((1, 4, "Int64"), (1, 4, ""), (1, 5, GETTER),
                                 (2, 2, "callvirt"), (4, 2, "call")):
            meta = graph()
            meta.calls[i] = change(meta.calls[i], column, value)
            with self.assertRaises(ValueError):
                check(FAULT, metadata=meta)

    def test_reject_ambiguous_evidence_and_stale_legacy_rows(self):
        for images in ({FX: CORE, OTHER: CORE}, {APP: CORE}, {}):
            with self.assertRaises(ValueError):
                reconcile_linked(graph(), APP, images, NORMAL, Counter([key(ROOT)]), Counter())
        meta = graph()
        meta.calls.append(meta.calls[0])
        with self.assertRaises(ValueError):
            check(NORMAL, [ROOT], [], meta)
        with self.assertRaises(ValueError):
            check([CHILD, *FAULT, ROOT], [ROOT])
        for col, bad in ((2, "cc=00 arity=0 required=1 (Double)->Int32"), (4, "InternalCall"),
                         (7, 0), (8, False)):
            meta = graph()
            meta.methods[CORE, ABS][col] = bad
            with self.assertRaises(ValueError):
                check(NORMAL, [ROOT], [], meta)

    def test_reject_false_service_missing_children_and_reordered_calls(self):
        service_as_il = [*FAULT[:3], FAULT[3][:8] + ("enter",), FAULT[3][:8] + ("return",), *FAULT[4:]]
        with self.assertRaises(ValueError):
            check(NORMAL[:1] + [CHILD + ("service",)] + NORMAL[-1:], [ROOT], [])
        for bad in (service_as_il, FAULT[:5] + [FAULT[6], FAULT[5]] + FAULT[7:],
                    FAULT[:6] + FAULT[7:], FAULT[:3] + FAULT[4:]):
            with self.assertRaises(ValueError):
                check(bad)
        meta = graph()
        meta.methods[CORE, FORMAT][2] = "cc=00 arity=0 required=1 (String)->String"
        with self.assertRaises(ValueError):
            check(FAULT, metadata=meta)

    def test_bit_cast_instances_are_distinct_but_neither_is_a_managed_hit(self):
        start = row(CALLER, 10, DOUBLE, "0A000004")
        rows = [start + ("enter",)]
        for offset, token, operand in ((1, BITS, "2B000239"), (16, UNBITS, "2B00023A")):
            edge = row(DOUBLE, offset, token)
            rows.extend([edge + ("enter",), row(token, 1, CAST, operand) + ("service",), edge + ("return",)])
        rows.append(start + ("return",))
        targets, nested, stats = check(rows, [start], [])
        self.assertEqual(set(targets), {(CORE, DOUBLE)})
        self.assertEqual(set(nested), {(CORE, BITS), (CORE, UNBITS)})
        self.assertEqual(len(stats["by_instance"]), 2)
        for instance in ("Double,UInt32", "UInt64,Double", "Double,Int64", "Double", ""):
            meta = graph()
            meta.calls[-2] = change(meta.calls[-2], 4, instance)
            with self.subTest(instance=instance), self.assertRaises(ValueError):
                check(rows, [start], [], meta)


if __name__ == "__main__":
    unittest.main()
