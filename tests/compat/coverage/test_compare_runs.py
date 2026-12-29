"""Small integrity checks for the TASK-053 worklist comparison."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
from compare_runs import FIELDS, compare, digest, write


class CompareRuns(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.before = root / "before"
        self.after = root / "after"
        self.index = root / "evidence.csv"
        self.first = dict(zip(FIELDS, ("Assembly", "Type", "method", "Method", "(I4)")))
        self.first.update(task="TASK-026", scope="public", specialty="", evidence="NO_CASE_INDEX")
        self.second = dict(self.first, signature="(I8)")
        self.case = dict(self.first, level="MANAGED_CASE", source="case", caller="Type::Call", site="IL_0001")

    def prepare(self, *, after=None, case=None, pack="10.0.14"):
        write(self.index, [case or self.case], list(self.case))
        for directory, missing, count, version in (
            (self.before, [self.first, self.second], 0, "10.0.14"),
            (self.after, [after or self.second], 1, pack),
        ):
            directory.mkdir()
            worklist = directory / "members.csv"
            write(worklist, missing, list(self.first))
            summary = dict(reference_pack=version, managed_keys=count,
                           priority_without_managed_index=len(missing),
                           public_without_managed_index=len(missing), protected_without_managed_index=0,
                           missing_members_sha256=digest(worklist), evidence_sha256=digest(self.index))
            (directory / "summary.json").write_text(json.dumps(summary), encoding="utf-8")

    def run_comparison(self):
        return compare(self.before, self.after, self.index)

    def test_overloads(self):
        self.prepare()
        tasks, added = self.run_comparison()
        self.assertEqual(len(tasks), 10)
        self.assertEqual([row["signature"] for row in added], ["(I4)"])

    def test_component_only(self):
        self.prepare(case=dict(self.case, level="COMPONENT_CASE"))
        self.assertRaises(ValueError, self.run_comparison)

    def test_wrong_overload(self):
        self.prepare(case=dict(self.case, signature="(I8)"))
        self.assertRaises(ValueError, self.run_comparison)

    def test_reassigned(self):
        self.prepare(after=dict(self.second, task="TASK-027"))
        self.assertRaises(ValueError, self.run_comparison)

    def test_digest(self):
        self.prepare()
        self.index.write_bytes(self.index.read_bytes() + b"\n")
        self.assertRaises(ValueError, self.run_comparison)

    def replace_summary(self, directory, **changes):
        path = directory / "summary.json"
        summary = json.loads(path.read_bytes())
        summary.update(changes)
        path.write_text(json.dumps(summary), encoding="utf-8")

    def test_managed_scope_substitution(self):
        self.prepare()
        self.replace_summary(self.after, managed_keys=0, protected_managed_keys=1)
        self.assertRaisesRegex(ValueError, "public managed", self.run_comparison)

    def test_priority_total(self):
        self.prepare()
        self.replace_summary(self.before, priority_without_managed_index=0)
        self.assertRaisesRegex(ValueError, "priority", self.run_comparison)

    def test_contradictory_witnesses(self):
        self.prepare()
        duplicate = dict(self.case, scope="protected")
        self.index.unlink()
        write(self.index, [self.case, duplicate], list(self.case))
        self.replace_summary(self.after, evidence_sha256=digest(self.index))
        self.assertRaisesRegex(ValueError, "conflicting", self.run_comparison)

    def test_changed_pack(self):
        self.prepare(pack="10.0.10")
        self.assertRaises(ValueError, self.run_comparison)

    def test_new_gap(self):
        self.prepare(after=dict(self.second, signature="(R4)"))
        self.assertRaises(ValueError, self.run_comparison)


if __name__ == "__main__":
    unittest.main()
