"""Synthetic controls for review.py only. No runtime results are asserted here."""
import json
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check  # noqa: E402
import review  # noqa: E402
import test_check  # noqa: E402


class ReviewTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.package = self.root / "sample.zip"
        with ZipFile(self.package, "w") as product:
            product.writestr("candidate.txt", b"test")
        self.pin = review.sha(self.package)
        self.receipt = self.root / "raw.txt"
        self.receipt.write_bytes(b"control")
        inventory = self.root / "distribution.csv"
        digest = hashlib.sha256(b"test").hexdigest()
        inventory.write_text(f"path,size,sha256\ncandidate.txt,4,{digest}\n", encoding="utf-8")
        flags = ["049.members", "053.inputs", "053.upstream", "053.application", "053.deployment",
                 "053.symbols", "053.safety", "053.licenses", "053.performance", "053.rollback", "053.approval"]
        self.report = {"schema": 1, "stage": "R7", "zip_sha256": self.pin, "target": "win-x64",
                       "checks": dict.fromkeys(flags, "MISSING"), "blockers": flags,
                       "files": 1, "members_sha256": hashlib.sha256(b"candidate.txt").hexdigest(),
                       "evidence": {"raw.txt": review.sha(self.receipt), "distribution.csv": review.sha(inventory)},
                       "release": False}
        self.args = ["--product", str(self.root), "--zip", str(self.package), "--sha256", self.pin]

    def invoke(self, code, *args):
        (self.root / "product.json").write_text(json.dumps(self.report), encoding="utf-8")
        cmd = [sys.executable, "-B", str(Path(review.__file__)), *args]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, code, result.stderr)
        if code == 3 and "--out" not in args:
            parsed = json.loads(result.stdout)
            self.assertFalse(parsed["release"])
            self.assertEqual(set(parsed["tests"].values()), {"UNVERIFIED"})
            return parsed

    def test_no_inputs_or_mixed_mode(self):
        self.assertEqual(len(self.invoke(3)["missing"]), 8)
        self.invoke(2, *self.args, "--language", str(self.root))
        self.invoke(2, "--il", str(self.root))
        self.invoke(2, *self.args, "--plan-sha256", self.pin)

    def test_preserve_output(self):
        path = self.root / "review.json"
        self.invoke(3, "--out", str(path))
        original = path.read_bytes()
        self.invoke(1, *self.args, "--out", str(path))
        self.assertEqual(path.read_bytes(), original)

    def test_review_drift_and_recovery(self):
        self.invoke(3, *self.args)
        self.report["release"] = True
        self.invoke(1, *self.args)
        self.report["release"] = False
        self.receipt.write_bytes(b"changed")
        self.invoke(1, *self.args)
        self.receipt.write_bytes(b"control")
        self.invoke(3, *self.args)
        self.package.write_bytes(b"foreign")
        self.invoke(1, *self.args)

    def test_evidence_outside_root_and_duplicates(self):
        with self.assertRaises(ValueError):
            review.member(self.root, "../other.txt")
        with self.assertRaises(ValueError):
            review.unique([("release", True), ("release", False)])

    def test_reconciliation_does_not_approve_release(self):
        fixture = test_check.InventoryTests()
        self.addCleanup(fixture.doCleanups)
        put = fixture.blob
        fixture.blob = lambda b: put(self.package.read_bytes() if b == b"package-win-x64" else b)
        fixture.setUp()
        reports = fixture.root / "reports.csv"
        reports.write_bytes(test_check.encode(check.REPORT, fixture.reports))
        args = self.args + ["--bundle", str(fixture.root), "--plan-sha256", fixture.pin]
        self.assertEqual(self.invoke(3, *args)["candidate"]["reconciliation"], 0)
        reports.write_bytes(test_check.encode(check.REPORT, fixture.reports[:-1]))
        self.assertEqual(self.invoke(3, *args)["candidate"]["reconciliation"], 3)
        self.invoke(1, *args[:-1], "0" * 64)
        with ZipFile(self.package, "a") as archive:
            archive.comment = b"different package"
        self.report["zip_sha256"] = args[5] = review.sha(self.package)
        self.invoke(1, *args)

    def test_backend_belongs_to_the_called_method(self):
        scope = dict(library="L", runner="NovaCLR", corpus="C", header="H", application="A", target="win-x64")
        trace = [dict(step=1, image=0, token=1, il=2, target_image=1, target_token=2, backend="interp"),
                 dict(step=2, image=1, token=2, il=0, backend="aot")]
        blob = self.root / "raw.json"
        blob.write_text(json.dumps(dict(identity=scope, images=["A", "B"], trace=trace)), encoding="utf-8")
        row = dict(**scope, raw=review.sha(blob), call_site="A:00000001:IL_0002:step1:body",
                   image="B", token="00000002", source="original_il", backend="aot")
        review.check_event(row, blob)
        for mutation in (dict(backend="interp"), dict(token="00000003"), dict(library="other"),
                         dict(call_site="A:00000001:IL_0004:step1:body")):
            with self.assertRaises(ValueError):
                review.check_event({**row, **mutation}, blob)
        review.check_event(row, blob)

    def test_wasm_requires_actual_browser_logs(self):
        result = "PASS wasm32 synthetic"
        report = dict(target="wasm32", result=result, node="node", pack="test",
                      browsers=["First", "Second"], sha256={"library": self.pin})
        (self.root / "summary.json").write_text(json.dumps(report), encoding="utf-8")
        (self.root / "node.log").write_text(result, encoding="utf-8")
        for i, name in enumerate(report["browsers"]):
            (self.root / f"browser{i}.log").write_text(name + result, encoding="utf-8")
        self.invoke(3, "--wasm", str(self.root))
        (self.root / "browser1.log").write_text("foreign", encoding="utf-8")
        self.invoke(1, "--wasm", str(self.root))


if __name__ == "__main__":
    unittest.main()
