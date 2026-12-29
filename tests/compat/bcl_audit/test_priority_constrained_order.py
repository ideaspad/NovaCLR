"""Counterexamples for physical constrained returns. No host or .NET SDK is needed."""
from collections import Counter
from itertools import chain
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import priority_constrained_order as batch
from priority_constrained_records import (Binding, CONTROLS, FLOAT_CALL, dispatch, edges, managed, targets,
                                          visit)


def fixture():
    # These positions belong to the pinned Priority image. The integration
    # replay obtains them independently from the metadata tool.
    lines = (
        "GenericPositive 060013C6 IL_0002 2B00045F Positive 060013C5 1B0000AD IL_002B "
        "0A00388F Sign 06003277 060016AB IL_0001 0600068C",
        "GenericRange 060013C2 IL_0003 2B00045D Range 060013C1 1B0000AD IL_0024 "
        "0A00349F Min 06003274 060016A9 IL_0002 06000675",
        "GenericRange 060013C2 IL_0003 2B00045D Range 060013C1 1B0000AD IL_0047 "
        "0A00388B Max 06003271 060016A7 IL_0002 06000667",
    )
    return {item.name: item for item in (Binding(*row.split()) for row in lines)}


def streams(mapping):
    expected = {data[0]: service for service, data in edges()}
    before, after, added = [], [], []
    for name in ("Sign", "Min"):
        for i in range(5):
            before.append(mapping[name].outer())
            after.append(mapping[name].outer())
            if name == "Sign" and i == 3:
                continue
            for key in ([name] if name == "Sign" else ["Min", "Max"]):
                row = mapping[key]
                before.extend((row.call(), expected[row.call()]))
                after.extend((row.call(), row.returned()))
                added.extend(row.rows())
    for row, count in CONTROLS.items():
        before.extend([FLOAT_CALL, row] * count)
        after.extend([FLOAT_CALL, row] * count)
    retained = [line.replace(b"NumericWide32Cases::", b"Other::")
                for binding in mapping.values() for line in binding.rows()]
    return before, after, retained, added


class OrderEvidence(unittest.TestCase):
    def setUp(self):
        self.mapping = fixture()
        self.before, self.after, self.kept, self.extra = streams(self.mapping)

    def check(self, extra):
        return managed(iter(self.kept), iter(self.kept + extra), self.mapping, self.extra)

    def test_success(self):
        self.assertEqual(dispatch(self.before, self.after, self.mapping), self.extra)
        old, added, kept = self.check(self.extra)
        self.assertEqual((old.total(), added.total(), kept), (6, 28, 6))
        for binding in self.mapping.values():
            self.assertEqual(old[binding.slot] + added[binding.slot], 0)

    def test_wrong_dispatch(self):
        for field, bad in enumerate((b"System.Int32::Min", b"IL_0025", b"20001", b"06003277",
                                     b"Other::GenericPositive", b"060013C6")):
            altered = self.after.copy()
            parts = altered[2].rstrip(b"\n").split(b"\t")
            self.assertNotEqual(parts[field], bad)
            parts[field] = bad
            altered[2] = b"\t".join(parts) + b"\n"
            with self.subTest(field=field), self.assertRaises(ValueError):
                dispatch(self.before, altered, self.mapping)

    def test_displaced_or_lost_control(self):
        for where in (0, 1, 2, -1):
            old, new = self.before.copy(), self.after.copy()
            del old[where], new[where]
            with self.subTest(where=where), self.assertRaises(ValueError):
                dispatch(old, new, self.mapping)

    def test_same_totals_wrong_invocation(self):
        # Move the fourth skipped call to the fifth input while preserving
        # the aggregate dispatch and return counts in both captures.
        for rows in (self.before, self.after):
            outer = self.mapping["Sign"].outer()
            last = len(rows) - 1 - rows[::-1].index(outer)
            rows.insert(last + 2, rows.pop(last))
        with self.assertRaises(ValueError):
            dispatch(self.before, self.after, self.mapping)

    def test_split_child(self):
        displaced = [self.extra[0], self.kept[0], *self.extra[1:], *self.kept[1:]]
        with self.assertRaises(ValueError):
            managed(iter(self.kept), iter(displaced), self.mapping, self.extra)

    def test_prefix_as_call(self):
        old, new = self.before.copy(), self.after.copy()
        old[1] = new[1] = old[1].replace(b"IL_002B", b"IL_0025")
        with self.assertRaises(ValueError):
            dispatch(old, new, self.mapping)

    def test_origin_and_target(self):
        for i in (0, 1):
            for field in range(8):
                mutated = self.extra.copy()
                tokens = mutated[i].rstrip(b"\n").split(b"\t")
                tokens[field] = (b"0" * len(tokens[field])) if field in (1, 5) else b"06003277"
                mutated[i] = b"\t".join(tokens) + b"\n"
                with self.subTest(row=i, field=field), self.assertRaises(ValueError):
                    self.check(mutated)

    def test_order_and_cardinality(self):
        rows = self.extra
        for changed in (rows[::-1], rows[1:], rows[:-1], rows + rows[0:2], [rows[1], rows[0], *rows[2:]]):
            with self.assertRaises(ValueError):
                self.check(changed)
        with self.assertRaises(ValueError):
            managed(iter(self.kept[:-1]), iter(self.kept + self.extra), self.mapping, self.extra)

    def test_service_is_never_a_body(self):
        for event in (b"service", b"throw", b"unwind", b"return"):
            candidate = self.extra[1][:-1] + b"\t" + event + b"\n"
            with self.subTest(event=event), self.assertRaises(ValueError):
                self.check([self.extra[0], candidate, *self.extra[2:]])
            counts = Counter()
            visit(candidate, targets(self.mapping), counts)
            self.assertFalse(counts)

    def test_same_rid_in_wrong_image(self):
        counts = Counter()
        row = self.extra[1].split(b"\t")
        row[5] = row[1]
        visit(b"\t".join(row), targets(self.mapping), counts)
        self.assertFalse(counts)

    def test_slot_must_not_execute(self):
        binding = self.mapping["Max"]
        row = binding.rows()[1].replace(b"NumericWide32Cases::", b"Other::")
        row = row.replace(binding.concrete.encode(), binding.slot.encode())
        row = row.replace(b"System.Int32", batch.INTERFACE.encode())
        with self.assertRaises(ValueError):
            managed(chain(self.kept, [row]), chain(self.kept, [row], self.extra), self.mapping, self.extra)

    def project(self, change=None):
        old, added, _ = self.check(self.extra)
        records = {}
        for binding in self.mapping.values():
            for token in (binding.slot, binding.concrete, binding.helper):
                slot = token == binding.slot
                native = " ".join(batch.FLOAT_IDS) if binding.name == "Min" else (
                    "GenericNumber/" + ("00000047" if binding.name == "Max" else "0000004D"))
                records[token] = dict(name=binding.name, task="TASK-034", static="IL", tokens=token,
                                      before="UNKNOWN", after="NATIVE" if slot else "ORIGINAL",
                                      handler_ids=native if slot else "")
        if change:
            change(old, added, records)
        with tempfile.TemporaryDirectory() as folder, patch.object(
                batch, "checked_declarations", return_value=(list(records.values()), records)):
            totals = batch.project(None, self.mapping, old, added, Path(folder))
            self.assertEqual((totals["ORIGINAL"], totals["NATIVE"], totals["UNKNOWN"]), ("6", "1", "2"))
            changes = list(batch.rows(Path(folder) / "changes.csv"))
            self.assertEqual([(r["name"], r["after"]) for r in changes],
                             [("Max", "UNKNOWN"), ("Sign", "UNKNOWN")])
            observed = list(batch.rows(Path(folder) / "observed-calls.csv"))
            self.assertEqual([int(r["implementation_added"]) for r in observed], [5, 5, 4])
            self.assertEqual([int(r["retained_other_visits"]) for r in observed], [0, 10, 0])
            self.assertTrue(all(r["slot_body_returns"] == "0" for r in observed))

    def test_exact_registration(self):
        self.project()

    def test_misattributed_declaration(self):
        edge = self.mapping["Max"]
        for mutate in (lambda old, _, rows: old.pop(edge.concrete),
                       lambda old, _, rows: old.pop(edge.helper),
                       lambda _, new, rows: new.update({edge.slot: 1}),
                       lambda _, new, rows: new.update({edge.helper: 1}),
                       lambda _, new, rows: rows[edge.slot].update(after="ORIGINAL"),
                       lambda _, new, rows: rows[edge.slot].update(handler_ids="GenericNumber/0000004A")):
            with self.assertRaises(ValueError):
                self.project(mutate)


if __name__ == "__main__":
    unittest.main()
