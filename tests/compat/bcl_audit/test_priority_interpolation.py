"""Offline checks for NY4. Python 3.11+ from the checkout root, exit 0 on success.

python -B tests/compat/bcl_audit/test_priority_interpolation.py -v
Add --archive DIR to exercise 18 mutations of an existing compact projection.
"""
from argparse import ArgumentParser
from pathlib import Path
import shutil
import sys
import tempfile
from types import SimpleNamespace
from unittest import TestCase, main

import priority_interpolation as audit
from interpolation_observations import classify, reconcile
from interpolation_routes import (
    CONVERT, END, OBJECT, OVERRIDE, SLICE, Target, constrain, match_route, observer, variants,
)
from joint_report import FILES, records


VISIT = ("App::Format", "IL_0000", "28", "0A000001", "App::Run", "06000001")


def route(kind, sub, owner="App::Format"):
    return owner, "IL_0000", kind, sub, *VISIT[4:]


def line(row):
    return ("\t".join(row) + "\n").encode()


def target(token, handler="", instantiation=""):
    return Target(token, token, "test", instantiation, "", handler)


class App:
    type_name = "DefaultInterpolatedStringHandler"
    assembly = "System.Runtime"
    call = "UnsafeOnCompleted"
    prefix = bytes.fromhex("fe1607030001")

    def method(self, method):
        return SimpleNamespace(full_name=VISIT[0], code=self.prefix + bytes.fromhex("6f0100000a"))

    def row(self, table, rid):
        return {1: (6, 1, 2), 35: (0, 0, 0, 0, 0, 0, 3)}[table]

    def string(self, index):
        return {1: self.type_name, 2: "System.Runtime.CompilerServices", 3: self.assembly}[index]

    def reference(self, operand):
        if operand == "0A00005D":
            return "ToString", "20000e", ""
        return self.call, "", ""

    def site(self, method, site, operand):
        return "280100000a", self.reference(operand)


class RouteTests(TestCase):
    def test_root_requires_its_exact_prior_sub_id(self):
        entry = target(END, "00000006")
        managed = route("20000", END)
        match_route(entry, VISIT, route("10099", "00000006"), managed)
        for old in (route("10099", "00000007"), route("1000A", "00000006"), route("20000", END)):
            with self.assertRaises(ValueError):
                match_route(entry, VISIT, old, managed)

    def test_create_overloads_share_the_same_handler(self):
        checked = target("060009B1", "00000007")
        for wrong in (route("20000", "060009B2"), route("20001", "060009B1")):
            with self.assertRaises(ValueError):
                match_route(checked, VISIT, route("10099", "00000007"), wrong)

    def test_missing_native_literal(self):
        old = route("10099", "00000001")
        append = target("060082BB", old[3])
        match_route(append, VISIT, old, old)
        with self.assertRaises(ValueError):
            match_route(append, VISIT, old, route("20000", "060082BB"))

    def test_wrong_caller_or_entry(self):
        old = route("10099", "00000006")
        for wrong in (("Other::Format", *old[1:]), (*old[:4], "Wrong::Entry", old[5])):
            with self.assertRaises(ValueError):
                match_route(target(END, "00000006"), VISIT, wrong, route("20000", END))

    def test_generic_sub_ids_follow_argument(self):
        row = {"tokens": "060082BC", "signature": "cc=30 arity=1", "handler_ids": "Interpolated/00000028"}
        choices = dict(variants(row))
        self.assertEqual(choices["method<Int32>"], "00000028")
        self.assertEqual(choices["method<String>"], "0000002E")
        self.assertEqual(len(choices), 13)
        with self.assertRaises(ValueError):
            match_route(target(row["tokens"], choices["method<Int32>"]), VISIT,
                        route("10099", "0000002E"), route("10099", "0000002E"))

    def test_same_span_definition_different_closures(self):
        char = target(CONVERT, "", "valuetype [System.Runtime]System.Span`1<Char>")
        good, wrong = route("10094", "00000003"), route("10087", "00010000")
        match_route(char, VISIT, good, good)
        with self.assertRaises(ValueError):
            match_route(char, VISIT, wrong, wrong)

    def test_retained_slice_can_unwind(self):
        before = route("20001", SLICE)
        match_route(target(SLICE), VISIT, before, before)
        with self.assertRaises(ValueError):
            match_route(target(SLICE), VISIT, before, route("20000", SLICE))

    def test_constrained_slot_excludes_unrelated_virtual_calls(self):
        app = App()
        visit = (VISIT[0], "IL_0006", "6F", "0A00005D", *VISIT[4:])
        self.assertTrue(constrain(app, visit))
        app.type_name = "AnotherHandler"
        self.assertFalse(constrain(app, visit))
        app = App()
        app.prefix = bytes(6)
        self.assertFalse(constrain(app, visit))
        app = App()
        app.assembly = "Different.Runtime"
        with self.assertRaises(ValueError):
            constrain(app, visit)

    def test_only_existing_unsafe_observer_changes_cross_predecessor(self):
        before = line(route("100BA", "00000044"))
        after = line(route("100BA", "00000052"))
        self.assertEqual(observer(App(), line(VISIT), before, after)[-1], "00000052")
        with self.assertRaises(ValueError):
            observer(App(), line(VISIT), before, line(route("100BA", "00000053")))
        app = App()
        app.call = "OnCompleted"
        with self.assertRaises(ValueError):
            observer(app, line(VISIT), before, after)


class AttributionTests(TestCase):
    def test_services_stay_separate_even_with_method_body(self):
        self.assertEqual(classify("06008364", 0, 0, 0, 0, 50, 0, 5), "SERVICE")
        with self.assertRaises(ValueError):
            classify("06008364", 0, 0, 50, 50, 0, 0, 5)

    def test_mixed_conversion_needs_all_direct_witnesses(self):
        self.assertEqual(classify(CONVERT, 0, 0, 50, 50, 0, 0, 1117), "MIXED")
        for dropped in (0, 992):
            with self.assertRaises(ValueError):
                classify(CONVERT, 0, 0, 50, 50, 0, 0, dropped)

    def test_existing_slice_not_new_definition(self):
        self.assertEqual(classify(SLICE, 678, 0, 50, 50, 0, 0, 0), "RETAINED_AND_ADDED_IL")
        with self.assertRaises(ValueError):
            classify(SLICE, 0, 0, 50, 50, 0, 0, 0)

    def test_slot_does_not_credit_an_executed_override(self):
        self.assertNotEqual(OBJECT, OVERRIDE)
        self.assertEqual(classify(OVERRIDE, 0, 0, 0, 0, 0, 5, 0), "CONSTRAINED_NATIVE")
        with self.assertRaises(ValueError):
            classify(OVERRIDE, 0, 5, 0, 5, 0, 5, 0)

    def test_predecessor_preserves_events_but_not_dispatch(self):
        self.assertEqual(audit.HISTORY["Y45/managed.tsv"], audit.NY3[1])
        self.assertNotEqual(audit.HISTORY["Y45/audit.tsv"], audit.NY3[0])


def check_archive(folder):
    """Truncate isolated copies, then alter individual visits in memory past the digest boundary."""
    audit.verify(folder)
    case = TestCase()
    with tempfile.TemporaryDirectory() as work:
        copy = Path(work) / "evidence"
        (copy / "joint").mkdir(parents=True)
        for name in (*audit.PROOF, "predecessor.sha256", "observations.sha256", *("joint/" + f for f in FILES)):
            shutil.copyfile(folder / name, copy / name)
        audit.verify(copy)
        for name in ("predecessor.sha256", "observations.sha256", *audit.PROOF, "joint/definitions.csv.gz",
                     "joint/edges.csv.gz", "joint/events.tsv.gz", "joint/roots.csv.gz", "joint/summary.json"):
            path = copy / name
            original = path.read_bytes()
            path.write_bytes(original[:-1])
            with case.assertRaises((OSError, EOFError, ValueError), msg=name):
                audit.verify(copy)
            path.write_bytes(original)
        audit.verify(copy)

    calls = list(records(folder / "calls.csv.gz"))
    roots = list(records(folder / "joint/roots.csv.gz"))
    reconcile(calls, roots)
    for token, changes in (
            (OVERRIDE, {"slot": OVERRIDE}), (CONVERT, None), ("06001A95", {"ny4_route": "20000"}),
            ("060009B1", {"ny4_id": "060009B2"}), (END, {"audit_rows": "978104 978104"}),
            (CONVERT, {"instantiation": "valuetype [System.Runtime]System.Span`1<Char>"}),
            ("060082B9", {"caller_method": "06000001"})):
        bad = calls.copy()
        pos = next(i for i, row in enumerate(bad) if row["method"] == token
                   and (not changes or any(row[k] != v for k, v in changes.items())))
        if changes:
            bad[pos] = {**bad[pos], **changes}
        else:
            bad.pop(pos)
        with case.assertRaises(ValueError, msg=(token, changes)):
            reconcile(bad, roots)
    print("PASS 11 truncated archive copies and 7 altered route projections")


if __name__ == "__main__":
    parser = ArgumentParser(add_help=False)
    parser.add_argument("--archive", type=Path)
    options, rest = parser.parse_known_args()
    if options.archive:
        check_archive(options.archive)
    main(argv=[sys.argv[0], *rest])
