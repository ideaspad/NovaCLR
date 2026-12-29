"""Phase 7 synthetic controls for the four newly promoted, signed destinations."""
from collections import Counter
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from mixed_returns import BITCAST, CORE, CORE_SHA, DEFINITIONS
from returns import reconcile_linked
from test_mixed_returns import change, graph

APP = "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0"
# One real Priority MemberRef and caller site per destination. Synthetic rows never
# enter a capture. The operation names do not determine the target.
INPUTS = {
    "06000D49": ("AsyncQuery32Cases::SignedZero", "060000FD", "IL_0034", "0A00028E"),
    "06000D4B": ("Bindgen32Cases::AliasAfterException", "06000277", "IL_0001", "0A00071E"),
    "0600120F": ("Complex32Cases::AddMixed", "06001100", "IL_002E", "0A002DC7"),
    "06001D97": ("Math21Cases::SingleClassification", "06001086", "IL_00B0", "0A002E06"),
}
CASTS = {"0600120F": "06000D49", "06001D97": "06000D4B"}
SPECS = {"06000D49": ("2B000235", "Double,Int64"), "06000D4B": ("2B000237", "Single,Int32")}


def closure(token):
    entry, caller, site, raw = INPUTS[token]

    def branch(src, method, offset, operand, target):
        return (entry, src, method, offset, operand, CORE_SHA, target, "::".join(DEFINITIONS[target][:2]))

    root = branch(APP, caller, site, raw, token)
    cast = CASTS.get(token, token)
    service = branch(CORE_SHA, cast, "IL_0001", SPECS[cast][0], BITCAST) + ("service",)
    body = [service]
    if cast != token:
        child = branch(CORE_SHA, token, "IL_0001", cast, cast)
        body = [child + ("enter",), service, child + ("return",)]
    return [root + ("enter",), *body, root + ("return",)]


def replay(rows, metadata=None, phase=7):
    key = tuple(rows[0][i] for i in (0, 2, 3, 4, 6, 7))
    return reconcile_linked(metadata or graph(), APP, {CORE_SHA: CORE}, rows, Counter([key]), Counter(),
                            order=[(key, "return")], phase=phase)


class SignedReturns(unittest.TestCase):
    def test_exact_promotions(self):
        for token in INPUTS:
            with self.subTest(token=token):
                targets, nested, counts = replay(closure(token))
                self.assertEqual(set(targets), {(CORE, token)})
                self.assertEqual(set(nested), {(CORE, CASTS[token])} if token in CASTS else set())
                self.assertEqual(counts["roots_returned"], 1)
                self.assertEqual(counts["frames_returned"], 1 + (token in CASTS))
                self.assertEqual(counts["by_instance"], {
                    f"System.Runtime.CompilerServices.Unsafe::BitCast<{SPECS[CASTS.get(token, token)][1]}>": 1})
                self.assertEqual(counts["services"], 1)


    def test_phase_gate_and_legacy_rows(self):
        for token in INPUTS:
            for phase in (*range(7), 8):
                with self.subTest(token=token, phase=phase), self.assertRaises(ValueError):
                    replay(closure(token), phase=phase)
            with self.assertRaises(ValueError):
                replay([closure(token)[0][:-1]])

    def test_signed_and_mixed_routes_share_definitions(self):
        # The old Math.Min tie path can still enter IsNegative internally.
        from test_mixed_returns import normal
        nested = [tuple(APP if x == "a" * 64 else x for x in r) for r in normal("06000673", 23)]
        for phase in (6, 7):
            targets, children, counts = replay(nested, phase=phase)
            self.assertEqual(set(targets), {(CORE, "06000673")})
            self.assertEqual(set(children), {(CORE, "0600120F"), (CORE, "06000D49")})
            self.assertEqual(counts["frames_returned"], 3)

    def test_exact_site_even_if_dispatch_was_changed_too(self):
        good = closure("06000D4B")
        for column, value in ((0, "Other::Entry"), (2, "06000278"), (3, "IL_0002"), (4, "0A00028E")):
            bad = [change(r, column, value) if r[1] == APP or column == 0 else r for r in good]
            with self.subTest(column=column), self.assertRaises(ValueError):
                replay(bad)
        # A coherent unsigned trace may carry the same caller-side method and
        # result width. Its signed call site must still reject the wrong target.
        from test_mixed_returns import normal
        forged = [good[0][:5] + r[5:] if r[1] != CORE_SHA else (good[0][0], *r[1:])
                  for r in normal("06000D51")]
        with self.assertRaises(ValueError):
            replay(forged)

    def test_exact_image_and_il(self):
        for token in INPUTS:
            rows = closure(token)
            with self.assertRaises(ValueError):
                replay([change(r, 1, "1" * 64) if r[1] == APP else r for r in rows])
            with self.assertRaises(ValueError):
                replay([change(r, 5, "1" * 64) if r[1] == APP else r for r in rows])
            bad = graph()
            bad.modules[CORE] = "different-mvid"
            with self.assertRaises(ValueError):
                replay(rows, bad)
            for column, value in ((2, "cc=00 arity=0 required=1 (Single)->UInt32"), (4, "InternalCall"),
                                  (7, 8), (8, False)):
                bad = graph()
                bad.methods[CORE, token][column] = value
                with self.subTest(token=token, column=column), self.assertRaises(ValueError):
                    replay(rows, bad)

    def test_cast_event_and_service(self):
        for token in INPUTS:
            good = closure(token)
            cast = CASTS.get(token, token)
            i = len(good) // 2
            service = good[i]
            other = "2B000237" if cast == "06000D49" else "2B000235"
            for middle in ([], [service, service], [change(service, 4, other)],
                           [change(service, 3, "IL_0002")], [change(service, 1, APP)],
                           [change(service, 8, "enter"), change(service, 8, "return")]):
                with self.subTest(token=token, event=middle), self.assertRaises(ValueError):
                    replay([*good[:i], *middle, *good[i+1:]])
            for spec in ("Single,UInt32", "Double,UInt64", "", "Int64,Double"):
                bad = graph()
                idx = next(n for n, edge in enumerate(bad.calls) if edge[0] == (CORE, cast))
                bad.calls[idx] = change(bad.calls[idx], 4, spec)
                with self.subTest(token=token, spec=spec), self.assertRaises(ValueError):
                    replay(good, bad)

    def test_predicate_requires_original_cast_return(self):
        for token in CASTS:
            good = closure(token)
            for body in ([], good[1:4] * 2, good[1:3], [change(good[2], 2, token)]):
                with self.assertRaises(ValueError):
                    replay([good[0], *body, good[-1]])
            with self.assertRaises(ValueError):
                replay([*good[:-1], change(good[-1], 8, "unwind")])

    def test_order_and_multiplicity(self):
        left, right = closure("06000D4B"), closure("0600120F")
        rows = left + right + left
        order = [(tuple(r[i] for i in (0, 2, 3, 4, 6, 7)), "return")
                 for r in (left[0], right[0], left[0])]
        dispatch = Counter(k for k, _ in order)

        def run(events, expected):
            return reconcile_linked(graph(), APP, {CORE_SHA: CORE}, events, dispatch, Counter(),
                                    order=expected, phase=7)

        targets, children, counts = run(rows, order)
        self.assertEqual(len(targets), 2)
        self.assertEqual(set(children), {(CORE, "06000D49")})
        self.assertEqual((counts["roots_returned"], counts["frames_returned"], counts["services"]), (3, 4, 3))
        with self.assertRaises(ValueError):
            run(right + left + left, order)
        with self.assertRaises(ValueError):
            run(rows[:-1], order)
        with self.assertRaises(ValueError):
            run(left + right, order[:2])


if __name__ == "__main__":
    unittest.main()
