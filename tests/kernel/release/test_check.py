"""Synthetic inventory tests only. No runtime or publication evidence is produced."""
import csv
import hashlib
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check  # noqa: E402


def encode(fields, rows):
    output = io.StringIO(newline="")
    writer = csv.DictWriter(output, fieldnames=fields)
    writer.writeheader()
    writer.writerows(rows)
    return output.getvalue().encode("utf-8")


class InventoryTests(unittest.TestCase):
    def blob(self, content):
        name = hashlib.sha256(content).hexdigest()
        (self.root / "blobs" / name).write_bytes(content)
        return name

    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        (self.root / "blobs").mkdir()
        self.plan = []
        for target, group, backend in check.required(check.TARGETS):
            self.plan.append(dict(
                target=target, group=group, backend=backend, case_id="synthetic",
                package=self.blob(f"package-{target}".encode()), patch="10.0.14",
                reference=self.blob(b"reference"), application=self.blob(b"application"),
                implementation=self.blob(f"implementation-{target}".encode()), expected="42",
            ))
        self.plan.append(dict(self.plan[0], case_id="second"))
        self.save_plan()
        self.reports = []
        for item in self.plan:
            row = item.copy()
            row["observed"] = row.pop("expected")
            runner = "review" if row["backend"] == "review" else "NovaCLR"
            raw = self.blob(f"fixture-{row['target']}-{row['backend']}".encode())
            record = {key: row[key] for key in ("target", "package", "backend")}
            record.update(plan=self.pin, runner=runner, raw=raw)
            row.update(plan=self.pin, runner=runner, actual_backend=row["backend"],
                       status="PASS", gaps="0", trace=self.blob(encode(check.RECEIPT, [record])))
            self.reports.append(row)

    def save_plan(self):
        path = self.root / "plan.csv"
        path.write_bytes(encode(check.PLAN, self.plan))
        self.pin = check.digest(path)

    def verify(self, expected, message, supplied=True):
        (self.root / "reports.csv").write_bytes(encode(check.REPORT, self.reports))
        args = [sys.executable, "-B", str(check.INPUTS.with_name("check.py"))]
        if supplied:
            args.extend(["--bundle", str(self.root), "--plan-sha256", self.pin])
        result = subprocess.run(args, capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        self.assertIn(message, result.stdout + result.stderr)

    def test_absent_candidate_lists_unverified_groups(self):
        self.verify(3, "NOT_RUN wasm32 K13.growth", supplied=False)

    def test_removed_case_with_group_still_present_and_recovery(self):
        self.verify(0, "Manual review still required")
        case = self.reports.pop()
        self.verify(3, "MISSING win-x64 K01 second")
        self.reports.append(case)
        self.verify(0, "Manual review still required")

    def test_changed_plan_and_duplicate_evidence(self):
        original = self.pin
        self.plan[0]["expected"] = "edited"
        self.save_plan()
        self.pin = original
        self.verify(1, "independent lock")
        self.plan[0]["expected"] = "42"
        self.save_plan()
        self.reports.append(self.reports[0])
        self.verify(1, "duplicate or unplanned")

    def test_reference_execution_rejection_drift_and_fallback_are_not_success(self):
        row = next(row for row in self.reports if row["backend"] == "aot")
        for field, value in (("runner", "CoreCLR"), ("runner", "LeanCLR"), ("status", "NOT_RUN"),
                             ("status", "UNSUPPORTED"), ("status", "FAIL"), ("gaps", "1"),
                             ("observed", "41"), ("actual_backend", "interp")):
            with self.subTest(field=field, value=value):
                original = row[field]
                row[field] = value
                self.verify(3, "BLOCKED")
                row[field] = original

    def test_wrong_patch_wrong_package_and_wrong_target_capture(self):
        first = self.reports[0]
        other = next(row for row in self.reports if row["target"] == "wasm32")
        first["patch"] = "10.0.10"
        self.verify(1, "foreign candidate")
        first["patch"] = "10.0.14"
        first["package"] = other["package"]
        self.verify(1, "foreign candidate")
        first["package"] = self.plan[0]["package"]
        first["trace"] = other["trace"]
        self.verify(1, "mismatched capture")

    def test_historical_r0_evidence_is_not_a_capture_receipt(self):
        source = check.INPUTS.parents[3] / "docs/evidence/kernel-r0.md"
        self.reports[0]["trace"] = self.blob(source.read_bytes())
        self.verify(1, "expected header")

    def test_mutated_raw_capture(self):
        name = self.blob(b"fixture-win-x64-host")
        (self.root / "blobs" / name).write_bytes(b"truncated")
        self.verify(1, "mismatched blob")

    def test_omitted_wasm_bridge_even_with_new_plan_hash(self):
        self.plan = [row for row in self.plan if row["group"] != "K13.bridge"]
        self.save_plan()
        self.verify(1, "invalid plan coverage")


if __name__ == "__main__":
    unittest.main()
