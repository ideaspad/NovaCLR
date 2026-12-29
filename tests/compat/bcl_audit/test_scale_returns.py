"""Offline controls. Synthetic event trees are never counted as execution evidence."""
from collections import Counter
from pathlib import Path
from types import SimpleNamespace
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from returns import reconcile_linked
from scale_meta import CORE, CORE_SHA, DEFINITIONS, MVID, _SITES, _edge

PRIORITY = "a" * 64
ENTRY = "Case::Probe"
ROOT = ("06000653", "06000001", 0, "0A000001")
COMPARE = ("060003F3", "06000653", 2)
LOW = ("060003F1", "06000653", 18)
CMP = "06000473"
SUB = "06000474"
ITEM = "06001CD9"


def graph():
    return SimpleNamespace(
        modules={CORE: MVID},
        methods={(CORE, token): list(row) for token, row in DEFINITIONS.items()},
        calls=[((CORE, caller), offset, *_edge(token)) for caller, sites in _SITES.items()
               for offset, token in sites.items()],
        find=lambda *args: [(CORE, ITEM)],
    )


def row(token, caller, offset, raw=None):
    return (ENTRY, PRIORITY if caller == ROOT[1] else CORE_SHA, caller, f"IL_{offset:04X}", raw or token,
            CORE_SHA, token, "::".join(DEFINITIONS[token][:2]))


def event(kind, *call):
    return [row(*call) + (kind,)]


def frame(call, children=(), result="return"):
    return event("enter", *call) + list(children) + event(result, *call)


def reads(owner, low, high):
    return frame(("0600044E", owner, low)) + frame(("0600044B", owner, high))


def multiply(hardware=False):
    inner = event("service", "060077FE", "0600063E", 0)
    inner += frame(("06007801", "0600063E", 12)) if hardware else frame(("06000699", "0600063E", 27))
    return frame(("0600063C", SUB, 116), frame(("0600063E", "0600063C", 4), inner)) + frame(("0600063A", SUB, 128))


def span(fail=False):
    getter = frame(("0600045C", SUB, 86), event("service", "0600812F", "0600045C", 5, "2B0000AF"))
    call = ITEM, SUB, 96, "0A0000FF"
    if not fail:
        return getter + frame(call, event("service", "06008364", ITEM, 22, "2B0004B3"))
    helper = "06002449"
    body = event("service", "060015B8", helper, 0) + event("throw", helper, helper, 5, "00000000")
    return getter + frame(call, frame((helper, ITEM, 9), body, "unwind"), "unwind")


def comparison(call, rounds=None, result="return"):
    children = reads(CMP, 1, 7) + reads(CMP, 47, 53)
    if rounds is not None:
        part = reads(SUB, 22, 29) + reads(SUB, 36, 44) + rounds
        children += frame((SUB, CMP, 102), part, result)
    return frame(call, frame((CMP, call[0], 4), children, result), result)


def reversed_bounds():
    helper = "06000693"
    resource = "060020DB"
    body = frame((resource, helper, 0), event("service", "06001F56", resource, 5))
    body += event("service", "06001F58", helper, 17)
    body += event("service", "06000C87", helper, 22)
    body += event("throw", helper, helper, 27, "00000000")
    return frame((helper, ROOT[0], 11, "2B000178"), body, "unwind")


def run(body, failure=False, metadata=None):
    result = "unwind" if failure else "return"
    rows = frame(ROOT, body, result)
    entry, _, caller, site, raw, _, token, name = row(*ROOT)
    hit = Counter({(entry, caller, site, raw, token, name): 1})
    success, failed = (Counter(), hit) if failure else (hit, Counter())
    return reconcile_linked(metadata or graph(), PRIORITY, {CORE_SHA: CORE}, rows, success, failed)


class ScaleReturns(unittest.TestCase):
    def test_software_product_and_span_close_over_uint32(self):
        for rounds in ([], multiply(), multiply() * 3, span() + multiply(), multiply() * 3 + span() + multiply()):
            direct, nested, stats = run(comparison(COMPARE, rounds) + comparison(LOW))
            self.assertEqual(set(direct), {(CORE, ROOT[0])})
            if any(item[6] == ITEM for item in rounds):
                self.assertIn((CORE, ITEM), nested)
                self.assertNotIn((CORE, "06008364"), nested)
                self.assertEqual(stats["by_instance"], {
                    "System.Runtime.CompilerServices.Unsafe::Add<UInt32>": 1,
                    "System.Runtime.CompilerServices.RuntimeHelpers::CreateSpan<UInt32>": 1,
                })
        self.assertEqual(stats["by_service"]["System.Runtime.Intrinsics.X86.Bmi2+X64::get_IsSupported"], 4)

    def test_exact_throw_and_constructor_origins(self):
        for body, ctor, origin in (
            (comparison(COMPARE) + reversed_bounds(), "System.ArgumentException::.ctor",
             "System.Math::ThrowMinMaxException@IL_001B"),
            (comparison(COMPARE, span(True), "unwind"), "System.IndexOutOfRangeException::.ctor",
             "System.ThrowHelper::ThrowIndexOutOfRangeException@IL_0005"),
        ):
            _, _, stats = run(body, failure=True)
            self.assertEqual(stats["by_throw"], {origin: 1})
            self.assertEqual(stats["by_service"][ctor], 1)
            for item in (e for e in body if e[7] == ctor or e[8] == "throw"):
                with self.subTest(event=item[7:]), self.assertRaises(ValueError):
                    run([e for e in body if e != item], failure=True)
            with self.assertRaises(ValueError):
                run(body + comparison(LOW), failure=True)
            with self.assertRaises(ValueError):
                run(body)

    def test_reject_bad_branch_order_and_multiply_counts(self):
        for rounds in (span(), multiply() * 4, span() + multiply() * 2, multiply(True),
                       multiply()[1:], multiply()[:-2], span() * 2 + multiply()):
            with self.subTest(size=len(rounds)), self.assertRaises(ValueError):
                run(comparison(COMPARE, rounds) + comparison(LOW))
        for body in (comparison(LOW), comparison(COMPARE), comparison(LOW) + comparison(COMPARE)):
            with self.assertRaises(ValueError):
                run(body)

    def test_reject_missing_service_or_reclassified_il(self):
        body = comparison(COMPARE, span() + multiply()) + comparison(LOW)
        for i, item in enumerate(body):
            if item[8] == "service":
                for replacement in ([], frame((item[6], item[2], int(item[3][3:], 16), item[4]))):
                    with self.subTest(token=item[6]), self.assertRaises(ValueError):
                        run(body[:i] + replacement + body[i+1:])
        for token in ("0600044B", "0600044E", "06000699", "0600063A", ITEM):
            start = next(i for i, e in enumerate(body) if e[6] == token)
            end = next(i for i, e in enumerate(body) if e[6] == token and e[8] == "return")
            with self.subTest(token=token), self.assertRaises(ValueError):
                run(body[:start] + [body[start][:8] + ("service",)] + body[end+1:])

    def test_reject_wrong_graph_even_for_unobserved_branches(self):
        body = comparison(COMPARE) + comparison(LOW)
        for token, col, bad in (("0600044B", 8, True), ("060015B8", 2, "()"), (ITEM, 6, False),
                                ("06000699", 7, 1), ("06007801", 1, "Ignored")):
            metadata = graph()
            metadata.methods[CORE, token][col] = bad
            with self.subTest(token=token), self.assertRaises(ValueError):
                run(body, metadata=metadata)
        for target in ("0A0000FF", "2B0004B3", "2B0000AF", "2B000178", "06000C87", "060015B8", "06007801"):
            metadata = graph()
            i = next(i for i, e in enumerate(metadata.calls) if e[3] == target)
            metadata.calls.pop(i)
            with self.subTest(target=target), self.assertRaises(ValueError):
                run(body, metadata=metadata)
        metadata = graph()
        metadata.find = lambda *args: []
        with self.assertRaises(ValueError):
            run(body, metadata=metadata)


if __name__ == "__main__":
    unittest.main()

