"""Run python -B tests/compat/bcl_audit/test_linked_events.py with Python 3.11.

Exit zero validates synthetic streams and the reviewed Decimal call graph.
"""
from collections import Counter
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import LinkedEvent, LinkedFrame, parse_events
from returns import reconcile_linked


APP, LIB, CORE = "a" * 64, "b" * 64, "c" * 64
ENTRY = "Caller::Run"
ROOT = (ENTRY, APP, "06000001", "IL_000A", "0A000001", LIB, "06000001", "Middle::Forward")
CHILD = (ENTRY, LIB, ROOT[6], "IL_0002", "0A000002", CORE, "06000001", "Number::Clamp")
HELPER = (ENTRY, CORE, CHILD[6], "IL_0004", "2B00017B", CORE, "06000002", "Number::Fail")
SERVICE = (ENTRY, CORE, HELPER[6], "IL_000F", "06000003", CORE, "06000003", "Format::Get")
THROW = (ENTRY, CORE, HELPER[6], "IL_001B", "00000000", CORE, HELPER[6], HELPER[7])
FAILURE = (
    CHILD + ("enter",), HELPER + ("enter",), SERVICE + ("service",),
    THROW + ("throw",), HELPER + ("unwind",), CHILD + ("unwind",),
)


def change(row, column, value):
    return row[:column] + (value,) + row[column + 1:]


def call(children=(), outcome="return"):
    return (ROOT + ("enter",), *children, ROOT + (outcome,))


class LinkedEventTests(unittest.TestCase):
    def test_deferred_methoddef_requires_the_exact_queue_service(self):
        service = (ENTRY, LIB, ROOT[6], "IL_000A", "06000007", LIB, "06000007", "Work::Queue")
        target = (ENTRY, LIB, ROOT[6], "IL_0002", "06000003", LIB, "06000003", "Work::Run")
        callback = (target + ("enter",), target + ("return",))
        producer = call((service + ("service",),))
        allowed = ((target[1:], service[1:]),)
        self.reject(producer + callback)
        result = list(parse_events(producer + callback, deferred_calls=allowed))
        self.assertEqual([frame.row for frame in result], [ROOT, target])
        for bad in (callback, callback + producer, producer + callback + callback,
                    call((service + ("service",), *callback)), call() + callback,
                    call((change(service, 3, "IL_000B") + ("service",),)) + callback,
                    producer + tuple(change(row, 0, "Other::Run") for row in callback),
                    producer + tuple(change(row, 3, "IL_0003") for row in callback)):
            with self.subTest(rows=bad), self.assertRaises(ValueError):
                list(parse_events(bad, deferred_calls=allowed))
        vtarget = (ENTRY, LIB, ROOT[6], "IL_000A", "06000007", LIB, "06000008", "Work::Invoke")
        vcallback = (vtarget + ("enter",), vtarget + ("return",))
        vallowed = ((vtarget[1:], service[1:]),)
        with self.assertRaises(ValueError):
            list(parse_events(producer + vcallback, deferred_calls=vallowed))
        vresult = list(parse_events(producer + vcallback, virtual_calls=(vtarget[1:],), deferred_calls=vallowed))
        self.assertEqual([frame.row for frame in vresult], [ROOT, vtarget])
        with self.assertRaises(ValueError):
            list(parse_events(producer + vcallback + vcallback, virtual_calls=(vtarget[1:],), deferred_calls=vallowed))
        wait = (ENTRY, LIB, ROOT[6], "IL_000E", "06000009", LIB, "06000009",
                "System.Threading.Tasks.Task::InternalWaitCore")
        pumped = call((wait + ("service",), *callback))
        presult = list(parse_events(producer + pumped, deferred_calls=allowed))
        self.assertEqual([frame.row for frame in presult], [ROOT, ROOT])
        self.assertEqual(presult[1].children[1].row, target)
        with self.assertRaises(ValueError):
            list(parse_events(pumped, deferred_calls=allowed))

    def test_constrained_methoddef_returns_to_the_requesting_image(self):
        target = (ENTRY, LIB, ROOT[6], "IL_000C", "0600000B", APP, "06000002", "Key::GetHashCode")
        rows = call((target + ("enter",), target + ("return",)))
        self.reject(rows)
        allowed = (target[1:],)
        frame, = parse_events(rows, constrained_calls=allowed)
        self.assertEqual([event.row + (event.event,) for event in frame.events()], list(rows))
        for wrong in (change(target, 3, "IL_000D"), change(target, 6, "0600000A"),
                      change(target, 7, "Other::GetHashCode")):
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                list(parse_events(call((wrong + ("enter",), wrong + ("return",))), constrained_calls=allowed))
        with self.assertRaises(ValueError):
            list(parse_events(call((target + ("service",),)), constrained_calls=allowed))
        other = change(target, 5, CORE)
        with self.assertRaises(ValueError):
            list(parse_events(call((other + ("enter",), other + ("return",))), constrained_calls=(other[1:],)))

    def test_closed_constructor_requires_registered_activation_and_matching_service(self):
        service = (ENTRY, LIB, ROOT[6], "IL_000F", "06000003", LIB, "06000003",
                   "System.RuntimeTypeHandle::CreateInstanceForAnotherGenericParameter")
        ctor = service[:6] + ("06000004", "Comparer::.ctor")
        activation = (ctor + ("enter",), ctor + ("return",))
        record = service + ("service",)
        registered = (ctor[1:],)
        rows = call((record, *activation))
        self.reject(rows)
        frame, = parse_events(rows, activations=registered)
        self.assertEqual([event.row + (event.event,) for event in frame.events()], list(rows))
        for sequence in (activation, (change(record, 3, "IL_000A"), *activation),
                         (change(record, 7, "Unrelated::Service"), *activation),
                         (record, *activation, *activation), (record, ctor + ("service",))):
            with self.subTest(sequence=sequence), self.assertRaises(ValueError):
                list(parse_events(call(sequence), activations=registered))

    def reject(self, *streams):
        for rows in streams:
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                list(parse_events(rows))

    def test_mixed_stream_with_catch_and_subsequent_call(self):
        success = (CHILD + ("enter",), CHILD + ("return",))
        tree = call(FAILURE + success)
        rows = [ROOT, *tree, CHILD, *call(FAILURE, "unwind")]
        before, caught, after, escaped = parse_events(map(list, rows))
        self.assertEqual((before, after), (ROOT, CHILD))
        self.assertIsInstance(caught, LinkedFrame)
        self.assertEqual((caught.row, caught.outcome), (ROOT, "return"))
        self.assertEqual([child.outcome for child in caught.children], ["unwind", "return"])
        self.assertEqual(caught.children[0].children[0].children,
                         (LinkedEvent(SERVICE, "service"), LinkedEvent(THROW, "throw")))
        self.assertEqual(tuple(e.row + (e.event,) for e in caught.events()), tree)
        self.assertEqual(escaped.outcome, "unwind")

    def test_filter_and_first_chance_roots_before_unwind(self):
        stop, start = THROW + ("suspend",), THROW + ("resume",)
        failure = call(FAILURE, "unwind")
        first, last = failure[:5], failure[5:]
        rows = (*first, stop, ROOT, *call(), start, *last)
        legacy, filtered, original = parse_events(rows)
        self.assertEqual((legacy, filtered.outcome, original.outcome), (ROOT, "return", "unwind"))
        self.assertEqual(tuple(e.row + (e.event,) for e in original.events()), failure)
        self.reject([stop], [start], [*first, stop], [*first, stop, *last],
                    [*first, stop, change(start, 3, "IL_0020"), *last],
                    [*first, stop, ROOT + ("enter",), start, *last],
                    [*first, stop, change(ROOT, 0, "Entry::Other"), start, *last])

    def test_user_callback_reenters_and_propagates(self):
        service = CHILD + ("service",)
        method = CHILD[:5] + (APP, "06000002", "Cursor::Next")
        start, end = method + ("callback",), method + ("callback-return",)
        body = call((service, start, end))
        rows = call((service, start, *body, end))
        inner, outer = parse_events(rows)
        for frame in (inner, outer):
            self.assertEqual(tuple(e.row + (e.event,) for e in frame.events()), body)
        fault = call((service, start, *call(FAILURE, "unwind"),
                      method + ("callback-unwind",)), "unwind")
        self.assertEqual([item.outcome for item in parse_events(fault)], ["unwind", "unwind"])
        self.reject(call((start, end)), call((service, start)), call((service, end)),
                    call((service, start, end), "unwind"),
                    call((service, start, change(end, 3, "IL_0011"))),
                    call((service, change(start, 3, "IL_0011"), end)),
                    call((service, start, change(ROOT, 1, CORE), end)),
                    call((service, start, CHILD + ("enter",), CHILD + ("return",), end)),
                    call((service, start, ROOT + ("enter",), end, ROOT + ("return",))),
                    call((service, start, end, start, end)), call((service, *body)))

    def test_multicast_delegate_continuations(self):
        service = change(CHILD, 7, "System.Func`2::Invoke") + ("service",)
        first = CHILD[:5] + (APP, "06000002", "Selector::First")
        second = CHILD[:5] + (APP, "06000003", "Selector::Next")
        started = service, first + ("callback",), first + ("callback-return",)
        more = second + ("callback",), second + ("callback-return",)
        body = call((*started, *more, first + ("callback",), first + ("callback-return",)))
        frame, = parse_events(body)
        self.assertEqual(tuple(e.row + (e.event,) for e in frame.events()), body)
        failed = call((*started, more[0], second + ("callback-unwind",)), "unwind")
        self.assertEqual(next(parse_events(failed)).outcome, "unwind")
        self.reject(call((*started, change(more[0], 3, "IL_0003"), more[1])),
                    call((*started, change(more[0], 5, CORE), change(more[1], 5, CORE))),
                    call((service, started[1], first + ("callback-unwind",), *more), "unwind"),
                    call((*started, change(CHILD, 3, "IL_0004") + ("service",), *more)))

    def test_foreign_filter_calls_must_belong_to_a_live_frame(self):
        stop, start = THROW + ("suspend",), THROW + ("resume",)
        failure = call(FAILURE, "unwind")

        def stream(site):
            return (*failure[:5], stop, site + ("enter",), site + ("return",), start, *failure[5:])

        local = (ENTRY, LIB, ROOT[6], "IL_0030", "06000002", LIB, "06000002", "Middle::Check")
        for site in (CHILD, local):
            nested, original = parse_events(stream(site))
            self.assertEqual((nested.row, nested.outcome, original.outcome), (site, "return", "unwind"))
        self.reject(stream(change(CHILD, 2, HELPER[6])), stream(change(CHILD, 1, "d" * 64)),
                    [local + ("enter",), local + ("return",)])

    def test_rethrow_after_an_intervening_success(self):
        rethrow = (ENTRY, LIB, ROOT[6], "IL_0019", "00000000", LIB, ROOT[6], ROOT[7])
        success = (CHILD + ("enter",), CHILD + ("return",))
        events = (rethrow + ("rethrow",), rethrow + ("suspend",), ROOT, rethrow + ("resume",))
        rows = call(FAILURE + success + events, "unwind")
        inside, outer = parse_events(rows)
        self.assertEqual((inside, outer.outcome), (ROOT, "unwind"))
        self.reject(call(success + events), call(FAILURE + success + events[1:], "unwind"))

    def test_suspension_needs_a_local_throw_and_callback_source(self):
        site = (ENTRY, LIB, ROOT[6], "IL_0019", "00000000", LIB, ROOT[6], ROOT[7])
        stop, start = site + ("suspend",), site + ("resume",)
        self.reject(call(FAILURE + (stop, start), "unwind"))
        alien = change(ROOT, 1, CORE)
        callback = (alien + ("enter",), alien + ("return",))
        self.reject(call(FAILURE + (site + ("rethrow",), stop, *callback, start), "unwind"))

    def test_canonical_encodings(self):
        for column, value in ((0, "Caller"), (1, APP.upper()), (2, "06000000"),
                              (3, "IL_00A"), (3, "IL_0000A"), (3, "IL_000a"),
                              (3, "IL_100000000"), (4, "0A000000"), (4, "02000001"),
                              (5, CORE[:-1]), (6, "0A000001"), (7, "Middle::")):
            self.reject([change(ROOT, column, value)])
        list(parse_events([change(ROOT, 3, "IL_10000")]))

    def test_wrong_parent_and_wrong_local_method(self):
        for column, value in ((0, "Caller::Other"), (1, APP), (2, "06000002"), (4, "06000001")):
            bad = change(CHILD, column, value)
            self.reject(call((bad + ("enter",), bad + ("return",))))
        for column, value in ((4, "06000002"), (5, LIB), (6, "06000004")):
            bad = change(SERVICE, column, value)
            self.reject(call((*FAILURE[:2], bad + ("service",), *FAILURE[3:])))
        self.reject([ROOT, change(ROOT, 7, "Middle::Other")])

    def test_exit_requires_all_eight_enter_columns(self):
        for column, value in enumerate(("Entry::Other", CORE, "06000002", "IL_000C",
                                        "0A000002", CORE, "06000002", "Middle::Other")):
            self.reject([ROOT + ("enter",), change(ROOT, column, value) + ("return",)])

    def test_unwind_requires_propagating_throw(self):
        self.reject(call((), "unwind"), call(FAILURE[:3] + FAILURE[4:]),
                    call((*FAILURE[:-1], CHILD + ("return",)), "unwind"))
        for column, value in ((1, LIB), (2, "06000001"), (4, HELPER[6]), (5, LIB),
                              (6, "06000001"), (7, CHILD[7])):
            bad = change(THROW, column, value)
            self.reject(call((*FAILURE[:3], bad + ("throw",), *FAILURE[4:])))

    def test_out_of_order_and_incomplete_streams(self):
        rows = call(FAILURE, "unwind")
        self.reject(*(rows[:end] for end in range(1, len(rows))))
        self.reject([ROOT[:-1]], [ROOT + ("enter", "extra")], [ROOT + ("other",)],
                    [rows[-1]], [SERVICE + ("service",)], [THROW + ("throw",)],
                    call((ROOT,)), call((CHILD + ("enter",),)), rows + (rows[-1],))


class DecimalEventTests(unittest.TestCase):
    # Windows x64 10.0.14 Scan.cs MethodDefs. The value constructor is a
    # nonstatic IL method, unlike the exception constructors served by the VM.
    MODULE = "System.Private.CoreLib"
    MATH, ABS, COPY, CTOR = "06000636", "06000420", "06000417", "06000398"

    def setUp(self):
        decimal = "valuetype [System.Private.CoreLib]System.Decimal"
        unary = f"cc=00 arity=0 required=1 ({decimal})->{decimal}"
        binary = f"cc=00 arity=0 required=2 ({decimal},{decimal})->{decimal}"
        ctor = f"cc=20 arity=0 required=2 ({decimal}&,Int32)->Void"
        methods = {
            self.MATH: ("System.Math", "Abs", unary, 7),
            self.ABS: ("System.Decimal", "Abs", unary, 20),
            self.COPY: ("System.Decimal", "CopySign", binary, 33),
            self.CTOR: ("System.Decimal", ".ctor", ctor, 20),
        }
        self.graph = SimpleNamespace(
            methods={(self.MODULE, token): [owner, name, sig, token, "IL", "", False, size, token != self.CTOR]
                     for token, (owner, name, sig, size) in methods.items()},
            calls=[((self.MODULE, self.MATH), 1, "call", self.ABS, "", self.ABS),
                   ((self.MODULE, self.ABS), 14, "newobj", self.CTOR, "", self.CTOR),
                   ((self.MODULE, self.COPY), 27, "newobj", self.CTOR, "", self.CTOR)])

    def trace(self, token, member):
        def name(target):
            return "::".join(self.graph.methods[self.MODULE, target][:2])

        path = [(ENTRY, APP, "06000001", "IL_0004", member, CORE, token, name(token))]
        if token == self.MATH:
            path.append((ENTRY, CORE, token, "IL_0001", self.ABS, CORE, self.ABS, name(self.ABS)))
        site = "IL_001B" if token == self.COPY else "IL_000E"
        path.append((ENTRY, CORE, path[-1][6], site, self.CTOR, CORE, self.CTOR, name(self.CTOR)))
        return [edge + ("enter",) for edge in path] + [edge + ("return",) for edge in reversed(path)]

    def check(self, rows, roots):
        dispatch = Counter((r[0], r[2], r[3], r[4], r[6], r[7]) for r in roots)
        return reconcile_linked(self.graph, APP, {CORE: self.MODULE}, rows, dispatch, Counter())

    def test_newobj_is_an_il_frame_for_all_three_entries(self):
        traces = [self.trace(self.MATH, "0A000001"), self.trace(self.ABS, "0A000002"),
                  self.trace(self.COPY, "0A000003")]
        rows = sum(traces, [])
        targets, nested, stats = self.check(rows, [t[0] for t in traces])
        self.assertEqual(set(targets), {(self.MODULE, t) for t in (self.MATH, self.ABS, self.COPY)})
        self.assertEqual(set(nested), {(self.MODULE, self.ABS), (self.MODULE, self.CTOR)})
        self.assertEqual(nested[self.MODULE, self.CTOR],
                         {(ENTRY, self.MODULE, self.ABS, "IL_000E"), (ENTRY, self.MODULE, self.COPY, "IL_001B")})
        self.assertEqual((stats["roots_returned"], stats["frames_returned"], stats["services"]), (3, 7, 0))
        self.assertEqual((stats["method_specs"], stats["throws"], stats["frames_unwound"]), (0, 0, 0))

    def test_constructor_cannot_disappear_or_become_a_service(self):
        start, enter, leave, end = self.trace(self.ABS, "0A000002")
        for rows in ([start, end], [start, enter, end, leave], [start, change(enter, 8, "service"), end],
                     [start, enter, change(leave, 8, "unwind"), end], [start[:8]]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                self.check(rows, [start])
        for column, bad in ((2, self.MATH), (3, "IL_001B"), (4, "2B000001"), (5, LIB),
                            (6, self.COPY), (7, "System.ArgumentException::.ctor")):
            with self.subTest(column=column), self.assertRaises(ValueError):
                self.check([start, change(enter, column, bad), change(leave, column, bad), end], [start])

    def test_constructor_requires_instance_signature_and_newobj(self):
        rows = self.trace(self.COPY, "0A000003")
        method = self.graph.methods[self.MODULE, self.CTOR]
        for column, bad in ((2, method[2].replace("&", "")), (2, method[2].replace(self.MODULE, "Other")),
                            (4, "InternalCall"), (8, True)):
            old = method[column]
            method[column] = bad
            with self.subTest(column=column), self.assertRaises(ValueError):
                self.check(rows, rows[:1])
            method[column] = old
        edge = self.graph.calls[-1]
        for column, bad in ((2, "call"), (4, "Int32"), (5, self.ABS)):
            self.graph.calls[-1] = change(edge, column, bad)
            with self.subTest(column=column), self.assertRaises(ValueError):
                self.check(rows, rows[:1])


if __name__ == "__main__":
    unittest.main()
