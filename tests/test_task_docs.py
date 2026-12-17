"""Exercise task handover rules with synthetic documents in a temporary folder."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import check_docs


class TaskDocsTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="NovaCLR task docs ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.tasks = self.root / "tasks"
        self.tasks.mkdir()
        (self.tasks / "record.md").write_text("# Test record\n", encoding="utf-8")
        self.link = "[复验证据](record.md)"

    def verify(self, status, content):
        task_file = self.tasks / "TASKS.md"
        task_file.write_text(
            f"| TASK-100 | example | {status} | none |\n\n## TASK-100 example\n\n{content}\n",
            encoding="utf-8")
        # Use the real template, but keep all evidence paths inside this fixture.
        with patch.object(check_docs, "ROOT", self.root):
            check_docs.check_task_readiness(task_file)

    def test_done_accepts_local_record_with_completed_item(self):
        self.verify("DONE", "- [x] tested\n" + self.link)

    def test_done_rejects_missing_or_example_only_evidence(self):
        for body in ["- [x] tested", f"`{self.link}`", f"```md\n{self.link}\n```"]:
            with self.subTest(body=body), self.assertRaisesRegex(ValueError, "TASK-100: missing"):
                self.verify("DONE", body)

    def test_done_rejects_invalid_evidence_files(self):
        (self.tasks / "empty.md").touch()
        for path in ["TASKS.md", "#heading", "missing.md", "empty.md", "https://example.org"]:
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, "TASK-100: invalid"):
                self.verify("DONE", f"[复验证据]({path})")

    def test_done_rejects_open_item(self):
        with self.assertRaisesRegex(ValueError, "TASK-100: DONE task has unchecked items"):
            self.verify("DONE", self.link + "\n  - [ ] pending")

    def test_evidence_alone_cannot_replace_a_brief(self):
        for status in ["READY", "ACTIVE"]:
            with self.subTest(status=status), self.assertRaisesRegex(ValueError, "missing task brief"):
                self.verify(status, self.link)

    def test_todo_does_not_require_delivery_evidence(self):
        self.verify("TODO", "- [ ] planned")


if __name__ == "__main__":
    unittest.main()
