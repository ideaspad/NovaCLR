"""Synthetic rejection cases for priority_span_history, Python 3.11+.

From the checkout root run python -B tests/compat/bcl_audit/test_priority_span_history.py
No hosts, SDK or historical captures are needed. A failed assertion exits nonzero.
"""
from hashlib import sha256
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest

from priority_readonly import LENGTH, RO, declaration, priority, signed, wire
import priority_closed_calls as closed
import priority_span_history as history


def example(element="Byte", raw="0A000123", method="06000100"):
    decl = declaration(LENGTH)
    call = dict(identity=decl["assembly_identity"], type=RO, name="get_Length", op="28",
                signature="cc=20 arity=0 required=0 ()->Int32", token=raw, method=method,
                caller="Demo::Helper", site="IL_000A", instantiation=f"valuetype [System.Runtime]{RO}<{element}>")
    stamp = [call["caller"], call["site"], call["op"], raw, "Cases::A", method, priority.site(call)[3]]
    return call, stamp


def dispatch(site, code="20000", operand=LENGTH):
    caller, il, _, _, entry, method = site.trace
    return wire((site.target if code.startswith("2") else caller, il, code, operand, entry, method))


def evidence(site):
    return [wire((*site.frame, "enter")), wire((*site.frame, "return"))]


def observed(sites, audit, managed):
    return closed.observe(audit, managed, sites, history.HANDLERS)


class BindingTests(unittest.TestCase):
    def setUp(self):
        self.declarations = {LENGTH: declaration(LENGTH)}

    def test_unlisted_nested_type_and_two_entries(self):
        element = "class [System.Runtime]Example.Pair" + chr(96) + "2<Int32,String>"
        call, first = example(element)
        second = [*first]
        second[4] = "Cases::B"
        sites = closed.bind(self.declarations, [call], [first, second])
        self.assertEqual({s.element for s in sites.values()}, {element})
        self.assertEqual(len(sites), 2)
        self.assertEqual(len({s.physical for s in sites.values()}), 1)

    def test_reject_unresolved_or_wrong_type(self):
        for element in ("!0", "!!1", "Int32,Char", "", "Int32>", "class [Runtime]T<!0>"):
            with self.subTest(element=element), self.assertRaises(ValueError):
                call, stamp = example(element)
                closed.bind(self.declarations, [call], [stamp])

    def test_call_and_archive_must_agree(self):
        call, stamp = example()
        for column in range(7):
            if column == 4:
                continue
            wrong = [*stamp]
            wrong[column] += "0"
            with self.subTest(column=column), self.assertRaises(ValueError):
                closed.bind(self.declarations, [call], [wrong])
        for field in ("signature", "identity", "token", "type", "name", "instantiation"):
            wrong = dict(call, **{field: call[field] + "x"})
            with self.subTest(field=field), self.assertRaises(ValueError):
                closed.bind(self.declarations, [wrong], [stamp])

    def test_duplicate_and_memberref_conflict(self):
        first, stamp = example()
        other, stamp2 = example("Char", method="06000200")
        with self.assertRaises(ValueError):
            closed.bind(self.declarations, [first], [stamp, stamp])
        with self.assertRaises(ValueError):
            closed.bind(self.declarations, [first, other], [stamp, stamp2])

    def test_compact_columns_preserve_both_tokens(self):
        for key, fields in history.REPORTS.items():
            with self.subTest(table=key):
                self.assertEqual(len(fields), len(set(fields)))
        self.assertIn("member_ref", history.REPORTS["sites"])
        self.assertIn("token", history.REPORTS["sites"])

    def test_consume_exact_frozen_bytes(self):
        physical = [b"a\n", b"b\n"]
        expected = sha256(b"".join(physical)).hexdigest()
        self.assertEqual(list(history.checked(physical, expected, "stream")), physical)
        for wrong in (physical[:-1], physical * 2, physical[::-1], [b"a\r\n", b"b\n"]):
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                list(history.checked(wrong, expected, "stream"))

    def test_compact_verification_rejects_rehashed_untrusted_report(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder)
            for name, fields in history.REPORTS.items():
                (target / (name + ".csv")).write_text(",".join(fields) + "\n", encoding="utf-8")
            history.manifest(target)
            with self.assertRaisesRegex(ValueError, "wrong Span history manifest"):
                history.verify(target)

    def test_disjoint_and_unfinished_legacy_verifiers_fail_early(self):
        previous = SimpleNamespace(OUTPUTS={"declarations.csv": "a" * 64})
        current = SimpleNamespace(__name__="second", INDEX="b" * 64, AUDIT="PENDING", MANAGED="c" * 64)
        with self.assertRaisesRegex(ValueError, "broken declaration history before second"):
            history.historical_pairs([previous, current])
        current.INDEX = "a" * 64
        with self.assertRaisesRegex(ValueError, "missing historical capture hashes in second"):
            history.historical_pairs([previous, current])
        current.AUDIT = "d" * 64
        self.assertEqual(history.historical_pairs([previous, current]),
                         [(current.AUDIT, current.MANAGED), history.LAST])


class RouteTests(unittest.TestCase):
    def setUp(self):
        byte, first = example()
        char, second = example("Char", "0A000987", "06000111")
        self.sites = closed.bind({LENGTH: declaration(LENGTH)}, [byte, char], [first, second])
        self.first, self.second = wire(first[:6]), wire(second[:6])
        self.byte, self.char = self.sites[self.first], self.sites[self.second]
        self.previous = [self.first, dispatch(self.byte, "10087", "00020000"),
                         self.second, dispatch(self.char, "10094", "00000004")]
        self.audit = [self.first, dispatch(self.byte), *self.previous[2:]]
        self.managed = evidence(self.byte)

    def test_mixed_declaration_and_corrected_ledger(self):
        old = observed(self.sites, self.previous, [])
        new = observed(self.sites, self.audit, self.managed)
        summary = new.by_token()[LENGTH]
        self.assertEqual((summary.native, summary.returns, summary.unwinds), (1, 1, 0))
        self.assertEqual(summary.route, "NATIVE+ORIGINAL")
        self.assertEqual(summary.handlers, "CharSpan/00000004")
        row = dict(declaration(LENGTH), after="ORIGINAL", handler_ids="")
        before = row.copy()
        fixed = history.correct(row, old.by_token(), new.by_token())
        self.assertEqual(row, before)
        self.assertEqual(fixed["after"], "NATIVE+ORIGINAL")
        self.assertEqual(fixed["handler_ids"], "CharSpan/00000004")
        self.assertEqual(fixed["before"], "NATIVE")
        foreign = dict(row, module="Other")
        self.assertEqual(history.correct(foreign, old.by_token(), new.by_token()), foreign)
        self.assertEqual(history.transitions(old, new)[LENGTH]["return"], 1)

    def test_native_and_il_at_same_site(self):
        data = observed(self.sites, self.previous + self.audit, self.managed)
        summary = data.by_token()[LENGTH]
        self.assertEqual((summary.native, summary.returns), (3, 1))
        self.assertEqual(summary.route, "NATIVE+ORIGINAL")
        self.assertEqual(summary.handlers, "Binary/00020000 CharSpan/00000004")

    def test_bad_dispatch_or_incomplete_coverage(self):
        for change in (dispatch(self.byte, operand="06000002"), dispatch(self.byte, "20001"),
                       dispatch(self.byte).replace(b"Cases::A", b"Cases::B"),
                       dispatch(self.byte).replace(b"IL_000A", b"IL_000B"),
                       dispatch(self.byte, "10094", "1234"), dispatch(self.byte, "1FFFF", "00000004")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                observed(self.sites, [self.first, change, *self.audit[2:]], self.managed)
        for data in (self.audit[:-1], self.audit[:-2], self.audit + [self.first]):
            with self.subTest(data=data), self.assertRaises(ValueError):
                observed(self.sites, data, self.managed)

    def test_wrong_root_order_identity_or_return(self):
        for bad in ([], self.managed[:1], self.managed * 2, evidence(self.char),
                    [x.replace(signed.IMAGE.encode(), b"f" * 64) for x in self.managed],
                    [x.replace(b"0A000123", b"0A000124") for x in self.managed]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                observed(self.sites, self.audit, bad)
        both = self.audit[:3] + [dispatch(self.char)]
        with self.assertRaises(ValueError):
            observed(self.sites, both, evidence(self.char) + self.managed)

    def test_handler_drift_counts_and_regression(self):
        before = observed(self.sites, self.previous, [])
        switched = self.previous[:3] + [dispatch(self.char, "10094", "00000005")]
        with self.assertRaises(ValueError):
            history.transitions(before, observed(self.sites, switched, []))
        with self.assertRaises(ValueError):
            history.transitions(before, observed(self.sites, self.previous * 2, []))
        with self.assertRaises(ValueError):
            history.transitions(observed(self.sites, self.audit, self.managed), before)
        with self.assertRaises(ValueError):
            history.transitions(before, observed(self.sites, self.previous[2:] + self.previous[:2], []))

    def test_unmatched_repetition_cannot_hide_behind_an_earlier_visit(self):
        for bad in (self.second.replace(b"Cases::A", b"Cases::B"),
                    self.second.replace(b"0A000987", b"0A000123")):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                observed(self.sites, self.previous + [bad, self.previous[-1]], [])

    def test_cross_check_original_change_table(self):
        before = observed(self.sites, self.previous, [])
        after = observed(self.sites, self.audit, self.managed)
        row = dict(declaration(LENGTH), direct="1", returns="1", unwinds="0")
        history.check_transitions(before, after, [row])
        for bad in ([], [dict(row, direct="0")], [row, row], [dict(row, returns="0", unwinds="1")]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                history.check_transitions(before, after, bad)

    def test_task_denominator_and_unknown_are_preserved(self):
        table = [declaration(LENGTH), dict(declaration(LENGTH), task="TASK-047", after="UNKNOWN")]
        before = observed(self.sites, self.previous, []).by_token()
        after = observed(self.sites, self.audit, self.managed).by_token()
        table[0] = history.correct(table[0], before, after)
        counts = history.by_task(table)
        self.assertEqual(counts[-1], {"task": "TOTAL", "declared": "2", "NATIVE": "0", "ORIGINAL": "0",
                                      "NATIVE+ORIGINAL": "1", "UNKNOWN": "1"})
        with self.assertRaises(ValueError):
            history.by_task([dict(table[0], after="INVALID")])

    def test_nested_length_does_not_become_another_direct_call(self):
        parent = (*self.byte.frame[:6], "06000123", "System.Helper::Read")
        nested = (parent[0], parent[5], parent[6], "IL_0001", "0A000033", *self.byte.frame[5:])
        records = [wire((*parent, "enter")), wire((*nested, "enter")),
                   wire((*nested, "return")), wire((*parent, "return"))]
        outer = wire((parent[7], parent[3], "20000", parent[6], parent[0], parent[2]))
        result = observed(self.sites, [outer, *self.previous], records)
        self.assertEqual(result.by_token()[LENGTH].route, "NATIVE")
        self.assertEqual(result.declaration_routes()[LENGTH], "NATIVE+ORIGINAL")
        self.assertEqual(result.nested.total(), 1)

    def test_malformed_output_never_replaces_previous_result(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "existing"
            with self.assertRaisesRegex(ValueError, "batch-18 ledger"):
                history.run(None, [None] * 9, [None], path)
            self.assertFalse(path.exists())
            path.mkdir()
            marker = path / "original"
            marker.write_bytes(b"unchanged")
            with self.assertRaises(ValueError):
                history.run(None, [], [], path)
            self.assertEqual(marker.read_bytes(), b"unchanged")


if __name__ == "__main__":
    unittest.main()
