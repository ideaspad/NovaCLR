"""Offline controls for the TASK-054 starting snapshot. No VM or SDK required."""
from collections import Counter
from contextlib import redirect_stdout
import io
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
import baseline
import by_task
from compare_runs import FIELDS, digest, managed_witnesses, write


class BaselineTests(unittest.TestCase):
    def ledger_row(self, **changes):
        row = dict(zip(by_task.IDENTITY, ("A", "T", "method", "M", "(I4)")))
        row.update(task="TASK-034", observed="NATIVE+ORIGINAL", indexed="1",
                   static="method", tokens="06000001")
        row.update(changes)
        return row

    def test_ledger_counts_intersection_once_and_keeps_overloads(self):
        rows = [self.ledger_row(), self.ledger_row(signature="(I8)", observed="UNKNOWN",
                                                  indexed="0", static="unresolved", tokens="")]
        counts = by_task.group(rows)["TASK-034"]
        self.assertEqual(counts, Counter(declared=2, NATIVE=1, ORIGINAL=1, overlap=1,
                                         UNKNOWN=1, indexed=1, unindexed=1, mapped=1, unresolved=1))

    def test_ledger_rejects_same_declaration_in_different_tasks(self):
        with self.assertRaisesRegex(ValueError, "duplicate declaration"):
            by_task.group([self.ledger_row(), self.ledger_row(task="TASK-040")])

    def test_ledger_csv_preserves_archive_bytes(self):
        counts = by_task.group([self.ledger_row()])
        self.assertEqual(by_task.csv_bytes(counts.items()), (
            b"task,declared,mapped,unresolved,NATIVE,ORIGINAL,overlap,UNKNOWN,"
            b"indexed,unindexed,verified_literals,other\n"
            b"TASK-034,1,1,0,1,1,1,0,1,0,0,0\n"))

    def test_ledger_rejects_route_and_mapping_drift(self):
        for field, value, reason in (("observed", "NATIVE+UNKNOWN", "invalid route"),
                                     ("indexed", "yes", "invalid managed index"),
                                     ("tokens", "", "mapping mismatch"),
                                     ("static", "unresolved", "mapping mismatch")):
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, reason):
                by_task.group([self.ledger_row(**{field: value})])

    def test_frozen_counts_are_not_execution(self):
        output = io.StringIO()
        with patch.object(sys, "argv", ["baseline.py", "--by-task"]), redirect_stdout(output):
            self.assertEqual(baseline.main(), 0)
        report = output.getvalue()
        self.assertIn("declarations=54602 managed_index=30434", report)
        self.assertIn("unindexed=24168 verified_literals=5577 other=18591", report)
        self.assertIn("NovaCLR=NOT_RUN original_IL_hits=UNKNOWN native_replacements=UNKNOWN", report)
        self.assertEqual(report.count("TASK-"), 28)

    def test_index_only_counts_unique_managed_keys(self):
        with TemporaryDirectory() as temp:
            path = Path(temp) / "cases.csv"
            row = dict(zip(FIELDS, ("A", "T", "method", "M", "(I4)")))
            row.update(task="TASK-034", scope="public", level="MANAGED_CASE", source="one")
            rows = [row, dict(row, source="two"), dict(row, signature="(I8)"),
                    dict(row, signature="(U4)", level="COMPONENT_CASE"),
                    dict(row, signature="(U8)", level="REFERENCE_ONLY")]
            write(path, rows, list(row))
            expected = digest(path)
            witnesses = managed_witnesses(path, expected)
            self.assertEqual(sorted(map(len, witnesses.values())), [1, 2])
            path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                managed_witnesses(path, expected)

    def test_counts_preserved_but_owners_changed(self):
        counts = Counter(A=3, B=2)
        indexed = Counter(A=1, B=2)
        missing = Counter(A=1, B=1)
        partition = {"by_task": {k: {"without_index": 1, "verified_literals": 0, "other": 1}
                                 for k in counts}}
        with self.assertRaisesRegex(ValueError, "task totals"):
            baseline.reconcile(counts, indexed, missing, partition)

    def test_constants_cannot_grant_direct_credit(self):
        partition = {"by_task": {"A": {"without_index": 1, "verified_literals": 1, "other": 0}},
                     "direct_credits_added": 1}
        with self.assertRaisesRegex(ValueError, "literal credit"):
            baseline.reconcile(Counter(A=1), Counter(), Counter(A=1), partition)

    def test_missing_archives_do_not_print_counts(self):
        output, errors = io.StringIO(), io.StringIO()
        with TemporaryDirectory() as temp, patch.object(baseline, "ROOT", Path(temp)), \
                patch.object(sys, "argv", ["baseline.py"]), redirect_stdout(output), \
                patch.object(sys, "stderr", errors):
            self.assertEqual(baseline.main(), 1)
        self.assertEqual(output.getvalue(), "")
        self.assertIn("Invalid baseline", errors.getvalue())


if __name__ == "__main__":
    unittest.main()
