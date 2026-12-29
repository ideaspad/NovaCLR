"""Counterexamples for closed Create* calls and declaration classification."""
from collections import Counter
from pathlib import Path
from unittest import TestCase, main
from unittest.mock import patch

import priority_integer_graph as batch
import integer_graph_ledger as index
from integer_graph_sites import BASE, Call, check_route, creator_reference, resolved


class Client:
    def __init__(self):
        self.rows = {
            (43, 1): (3, 1), (10, 1): (12, 1, 2), (27, 1): (3,),
            (1, 32): (6, 2, 3), (35, 1): (10, 0, 0, 0, 0, 4, 4, 5, 0),
        }
        self.blobs = {1: b"\x0a\x01\x1e\x01", 2: b"\x10\x01\x01\x13\x00\x1e\x00",
                      3: b"\x15\x12\x80\x81\x01\x1e\x00", 4: bytes.fromhex("b03f5f7f11d50a3a")}

    def blob(self, index):
        return self.blobs[index]

    def string(self, index):
        return ["", "CreateChecked", "INumberBase" + chr(96) + "1", "System.Numerics", "System.Runtime", ""][index]

    def row(self, table, item):
        return self.rows[table, item]


class ConversionSites(TestCase):
    def setUp(self):
        visit = ("Ex::Convert", "IL_0007", "28", "2B000415", "Ex::User", "06000010")
        self.call = Call(visit, "IL_0001", BASE, "CreateChecked", "!!1", True)
        self.initial = ("Ex::Convert", "IL_0001", "10119", "00006C5A", "Ex::User", "06000010")
        self.final = ("System.Int32::CreateChecked", "IL_0001", "20001", "060016B0", "Ex::User", "06000010")
        self.targets = {("System.Int32", "CreateChecked"): "060016B0"}
        self.root = dict(caller=visit[0], site=visit[1], opcode=visit[2], operand=visit[3], entry=visit[4],
                         caller_method=visit[5], dispatch_site="IL_0001", old_handler="10119", old_id="00006C5A",
                         outcome="20001", method="060016B0", name="System.Int32::CreateChecked")

    def test_reference(self):
        self.assertEqual(creator_reference(Client(), "2B000001")[1:],
                         (BASE, "CreateChecked", "!!1", "class [System.Runtime]" + BASE + "<!!0> method<!!1>"))

    def test_malformed_reference(self):
        for field, bad in ((1, b"\x0a\x01\x1e\x00"), (1, b"\x0a\x02\x08"), (2, b"\x10\x01\x01\x08\x1e\x00"),
                           (3, b"\x15\x12\x80\x81\x01\x1e\x01"), (3, b"\x15\x12\x80\x80\x01\x1e\x00"),
                           (3, b"\x15\x12\x80\x05\x01\x1e\x00")):
            app = Client()
            app.blobs[field] = bad
            with self.subTest(field=field, blob=bad), self.assertRaises(ValueError):
                creator_reference(app, "2B000001")

    def test_wrong_table_and_scope(self):
        with self.assertRaises(ValueError):
            creator_reference(Client(), "0A000001")
        app = Client()
        app.rows[1, 32] = (5, 2, 3)
        with self.assertRaises(ValueError):
            creator_reference(app, "2B000001")

    def test_wrapper_arguments(self):
        outer = ("2B00041E", "Ex::User", "06000010", ("Int32", "Int64"))
        self.assertEqual(resolved(self.call, outer), ("System.Int32", "Int64", outer[0]))
        for wrong in (None, (outer[0], "Other", *outer[2:]), (*outer[:2], "06000011", outer[3]),
                      (*outer[:3], ("Int32",))):
            with self.subTest(outer=wrong), self.assertRaises(ValueError):
                resolved(self.call, wrong)

    def test_unwind_is_still_an_entry(self):
        self.assertEqual(check_route(self.call, "System.Int32", self.initial, self.final,
                                     self.targets, self.root), "GenericNumber/00006C5A")

    def test_wrong_physical_destination(self):
        for position, value in enumerate(("System.Int64::CreateChecked", "IL_0007", "20000", "0600327C",
                                          "Ex::Other", "06000011")):
            wrong = list(self.final)
            wrong[position] = value
            with self.subTest(position=position), self.assertRaises(ValueError):
                check_route(self.call, "System.Int32", self.initial, tuple(wrong), self.targets, self.root)

    def test_mutated_root_or_slot_as_target(self):
        for key in self.root:
            bad = {**self.root, key: "0600327C"}
            with self.subTest(key=key), self.assertRaises(ValueError):
                check_route(self.call, "System.Int32", self.initial, self.final, self.targets, bad)
        redirected = (*self.final[:3], "0600327C", *self.final[4:])
        with self.assertRaises(ValueError):
            check_route(self.call, "System.Int32", self.initial, redirected, self.targets,
                        {**self.root, "method": "0600327C"})

    def test_control_requires_the_original_adapter(self):
        control = Call(self.call.visit, self.call.pc, "System.Decimal", self.call.name, "Int32", True)
        old = (*self.initial[:2], "100C7", "00000000", *self.initial[4:])
        self.assertEqual(check_route(control, control.owner, old, old, {}, None), "Decimal/00000000")
        for new, root in ((self.final, None), (old, self.root), (self.initial, None)):
            with self.assertRaises(ValueError):
                check_route(control, control.owner, old, new, {}, root)


class Classification(TestCase):
    def test_native_original_mixed_unknown(self):
        for visits, handlers, expected in ((0, {"Old"}, "NATIVE"), (4, set(), "ORIGINAL"),
                                           (4, {"Old"}, "NATIVE+ORIGINAL"), (0, set(), "UNKNOWN")):
            row = dict(static="IL", handler_ids="Old", before="NATIVE")
            index.transition(row, 0, visits, handlers)
            self.assertEqual((row["after"], row["handler_ids"]), (expected, " ".join(handlers)))

    def test_non_il_and_wrong_prior_rejected(self):
        for source, old, handlers in (("Abstract", 0, "Old"), ("IL", 0, ""), ("IL", 1, "Old")):
            with self.assertRaises(ValueError):
                index.transition(dict(static=source, before="NATIVE", handler_ids=handlers), old, 5, set())

    def test_service_and_terminals_never_count_twice(self):
        counts = dict(retained_direct="3", retained_nested="5", retained_legacy="7", retained_service="97",
                      retained_return="5", retained_unwind="3", retained_throw="1", retained_rethrow="2")
        self.assertEqual(index.entries(counts, "retained_"), 15)
        counts.update(retained_direct="0", retained_nested="0", retained_legacy="0")
        self.assertEqual(index.entries(counts, "retained_"), 0)

    def test_slot_must_not_execute(self):
        row = dict(module=index.CORE, tokens="0600327C", type=BASE, name="CreateChecked", after="NATIVE",
                   static="IL", handler_ids="Old", signature="cc=10 arity=1 required=1 (!!0)->!0")
        with self.assertRaisesRegex(ValueError, "default body"):
            index.roll([row], Counter(), Counter({0: 5}), {}, {}, {}, {}, {})

    def test_wrong_image_or_service_as_type_control(self):
        row = dict(target=batch.CORE_SHA, method="06000A81", handler="10052", operation="00000000",
                   caller="A", site="IL_0000", opcode="28", operand="0A00003F", entry="A",
                   caller_method="06000001", before="5", after="5")
        for key, value in (("target", batch.VB_SHA), ("handler", "20000"), ("operation", "0000000E"),
                           ("after", "4"), ("method", "06000B35")):
            with patch.object(index, "records", return_value=[{**row, key: value}]), self.assertRaises(ValueError):
                index.type_controls(Path("."), {})

    def test_inconsistent_or_duplicate_bindings(self):
        sample = dict(module=index.CORE, tokens="06000100", kind="method")
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            index.declaration_owners([sample, sample.copy()])
        with self.assertRaisesRegex(ValueError, "wrong declaration table"):
            index.declaration_owners([sample, {**sample, "module": "Other"}])

    def test_false_aggregate_is_insufficient(self):
        prior = 1479578
        summary = dict(inputs={"pair": batch.EXERCISE},
                       records=dict(audit_rows=2912342, before_rows=prior, after_rows=prior + 14540,
                                    added_rows=14540, added_roots=320),
                       added_definitions=81, added_entries=36, physical_sites=50, entry_qualified_sites=59,
                       mixed_definitions=2, direct_signature_witnesses=10362, renumbered=50,
                       delegate_invoke_dispatches=910)
        totals = {"direct": 320, "nested": 6935, "return": 7195, "unwind": 60, "throw": 30,
                  "rethrow": 0, "legacy": 0, "service": 0}
        batch.check_summary({**summary, "added": totals}, summary["inputs"])
        for key in totals:
            mutated = {**totals, key: totals[key] + 1}
            with self.subTest(counter=key), self.assertRaises(ValueError):
                batch.check_summary({**summary, "added": mutated}, summary["inputs"])


if __name__ == "__main__":
    main()
