"""Synthetic controls only. No synthetic events enter a frozen report or capture."""
from collections import Counter
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from mixed_returns import BITCAST, CORE, CORE_SHA, DEFINITIONS, EXTREMA, MVID, NESTED_ONLY, ROOTS, SITES
from returns import reconcile_linked


ENTRY, PRIORITY = "Test::Call", "a" * 64


def graph():
    return SimpleNamespace(modules={CORE: MVID}, methods={(CORE, key): list(row) for key, row in DEFINITIONS.items()},
                           calls=[((CORE, key), offset, *edge) for (key, offset), edge in SITES.items()])


def row(token, caller=None, offset=0, raw=None):
    return (ENTRY, CORE_SHA if caller else PRIORITY, caller or "06000001", f"IL_{offset:04X}",
            raw or (token if caller else "0A000001"), CORE_SHA, token, "::".join(DEFINITIONS[token][:2]))


def frame(target, *inner):
    return [target + ("enter",), *inner, target + ("return",)]


def replay(records, metadata=None):
    initial = records[0]
    key = tuple(initial[i] for i in (0, 2, 3, 4, 6, 7))
    return reconcile_linked(metadata or graph(), PRIORITY, {CORE_SHA: CORE}, records,
                            Counter({key: 1}), Counter(), order=[(key, "return")])


def change(fields, i, value):
    return fields[:i] + (value,) + fields[i+1:]


def normal(token, branch=5, caller=None, offset=0, raw=None):
    item = row(token, caller, offset, raw)
    if token == BITCAST:
        return [item + ("service",)]
    edges = [(pos, *edge) for (parent, pos), edge in SITES.items() if token == parent]
    if len(edges) == 2:
        edges = [edge for edge in edges if edge[0] == branch]
    children = []
    for p, _, operand, _, child in edges:
        children.extend(normal(child, branch, token, p, operand))
    return frame(item, *children)


class MixedReturns(unittest.TestCase):
    def test_all_exact_direct_declarations(self):
        self.assertEqual(len(ROOTS), 17)
        for token in sorted(ROOTS):
            for branch in ((5, 23) if token in EXTREMA else (5,)):
                with self.subTest(token=token, branch=branch):
                    targets, nested, stats = replay(normal(token, branch))
                    self.assertEqual(set(targets), {(CORE, token)})
                    self.assertNotIn((CORE, BITCAST), nested)
                    self.assertEqual(stats["roots_returned"], 1)
                    self.assertEqual(stats["frames_unwound"], 0)
                    self.assertEqual(stats["method_specs"], stats["services"])
                    if branch == 23:
                        width = EXTREMA[token][2]
                        output = "Int64" if width == "Double" else "Int32"
                        self.assertEqual(stats["by_instance"],
                            {f"System.Runtime.CompilerServices.Unsafe::BitCast<{width},{output}>": 1})

    def test_isnegative_and_signed_conversions_remain_nested_only(self):
        for token in (*NESTED_ONLY, BITCAST):
            with self.subTest(token=token), self.assertRaises(ValueError):
                replay(normal(token))

    def test_exact_minmax_predicate_and_wrapper(self):
        target = row("06000665")
        nan = frame(row("0600120D", "06000665", 5))
        neg = normal("0600120F", caller="06000665", offset=23)
        for body in ([], nan + neg, nan + nan, frame(row("06001D95", "06000665", 5)),
                     frame(row("0600120D", "06000665", 23))):
            with self.assertRaises(ValueError):
                replay(frame(target, *body))
        with self.assertRaises(ValueError):
            replay(frame(row("06001E12"), *normal("0600066B", caller="06001E12", offset=2)))

    def test_unsigned_cast_cannot_skip_or_reclassify_service(self):
        target = row("06000D51")
        exact = row(BITCAST, "06000D51", 1, "2B00023B")
        service = exact + ("service",)
        self.assertEqual(replay(frame(target, service))[2]["by_instance"],
                         {"System.Runtime.CompilerServices.Unsafe::BitCast<Single,UInt32>": 1})
        for body in ([], frame(exact), [service, service], [change(service, 4, "2B000237")],
                     [change(service, 3, "IL_0000")]):
            with self.assertRaises(ValueError):
                replay(frame(target, *body))

    def test_refuse_legacy_and_wrong_overloads(self):
        for token in ROOTS:
            with self.assertRaises(ValueError):
                replay([row(token)])
        for token, sig in (("0600063A", "cc=00 arity=0 required=2 (Int32,Int32)->Int64"),
                           ("0600063A", "cc=00 arity=0 required=3 (UInt64,UInt64,UInt64&)->UInt64"),
                           ("06001D95", "cc=00 arity=0 required=1 (Single)->Int32")):
            bad = graph()
            bad.methods[CORE, token][2] = sig
            with self.assertRaises(ValueError):
                replay(normal(token), bad)

    def test_reject_incomplete_or_swapped_graph(self):
        for i in range(len(SITES)):
            bad = graph()
            bad.calls.pop(i)
            with self.assertRaises(ValueError):
                replay(normal("0600063A"), bad)
        for token, index, value in (("06000D49", 6, False), (BITCAST, 7, 0), ("0600120F", 8, False)):
            bad = graph()
            bad.methods[CORE, token][index] = value
            with self.assertRaises(ValueError):
                replay(normal("0600063A"), bad)
        bad = graph()
        i = next(i for i, edge in enumerate(bad.calls) if edge[3] == "2B00023B")
        bad.calls[i] = change(bad.calls[i], 4, "Single,Int32")
        with self.assertRaises(ValueError):
            replay(normal("06000D51"), bad)


if __name__ == "__main__":
    unittest.main()
