"""Small synthetic diagnostics only. Run from the checkout root with python -B."""
from pathlib import Path
from tempfile import TemporaryDirectory
import csv
import json
import unittest

import priority_dispatch_diff as diff


APP, CORE = diff.APP, diff.CORE_SHA
ENTRY, METHOD, OPERAND = "Case::Run", "06000001", "2B000001"
VISIT = (ENTRY, "IL_0006", "6F", OPERAND, ENTRY, METHOD)
NATIVE = (ENTRY, "IL_0000", "10052", "00000000", ENTRY, METHOD)
ROUTE = ("Type::Call", "IL_0000", "20000", "06000002", ENTRY, METHOD)
ROOT = (ENTRY, APP, METHOD, "IL_0000", OPERAND, CORE, ROUTE[3], ROUTE[0])
INNER = (ENTRY, CORE, ROOT[6], "IL_0001", "06000003", CORE, "06000003", "Help::Work")
SERVICE = (ENTRY, CORE, ROOT[6], "IL_0006", "06000004", CORE, "06000004", "VM::Help")
FIELD = (ENTRY, "IL_000D", "7E", "04000001", ENTRY, METHOD)


def typed(*items, root=ROOT, outcome="return"):
    return [(*root, "enter"), *items, (*root, outcome)]


def rows(items):
    return b"".join(("\t".join(item) + "\n").encode() for item in items)


class DispatchTests(unittest.TestCase):
    def compare(self, before, after, old=(), new=(), *, rules=None):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for tag, audit, managed in (("left", before, old), ("right", after, new)):
                (folder / tag).mkdir()
                (folder / tag / "audit.tsv").write_bytes(rows(audit))
                (folder / tag / "managed.tsv").write_bytes(rows(managed))
            out = folder / "diff"
            diff.compare(folder / "left", folder / "right", out, rules=rules)
            self.summary = json.loads((out / "summary.json").read_bytes())
            self.events = [json.loads(s) for s in (out / "changes.jsonl").read_text().splitlines()]
            self.omitted = (out / "omitted.tsv").read_bytes()
            with (out / "groups.csv").open(encoding="utf8", newline="") as f:
                self.groups = list(csv.DictReader(f))
            return self.summary["status"]

    def test_migration_and_existing_rows_follow_visit_ordinal(self):
        added = typed(*typed(root=INNER), (*SERVICE, "service"))
        old = [VISIT, NATIVE, VISIT, ROUTE, VISIT, NATIVE]
        new = [VISIT, ROUTE] * 3
        self.assertEqual(self.compare(old, new, typed(), added + typed() + added), "ADDITIVE")
        self.assertEqual([x["after"]["occurrence"] for x in self.events], [1, 3])
        self.assertEqual([x["after"]["first"] for x in self.events], [1, 8])
        self.assertEqual(self.events[0]["after"]["last"], 5)
        self.assertEqual(self.events[0]["after"]["nested"], 1)
        self.assertEqual(self.events[0]["after"]["services"], 1)
        self.assertEqual(self.summary["retained_managed_rows"], 2)
        self.assertEqual(self.summary["candidates"], dict(rows=10, direct=2, nested=2,
                         services=2, root_return=2, root_unwind=0, distinct_targets=1, entry_qualified_sites=1))
        self.assertEqual(self.omitted, b"")
        self.assertEqual(len(self.groups), 1)
        self.assertEqual((self.groups[0]["kind"], self.groups[0]["count"]), ("NEW_ROOT", "2"))

    def test_unwind_is_a_distinct_root(self):
        fault = (ENTRY, CORE, ROOT[6], "IL_0007", "00000000", CORE, ROOT[6], ROOT[7], "throw")
        unwind = (*ROUTE[:2], "20001", *ROUTE[3:])
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, unwind],
                                      new=typed(fault, outcome="unwind")), "ADDITIVE")
        self.assertEqual(self.events[0]["after"]["outcome"], "unwind")

    def test_unchanged_legacy_children_are_not_new_roots(self):
        self.assertEqual(self.compare([VISIT, ROUTE], [VISIT, ROUTE], [INNER, ROOT], [INNER, ROOT]), "UNCHANGED")
        self.assertEqual(self.summary["retained_managed_rows"], 2)
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, ROUTE], new=[ROOT]), "REVIEW")
        self.assertEqual(self.events[0]["kind"], "NEW_LEGACY")

    def test_native_renumber_and_delegate_are_review_only(self):
        for code, kind in (("10052", "NATIVE_ID"), ("1000A", "DELEGATE_CHANGE")):
            with self.subTest(code=code):
                changed = (*NATIVE[:2], code, "00000009", *NATIVE[4:])
                self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, changed]), "REVIEW")
                self.assertEqual(self.events[0]["kind"], kind)

    def test_repeated_root_swaps_are_not_offsetting_counts(self):
        data = [VISIT, ROUTE] * 2
        rich = typed((*SERVICE, "service"))
        self.assertEqual(self.compare(data, data, rich + typed(), typed() + rich), "REVIEW")
        self.assertEqual([x["kind"] for x in self.events], ["TREE_CHANGED"] * 2)
        self.assertEqual(self.events[0]["difference"]["before_row"], 2)
        self.assertEqual(self.events[1]["before"]["occurrence"], 2)
        self.assertEqual(self.omitted, b"2\t" + rows([(*SERVICE, "service")]))
        self.assertEqual(self.summary["unmatched_before_rows"], 1)

    def test_missing_physical_visit_is_localized(self):
        old = [VISIT, ROUTE, FIELD, VISIT, ROUTE]
        new = [VISIT, ROUTE, VISIT, ROUTE]
        self.assertEqual(self.compare(old, new, typed() * 2, typed() * 2), "REVIEW")
        self.assertEqual([(x["kind"], x["before"]["visit_row"]) for x in self.events], [("OMITTED_VISIT", 3)])
        self.assertEqual(self.summary["retained_managed_rows"], 4)

    def test_removed_root_keeps_old_row_interval(self):
        self.assertEqual(self.compare([VISIT, ROUTE], [VISIT, NATIVE], typed()), "REVIEW")
        self.assertEqual(self.events[0]["kind"], "REMOVED_ROOT")
        self.assertEqual(self.events[0]["before"]["last"], 2)
        self.assertEqual(self.omitted, b"1\t" + rows([typed()[0]]) + b"2\t" + rows([typed()[1]]))

    def test_missing_or_orphan_managed_frame(self):
        original = [VISIT, ROUTE]
        self.assertEqual(self.compare(original, original, typed(), []), "REVIEW")
        self.assertIn("MISSING_ROOT", [x["kind"] for x in self.events])
        self.assertEqual(self.compare(original, original, typed(), typed() * 2), "REVIEW")
        self.assertIn("ORPHAN_ROOT", [x["kind"] for x in self.events])

    def test_wrong_operand_same_method_does_not_count(self):
        root = (*ROOT[:4], "2B000002", *ROOT[5:])
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, ROUTE], new=typed(root=root)), "REVIEW")
        self.assertNotIn("NEW_ROOT", [x["kind"] for x in self.events])

    def test_bad_native_binding_or_unsupported_events(self):
        wrong = (*NATIVE[:5], "06000007")
        for audit, managed in (([VISIT, wrong], []), ([ROUTE], typed()),
                               ([VISIT, ROUTE], typed()[:-1]), ([VISIT, ROUTE], [(*ROOT, "service")])):
            with self.subTest(audit=audit, managed=managed):
                self.assertEqual(self.compare([VISIT, NATIVE], audit, new=managed), "INVALID")
                self.assertIn("error", self.summary)

    def test_missing_dispatch_is_recorded_at_its_prior_row(self):
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT]), "REVIEW")
        self.assertEqual(self.events[0]["kind"], "OMITTED_DISPATCH")
        self.assertEqual(self.events[0]["before"]["dispatch_row"], 2)
        self.assertEqual(self.events[0]["before"]["dispatch"], list(NATIVE))

    def test_unmatched_historical_root_is_dumped(self):
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, NATIVE], typed()), "REVIEW")
        self.assertEqual(self.events[0]["kind"], "ORPHAN_ROOT")
        self.assertEqual(self.summary["unmatched_before_rows"], 2)

    def test_wrong_image_or_outcome(self):
        wrong = (*ROOT[:5], "0" * 64, *ROOT[6:])
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, ROUTE], new=typed(root=wrong)), "INVALID")
        unwind = (*ROUTE[:2], "20001", *ROUTE[3:])
        self.assertEqual(self.compare([VISIT, NATIVE], [VISIT, unwind], new=typed()), "REVIEW")
        self.assertNotIn("NEW_ROOT", self.summary["changes"])

    def test_physical_order_shift_with_identical_entry(self):
        first = [VISIT, NATIVE, FIELD]
        second = [FIELD, VISIT, NATIVE]
        self.assertEqual(self.compare(first, second), "REVIEW")
        self.assertIn("VISIT_SHIFT", self.summary["changes"])

    def test_fresh_output_and_required_streams(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            with self.assertRaisesRegex(ValueError, "refuse to replace"):
                diff.compare(folder, folder, folder)
            with self.assertRaisesRegex(ValueError, "missing capture"):
                diff.compare(folder, folder, folder / "diff")
            self.assertFalse((folder / "diff").exists())

    def test_same_token_in_different_known_image_is_a_changed_tree(self):
        from priority_joint import VB_SHA
        root = (*ROOT[:5], VB_SHA, *ROOT[6:])
        self.assertEqual(self.compare([VISIT, ROUTE], [VISIT, ROUTE], typed(), typed(root=root)), "REVIEW")
        self.assertEqual(self.groups[0]["kind"], "TREE_CHANGED")
        self.assertEqual((self.groups[0]["old_image"], self.groups[0]["new_image"]), (CORE, VB_SHA))

    def test_new_dispatch_without_prior_handler_is_not_a_migration(self):
        self.assertEqual(self.compare([VISIT], [VISIT, ROUTE], new=typed()), "REVIEW")
        self.assertEqual(self.events[0]["kind"], "ADDED_DISPATCH")
        self.assertEqual(self.summary["candidates"]["direct"], 0)

    def test_empty_or_invalid_operand_stream(self):
        bad = (*VISIT[:3], "2B000000", *VISIT[4:])
        for data in ([], [bad, NATIVE]):
            with self.subTest(data=data):
                self.assertEqual(self.compare(data, data), "INVALID")


if __name__ == "__main__":
    unittest.main()
