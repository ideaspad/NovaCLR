"""Parser regressions and optional compact corruption tests. Run with -v [--archive ARCHIVE]."""
from argparse import ArgumentParser
from pathlib import Path
import shutil
import tempfile
import unittest

import priority_execution_paths as audit
from linked_events import parse_events
from priority_virtual_calls import CORE, CTOR, FAULT
from priority_path_controls import check_change


APP = "a" * 64
ROOT = ("Test::Run", APP, "06000001", "IL_0001", "2B000165", CORE, "060082BD", "Handler::AppendFormatted")
VIRTUAL = (ROOT[0], CORE, ROOT[6], "IL_0034", "06000AC7", CORE, "06000882", "System.RuntimeType::get_IsEnum")
PARENT = (FAULT[0], APP, "06001351", "IL_0001", "0A00374D", CORE, "06001ADD", "System.Nullable::GetUnderlyingType")
CHECK = (FAULT[0], CORE, PARENT[6], "IL_0006", FAULT[2], CORE, FAULT[2], "System.ArgumentNullException::ThrowIfNull")
BINDINGS = {"virtual_calls": {VIRTUAL[1:]}, "implicit_faults": {(FAULT, CTOR)}}
ARCHIVE = None


def pair(root, *children, outcome="return"):
    return [(*root, "enter"), *children, (*root, outcome)]


def null_calls(*children):
    thrown = pair(FAULT, *children, outcome="unwind")
    return pair(PARENT, *pair(CHECK, *thrown, outcome="unwind"), outcome="unwind")


class ParserTests(unittest.TestCase):
    def reject(self, rows, message, **opts):
        with self.assertRaisesRegex(ValueError, message):
            list(parse_events(rows, **opts))

    def test_default_rejects_local_mismatch(self):
        self.reject(pair(ROOT, *pair(VIRTUAL)), "invalid local MethodDef")

    def test_binding_retains_slot_and_target(self):
        rows = pair(ROOT, *pair(VIRTUAL))
        tree, = parse_events(rows, **BINDINGS)
        self.assertEqual([(*event.row, event.event) for event in tree.events()], rows)

    def test_binding_is_exact(self):
        for index, value in ((3, "IL_0035"), (4, "06000AC8"), (5, APP), (6, "06000888"), (7, "Type::Other")):
            changed = list(VIRTUAL)
            changed[index] = value
            with self.subTest(index=index):
                self.reject(pair(ROOT, *pair(changed)), "invalid local MethodDef", **BINDINGS)

    def test_virtual_not_service(self):
        self.reject(pair(ROOT, (*VIRTUAL, "service")), "invalid local MethodDef", **BINDINGS)

    def test_default_requires_fault(self):
        self.reject(null_calls(*pair(CTOR)), "without a propagating throw")

    def test_implicit_keeps_raw_rows(self):
        rows = null_calls(*pair(CTOR))
        tree, = parse_events(rows, **BINDINGS)
        self.assertEqual([(*item.row, item.event) for item in tree.events()], rows)
        self.assertEqual(tree.outcome, "unwind")

    def test_missing_or_extra_constructor(self):
        for children in ([], pair(CTOR) * 2, [(*CTOR, "service")]):
            with self.subTest(children=len(children)):
                self.reject(null_calls(*children), "without a propagating throw", **BINDINGS)

    def test_constructor_must_match_site(self):
        changed = (*CTOR[:3], "IL_0002", *CTOR[4:])
        self.reject(null_calls(*pair(changed)), "without a propagating throw", **BINDINGS)

    def test_fault_entry_is_exact(self):
        self.reject([("Other::Call", *row[1:]) for row in null_calls(*pair(CTOR))],
                    "without a propagating throw", **BINDINGS)

    def test_unpaired_virtual_exit(self):
        self.reject(pair(ROOT, (*VIRTUAL, "enter")), "unmatched typed exit", **BINDINGS)

    def test_unrelated_instantiation(self):
        with self.assertRaisesRegex(ValueError, "wrong AppendFormatted"):
            check_change((), ROOT[6], "0a0109", ("", "", "10099", "00000028"),
                         ("", "", "20000", ROOT[6]))

    def test_property_slot_is_not_implementation(self):
        with self.assertRaisesRegex(ValueError, "wrong migrated implementation"):
            check_change(("", "", "6F"), "06000A9B", "", ("", "", "100E6", "0000001F"),
                         ("", "", "20000", "06000A9B"))

    def test_null_unwind_is_observed(self):
        with self.assertRaisesRegex(ValueError, "wrong Nullable route"):
            check_change(("", "", "28", "", FAULT[0]), PARENT[6], "", ("", "", "10093", "0000000D"),
                         ("", "", "20000", PARENT[6]))


class CompactTests(unittest.TestCase):
    def test_compact(self):
        if ARCHIVE is None:
            self.skipTest("specify --archive for the compact proof")
        summary = audit.verify(ARCHIVE)
        self.assertEqual(summary["records"]["added_roots"], 85)
        self.assertEqual(summary["added"]["throw"], 0)
        self.assertEqual(summary["added"]["unwind"], 15)

    def test_damage_every_file(self):
        if ARCHIVE is None:
            self.skipTest("specify --archive for the compact proof")
        with tempfile.TemporaryDirectory() as work:
            out = Path(work) / "archive"
            shutil.copytree(ARCHIVE, out)
            files = sorted(p for p in out.rglob("*") if p.is_file())
            self.assertEqual(len(files), 14)
            for path in files:
                with self.subTest(path=path.relative_to(out)):
                    original = path.read_bytes()
                    path.write_bytes(original[:-1])
                    with self.assertRaises((ValueError, OSError, EOFError)):
                        audit.verify(out)
                    path.write_bytes(original)
            audit.verify(out)


if __name__ == "__main__":
    parser = ArgumentParser(add_help=False)
    parser.add_argument("--archive", type=Path)
    args, rest = parser.parse_known_args()
    ARCHIVE = args.archive
    unittest.main(argv=[__file__, *rest])
